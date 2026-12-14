#include "AdaptiveBinning.hh"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using syst::AdaptiveBinInputs;
    using syst::AdaptiveBinningMethod;
    using syst::AdaptiveBinningResult;
    using syst::AdaptiveBinningSpec;
    using syst::ProcessBinPayload;

    constexpr double kNegTolerance = 1e-12;

    bool nearly_equal_scalar(double lhs, double rhs)
    {
        const double scale = std::max({1.0, std::fabs(lhs), std::fabs(rhs)});
        return std::fabs(lhs - rhs) <= 1e-9 * scale;
    }

    std::vector<double> uniform_edges(int nbins, double xmin, double xmax)
    {
        if (nbins <= 0 || !std::isfinite(xmin) || !std::isfinite(xmax) || !(xmax > xmin))
            throw std::runtime_error("syst::AdaptiveBinning: invalid uniform histogram range");

        std::vector<double> edges(static_cast<std::size_t>(nbins) + 1, 0.0);
        const double width = (xmax - xmin) / static_cast<double>(nbins);
        for (int i = 0; i <= nbins; ++i)
            edges[static_cast<std::size_t>(i)] = xmin + width * static_cast<double>(i);
        edges.front() = xmin;
        edges.back() = xmax;
        return edges;
    }

    std::vector<double> build_prefix_1d(const std::vector<double> &values)
    {
        std::vector<double> prefix(values.size() + 1, 0.0);
        for (std::size_t i = 0; i < values.size(); ++i)
            prefix[i + 1] = prefix[i] + values[i];
        return prefix;
    }

    double query_prefix_1d(const std::vector<double> &prefix, int begin, int end)
    {
        return prefix[static_cast<std::size_t>(end)] - prefix[static_cast<std::size_t>(begin)];
    }

    std::vector<double> build_prefix_2d(const std::vector<double> &matrix, int nbins)
    {
        const int stride = nbins + 1;
        std::vector<double> prefix(static_cast<std::size_t>(stride) * static_cast<std::size_t>(stride), 0.0);
        for (int row = 0; row < nbins; ++row)
        {
            double row_acc = 0.0;
            for (int col = 0; col < nbins; ++col)
            {
                const double val = matrix[static_cast<std::size_t>(row) * static_cast<std::size_t>(nbins) +
                                          static_cast<std::size_t>(col)];
                row_acc += val;
                prefix[static_cast<std::size_t>(row + 1) * static_cast<std::size_t>(stride) +
                       static_cast<std::size_t>(col + 1)] =
                    prefix[static_cast<std::size_t>(row) * static_cast<std::size_t>(stride) +
                           static_cast<std::size_t>(col + 1)] +
                    row_acc;
            }
        }
        return prefix;
    }

    double query_prefix_2d(const std::vector<double> &prefix, int nbins, int begin, int end)
    {
        if (prefix.empty())
            return 0.0;
        const int stride = nbins + 1;
        const auto at = [&](int r, int c)
        {
            return prefix[static_cast<std::size_t>(r) * static_cast<std::size_t>(stride) +
                          static_cast<std::size_t>(c)];
        };
        return at(end, end) - at(begin, end) - at(end, begin) + at(begin, begin);
    }

    void add_outer_product(std::vector<double> &cov, const std::vector<double> &shift, int nbins)
    {
        for (int r = 0; r < nbins; ++r)
        {
            const double sr = shift[static_cast<std::size_t>(r)];
            if (sr == 0.0)
                continue;
            for (int c = 0; c < nbins; ++c)
            {
                cov[static_cast<std::size_t>(r) * static_cast<std::size_t>(nbins) +
                    static_cast<std::size_t>(c)] += sr * shift[static_cast<std::size_t>(c)];
            }
        }
    }

    void accumulate_spectrum_into_inputs(const DistributionIO::Spectrum &spectrum,
                                         bool is_signal,
                                         AdaptiveBinInputs &inputs)
    {
        const int nbins = inputs.fine_nbins;
        if (spectrum.spec.nbins != nbins ||
            !nearly_equal_scalar(spectrum.spec.xmin, inputs.xmin) ||
            !nearly_equal_scalar(spectrum.spec.xmax, inputs.xmax))
        {
            throw std::runtime_error("syst::make_adaptive_bin_inputs: spectrum binning mismatch");
        }
        if (spectrum.nominal.size() != static_cast<std::size_t>(nbins))
            throw std::runtime_error("syst::make_adaptive_bin_inputs: spectrum nominal size mismatch");
        if (!spectrum.sumw2.empty() && spectrum.sumw2.size() != static_cast<std::size_t>(nbins))
            throw std::runtime_error("syst::make_adaptive_bin_inputs: spectrum sumw2 size mismatch");

        std::vector<double> &target_nom = is_signal ? inputs.signal_nominal : inputs.background_nominal;
        std::vector<double> &target_w2 = is_signal ? inputs.signal_sumw2 : inputs.background_sumw2;

        ProcessBinPayload proc;
        proc.name = !spectrum.spec.sample_key.empty() ? spectrum.spec.sample_key : spectrum.spec.cache_key;
        proc.nominal = spectrum.nominal;
        proc.sumw2.resize(static_cast<std::size_t>(nbins), 0.0);

        for (int i = 0; i < nbins; ++i)
        {
            const std::size_t idx = static_cast<std::size_t>(i);
            const double nom = spectrum.nominal[idx];
            if (!std::isfinite(nom) || nom < -kNegTolerance)
                throw std::runtime_error("syst::make_adaptive_bin_inputs: invalid nominal bin value");
            const double clamped_nom = std::max(0.0, nom);
            const double w2 = spectrum.sumw2.empty() ? clamped_nom : spectrum.sumw2[idx];
            if (!std::isfinite(w2) || w2 < -kNegTolerance)
                throw std::runtime_error("syst::make_adaptive_bin_inputs: invalid sumw2 bin value");
            const double clamped_w2 = std::max(0.0, w2);
            proc.nominal[idx] = clamped_nom;
            proc.sumw2[idx] = clamped_w2;
            target_nom[idx] += clamped_nom;
            target_w2[idx] += clamped_w2;
        }

        const std::size_t cov_size = static_cast<std::size_t>(nbins) * static_cast<std::size_t>(nbins);
        proc.covariance.assign(cov_size, 0.0);
        bool have_proc_cov = false;

        auto unpack_shifts = [&](const std::vector<double> &flat, int count, bool add_to_cov)
        {
            if (count <= 0 || flat.empty())
                return;
            if (flat.size() != static_cast<std::size_t>(count) * static_cast<std::size_t>(nbins))
                throw std::runtime_error("syst::make_adaptive_bin_inputs: source-major shift payload truncated");
            for (int row = 0; row < count; ++row)
            {
                std::vector<double> shift(static_cast<std::size_t>(nbins), 0.0);
                for (int bin = 0; bin < nbins; ++bin)
                {
                    shift[static_cast<std::size_t>(bin)] =
                        flat[static_cast<std::size_t>(row) * static_cast<std::size_t>(nbins) +
                             static_cast<std::size_t>(bin)];
                }
                if (add_to_cov)
                {
                    add_outer_product(proc.covariance, shift, nbins);
                    have_proc_cov = true;
                }
                proc.shift_vectors.push_back(std::move(shift));
            }
        };

        auto add_cov = [&](const std::vector<double> &cov)
        {
            if (cov.empty())
                return false;
            if (cov.size() != cov_size)
                throw std::runtime_error("syst::make_adaptive_bin_inputs: covariance payload truncated");
            for (std::size_t i = 0; i < cov_size; ++i)
                proc.covariance[i] += cov[i];
            have_proc_cov = true;
            return true;
        };

        const bool have_det_cov = add_cov(spectrum.detector_covariance);
        unpack_shifts(spectrum.detector_shift_vectors, spectrum.detector_source_count, !have_det_cov);

        const bool have_knob_cov = add_cov(spectrum.genie_knob_covariance);
        unpack_shifts(spectrum.genie_knob_shift_vectors, spectrum.genie_knob_source_count, !have_knob_cov);

        auto add_family_cov = [&](const DistributionIO::UniverseFamily &family)
        {
            if (family.empty())
                return;
            if (add_cov(family.covariance))
                return;
            if (!family.universe_histograms.empty() && family.n_variations > 0)
            {
                const int nu = static_cast<int>(family.n_variations);
                if (family.universe_histograms.size() != static_cast<std::size_t>(nbins) * static_cast<std::size_t>(nu))
                    throw std::runtime_error("syst::make_adaptive_bin_inputs: universe payload truncated");
                std::vector<double> shift(static_cast<std::size_t>(nbins), 0.0);
                const double inv_nu = 1.0 / static_cast<double>(nu);
                for (int u = 0; u < nu; ++u)
                {
                    for (int b = 0; b < nbins; ++b)
                    {
                        shift[static_cast<std::size_t>(b)] =
                            family.universe_histograms[static_cast<std::size_t>(b) * static_cast<std::size_t>(nu) +
                                                       static_cast<std::size_t>(u)] -
                            proc.nominal[static_cast<std::size_t>(b)];
                    }
                    for (int r = 0; r < nbins; ++r)
                    {
                        for (int c = 0; c < nbins; ++c)
                        {
                            proc.covariance[static_cast<std::size_t>(r) * static_cast<std::size_t>(nbins) +
                                            static_cast<std::size_t>(c)] +=
                                inv_nu * shift[static_cast<std::size_t>(r)] * shift[static_cast<std::size_t>(c)];
                        }
                    }
                }
                have_proc_cov = true;
                return;
            }
            if (!family.eigenmodes.empty() && family.eigen_rank > 0)
            {
                if (family.eigenmodes.size() != static_cast<std::size_t>(nbins) * static_cast<std::size_t>(family.eigen_rank))
                    throw std::runtime_error("syst::make_adaptive_bin_inputs: eigenmode payload truncated");
                for (int m = 0; m < family.eigen_rank; ++m)
                {
                    std::vector<double> mode(static_cast<std::size_t>(nbins), 0.0);
                    for (int b = 0; b < nbins; ++b)
                    {
                        mode[static_cast<std::size_t>(b)] =
                            family.eigenmodes[static_cast<std::size_t>(b) * static_cast<std::size_t>(family.eigen_rank) +
                                              static_cast<std::size_t>(m)];
                    }
                    add_outer_product(proc.covariance, mode, nbins);
                }
                have_proc_cov = true;
                return;
            }
            if (!family.sigma.empty())
            {
                for (int b = 0; b < nbins; ++b)
                {
                    const double s = family.sigma[static_cast<std::size_t>(b)];
                    proc.covariance[static_cast<std::size_t>(b) * static_cast<std::size_t>(nbins) +
                                    static_cast<std::size_t>(b)] += s * s;
                }
                have_proc_cov = true;
            }
        };

        add_family_cov(spectrum.genie);
        add_family_cov(spectrum.flux);
        add_family_cov(spectrum.reint);

        if (!have_proc_cov &&
            spectrum.total_up.size() == static_cast<std::size_t>(nbins) &&
            spectrum.total_down.size() == static_cast<std::size_t>(nbins))
        {
            for (int b = 0; b < nbins; ++b)
            {
                const double half = 0.5 * (spectrum.total_up[static_cast<std::size_t>(b)] -
                                           spectrum.total_down[static_cast<std::size_t>(b)]);
                proc.covariance[static_cast<std::size_t>(b) * static_cast<std::size_t>(nbins) +
                                static_cast<std::size_t>(b)] += half * half;
            }
            have_proc_cov = true;
        }

        if (have_proc_cov)
        {
            if (inputs.total_covariance.empty())
                inputs.total_covariance.assign(cov_size, 0.0);
            for (std::size_t i = 0; i < cov_size; ++i)
                inputs.total_covariance[i] += proc.covariance[i];
        }
        else
        {
            proc.covariance.clear();
        }

        inputs.processes.push_back(std::move(proc));
    }

    struct ProcessPrefix
    {
        std::string name;
        std::vector<double> nominal_prefix;
        std::vector<std::vector<double>> shift_prefixes;
        std::vector<double> cov_prefix;
    };

    struct BinMetrics
    {
        int nbins = 0;
        std::vector<double> fine_edges;
        std::vector<double> sig_raw;
        std::vector<double> bkg_raw;
        std::vector<double> sig_prefix;
        std::vector<double> bkg_prefix;
        std::vector<double> tot_prefix;
        std::vector<double> w2_prefix;
        std::vector<double> cov_prefix;
        std::vector<double> var_diag_prefix;
        std::vector<ProcessPrefix> processes;
        AdaptiveBinningSpec spec;

        double sum_sig(int begin, int end) const
        {
            return query_prefix_1d(sig_prefix, begin, end);
        }

        double sum_bkg(int begin, int end) const
        {
            return query_prefix_1d(bkg_prefix, begin, end);
        }

        double sum_tot(int begin, int end) const
        {
            return query_prefix_1d(tot_prefix, begin, end);
        }

        double sum_w2(int begin, int end) const
        {
            return query_prefix_1d(w2_prefix, begin, end);
        }

        double syst_var(int begin, int end) const
        {
            if (!cov_prefix.empty())
                return std::max(0.0, query_prefix_2d(cov_prefix, nbins, begin, end));
            if (!var_diag_prefix.empty())
                return std::max(0.0, query_prefix_1d(var_diag_prefix, begin, end));
            return 0.0;
        }

        double frac_stat(int begin, int end) const
        {
            const double tot = sum_tot(begin, end);
            const double w2 = sum_w2(begin, end);
            if (tot <= 0.0)
                return std::numeric_limits<double>::infinity();
            return std::sqrt(std::max(0.0, w2)) / tot;
        }

        double eff_entries(int begin, int end) const
        {
            const double tot = sum_tot(begin, end);
            const double w2 = sum_w2(begin, end);
            if (tot <= 0.0 || w2 <= 0.0)
                return 0.0;
            return (tot * tot) / w2;
        }

        double fisher_info(int begin, int end) const
        {
            const double sig = sum_sig(begin, end);
            if (sig <= 0.0)
                return 0.0;
            const double bkg = sum_bkg(begin, end);
            double denom = sig + bkg;
            if (spec.include_syst_in_fisher)
                denom += sum_w2(begin, end) + syst_var(begin, end);
            if (denom <= 0.0)
                return 0.0;
            return (sig * sig) / denom;
        }

        bool is_feasible(int begin, int end) const
        {
            if (end <= begin)
                return false;
            if (end - begin < spec.min_fine_bins_per_coarse)
                return false;

            const double tot = sum_tot(begin, end);
            const double bkg = sum_bkg(begin, end);
            if (spec.min_expected > 0.0 && tot + 1e-12 < spec.min_expected)
                return false;
            if (spec.min_background > 0.0 && bkg + 1e-12 < spec.min_background)
                return false;

            if (spec.max_frac_stat > 0.0)
            {
                const double fs = frac_stat(begin, end);
                if (!std::isfinite(fs) || fs > spec.max_frac_stat + 1e-12)
                    return false;
            }
            if (spec.min_effective_entries > 0.0)
            {
                const double w2 = sum_w2(begin, end);
                if (w2 > 0.0 && eff_entries(begin, end) + 1e-12 < spec.min_effective_entries)
                    return false;
                if (w2 == 0.0 && tot <= 0.0)
                    return false;
            }

            if (spec.require_positive_process_for_shifts || spec.max_rel_syst_shift > 0.0)
            {
                for (const auto &proc : processes)
                {
                    const double nom = query_prefix_1d(proc.nominal_prefix, begin, end);
                    for (const auto &sp : proc.shift_prefixes)
                    {
                        const double delta = std::fabs(query_prefix_1d(sp, begin, end));
                        if (nom <= 0.0)
                        {
                            if (spec.require_positive_process_for_shifts && delta > kNegTolerance)
                                return false;
                        }
                        else if (spec.max_rel_syst_shift > 0.0 &&
                                 delta / nom > spec.max_rel_syst_shift + 1e-12)
                        {
                            return false;
                        }
                    }
                    if (!proc.cov_prefix.empty())
                    {
                        const double sigma = std::sqrt(std::max(0.0, query_prefix_2d(proc.cov_prefix, nbins, begin, end)));
                        if (nom <= 0.0)
                        {
                            if (spec.require_positive_process_for_shifts && sigma > kNegTolerance)
                                return false;
                        }
                        else if (spec.max_rel_syst_shift > 0.0 &&
                                 sigma / nom > spec.max_rel_syst_shift + 1e-12)
                        {
                            return false;
                        }
                    }
                }
            }

            return true;
        }
    };

    BinMetrics build_metrics(const AdaptiveBinInputs &inputs, const AdaptiveBinningSpec &spec)
    {
        if (inputs.fine_nbins <= 0)
            throw std::runtime_error("syst::derive_adaptive_binning: fine_nbins must be positive");
        if (spec.min_fine_bins_per_coarse <= 0)
            throw std::runtime_error("syst::derive_adaptive_binning: min_fine_bins_per_coarse must be positive");
        if (spec.min_expected < 0.0 || spec.min_background < 0.0 ||
            spec.min_effective_entries < 0.0 || spec.max_rel_syst_shift < 0.0)
        {
            throw std::runtime_error("syst::derive_adaptive_binning: negative constraint threshold");
        }

        const int n = inputs.fine_nbins;
        BinMetrics m;
        m.nbins = n;
        m.spec = spec;

        if (!inputs.fine_edges.empty())
        {
            if (inputs.fine_edges.size() != static_cast<std::size_t>(n) + 1)
                throw std::runtime_error("syst::derive_adaptive_binning: fine_edges size mismatch");
            for (int i = 0; i <= n; ++i)
            {
                if (!std::isfinite(inputs.fine_edges[static_cast<std::size_t>(i)]))
                    throw std::runtime_error("syst::derive_adaptive_binning: non-finite fine edge");
                if (i > 0 && !(inputs.fine_edges[static_cast<std::size_t>(i)] >
                               inputs.fine_edges[static_cast<std::size_t>(i - 1)]))
                {
                    throw std::runtime_error("syst::derive_adaptive_binning: fine_edges must be strictly increasing");
                }
            }
            m.fine_edges = inputs.fine_edges;
        }
        else
        {
            m.fine_edges = uniform_edges(n, inputs.xmin, inputs.xmax);
        }

        auto normalize_vec = [&](const std::vector<double> &src,
                                 const std::vector<double> *fallback,
                                 const char *label)
        {
            std::vector<double> out(static_cast<std::size_t>(n), 0.0);
            if (src.empty())
            {
                if (fallback)
                {
                    for (int i = 0; i < n; ++i)
                        out[static_cast<std::size_t>(i)] = std::max(0.0, (*fallback)[static_cast<std::size_t>(i)]);
                }
                return out;
            }
            if (src.size() != static_cast<std::size_t>(n))
                throw std::runtime_error(std::string("syst::derive_adaptive_binning: ") + label + " size mismatch");
            for (int i = 0; i < n; ++i)
            {
                const double val = src[static_cast<std::size_t>(i)];
                if (!std::isfinite(val) || val < -kNegTolerance)
                    throw std::runtime_error(std::string("syst::derive_adaptive_binning: invalid ") + label + " value");
                out[static_cast<std::size_t>(i)] = std::max(0.0, val);
            }
            return out;
        };

        m.sig_raw = normalize_vec(inputs.signal_nominal, nullptr, "signal_nominal");
        m.bkg_raw = normalize_vec(inputs.background_nominal, nullptr, "background_nominal");
        const std::vector<double> sig_w2 = normalize_vec(inputs.signal_sumw2, &m.sig_raw, "signal_sumw2");
        const std::vector<double> bkg_w2 = normalize_vec(inputs.background_sumw2, &m.bkg_raw, "background_sumw2");

        std::vector<double> tot_raw(static_cast<std::size_t>(n), 0.0);
        std::vector<double> tot_w2(static_cast<std::size_t>(n), 0.0);
        double grand_total = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const std::size_t idx = static_cast<std::size_t>(i);
            tot_raw[idx] = m.sig_raw[idx] + m.bkg_raw[idx];
            tot_w2[idx] = sig_w2[idx] + bkg_w2[idx];
            grand_total += tot_raw[idx];
        }
        if (!(grand_total > 0.0))
            throw std::runtime_error("syst::derive_adaptive_binning: total expected MC must be positive");

        m.sig_prefix = build_prefix_1d(m.sig_raw);
        m.bkg_prefix = build_prefix_1d(m.bkg_raw);
        m.tot_prefix = build_prefix_1d(tot_raw);
        m.w2_prefix = build_prefix_1d(tot_w2);

        if (!inputs.total_covariance.empty())
        {
            const std::size_t expected = static_cast<std::size_t>(n) * static_cast<std::size_t>(n);
            if (inputs.total_covariance.size() != expected)
                throw std::runtime_error("syst::derive_adaptive_binning: total_covariance size mismatch");
            for (double v : inputs.total_covariance)
            {
                if (!std::isfinite(v))
                    throw std::runtime_error("syst::derive_adaptive_binning: non-finite total_covariance entry");
            }
            m.cov_prefix = build_prefix_2d(inputs.total_covariance, n);
        }
        else if (!inputs.total_syst_var_diag.empty())
        {
            const std::vector<double> diag =
                normalize_vec(inputs.total_syst_var_diag, nullptr, "total_syst_var_diag");
            m.var_diag_prefix = build_prefix_1d(diag);
        }

        for (const auto &proc : inputs.processes)
        {
            ProcessPrefix pp;
            pp.name = proc.name;
            const std::vector<double> nom = normalize_vec(proc.nominal, nullptr, "process nominal");
            pp.nominal_prefix = build_prefix_1d(nom);
            for (const auto &shift : proc.shift_vectors)
            {
                if (shift.size() != static_cast<std::size_t>(n))
                    throw std::runtime_error("syst::derive_adaptive_binning: process shift_vector size mismatch");
                for (double v : shift)
                {
                    if (!std::isfinite(v))
                        throw std::runtime_error("syst::derive_adaptive_binning: non-finite process shift value");
                }
                pp.shift_prefixes.push_back(build_prefix_1d(shift));
            }
            if (!proc.covariance.empty())
            {
                const std::size_t expected = static_cast<std::size_t>(n) * static_cast<std::size_t>(n);
                if (proc.covariance.size() != expected)
                    throw std::runtime_error("syst::derive_adaptive_binning: process covariance size mismatch");
                for (double v : proc.covariance)
                {
                    if (!std::isfinite(v))
                        throw std::runtime_error("syst::derive_adaptive_binning: non-finite process covariance value");
                }
                pp.cov_prefix = build_prefix_2d(proc.covariance, n);
            }
            m.processes.push_back(std::move(pp));
        }

        return m;
    }

    std::vector<int> resolve_forced_cuts(const BinMetrics &m, const AdaptiveBinningSpec &spec)
    {
        const int n = m.nbins;
        std::vector<int> cuts{0, n};
        for (double p : spec.pinned_edges)
        {
            if (!std::isfinite(p))
                throw std::runtime_error("syst::derive_adaptive_binning: non-finite pinned edge");
            if (p <= m.fine_edges.front() || p >= m.fine_edges.back())
                continue;

            int best_idx = 1;
            double best_dist = std::numeric_limits<double>::infinity();
            for (int i = 1; i < n; ++i)
            {
                const double dist = std::fabs(m.fine_edges[static_cast<std::size_t>(i)] - p);
                if (dist < best_dist)
                {
                    best_dist = dist;
                    best_idx = i;
                }
            }
            cuts.push_back(best_idx);
        }
        std::sort(cuts.begin(), cuts.end());
        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

        for (std::size_t seg = 0; seg + 1 < cuts.size(); ++seg)
        {
            const int begin = cuts[seg];
            const int end = cuts[seg + 1];
            if (!m.is_feasible(begin, end))
            {
                throw std::runtime_error(
                    "syst::derive_adaptive_binning: pinned segment [" +
                    std::to_string(m.fine_edges[static_cast<std::size_t>(begin)]) + ", " +
                    std::to_string(m.fine_edges[static_cast<std::size_t>(end)]) +
                    "] cannot satisfy feasibility constraints even when merged");
            }
        }
        return cuts;
    }

    std::vector<std::pair<int, int>> solve_transfo_d(const BinMetrics &m,
                                                     const std::vector<int> &forced_cuts,
                                                     const AdaptiveBinningSpec &spec)
    {
        if (!std::isfinite(spec.transfo_signal_weight) ||
            !std::isfinite(spec.transfo_background_weight) ||
            spec.transfo_signal_weight < 0.0 ||
            spec.transfo_background_weight < 0.0 ||
            spec.transfo_signal_weight + spec.transfo_background_weight <= 0.0)
        {
            throw std::runtime_error("syst::derive_adaptive_binning: invalid TransfoD weights");
        }

        const double s_tot = m.sum_sig(0, m.nbins);
        const double b_tot = m.sum_bkg(0, m.nbins);
        const double w_s = s_tot > 0.0 ? spec.transfo_signal_weight : 0.0;
        const double w_b = b_tot > 0.0 ? spec.transfo_background_weight : 0.0;

        std::vector<std::pair<int, int>> bins;
        for (std::size_t seg = 0; seg + 1 < forced_cuts.size(); ++seg)
        {
            const int left = forced_cuts[seg];
            const int right = forced_cuts[seg + 1];
            std::vector<int> seg_cuts_desc{right};
            int end = right;

            for (int cur = right - 1; cur > left; --cur)
            {
                double z = 0.0;
                if (w_s > 0.0)
                    z += w_s * (m.sum_sig(cur, end) / s_tot);
                if (w_b > 0.0)
                    z += w_b * (m.sum_bkg(cur, end) / b_tot);
                if (w_s == 0.0 && w_b == 0.0)
                    z = 1.0;

                if (z >= 1.0 - 1e-12 &&
                    m.is_feasible(cur, end) &&
                    m.is_feasible(left, cur))
                {
                    seg_cuts_desc.push_back(cur);
                    end = cur;
                }
            }

            while (seg_cuts_desc.size() > 1 && !m.is_feasible(left, end))
            {
                seg_cuts_desc.pop_back();
                end = seg_cuts_desc.back();
            }
            seg_cuts_desc.push_back(left);
            std::reverse(seg_cuts_desc.begin(), seg_cuts_desc.end());

            for (std::size_t i = 0; i + 1 < seg_cuts_desc.size(); ++i)
                bins.emplace_back(seg_cuts_desc[i], seg_cuts_desc[i + 1]);
        }
        return bins;
    }

    std::vector<std::pair<int, int>> solve_fisher_dp(const BinMetrics &m,
                                                     const std::vector<int> &forced_cuts,
                                                     const AdaptiveBinningSpec &spec)
    {
        const int n = m.nbins;
        const int n_segments = static_cast<int>(forced_cuts.size()) - 1;
        if (spec.target_bins < n_segments)
        {
            throw std::runtime_error(
                "syst::derive_adaptive_binning: target_bins must be >= number of pinned segments");
        }

        const int max_k = std::min(spec.target_bins, n);
        std::vector<int> seg_start(static_cast<std::size_t>(n) + 1, 0);
        for (int j = 1; j <= n; ++j)
        {
            auto it = std::lower_bound(forced_cuts.begin(), forced_cuts.end(), j);
            --it;
            seg_start[static_cast<std::size_t>(j)] = *it;
        }

        const double b_tot = m.sum_bkg(0, n);
        const double neg_inf = -std::numeric_limits<double>::infinity();
        const int stride = n + 1;
        std::vector<double> dp(static_cast<std::size_t>(max_k + 1) * static_cast<std::size_t>(stride), neg_inf);
        std::vector<double> dp_bal(static_cast<std::size_t>(max_k + 1) * static_cast<std::size_t>(stride), neg_inf);
        std::vector<int> parent(static_cast<std::size_t>(max_k + 1) * static_cast<std::size_t>(stride), -1);

        auto dp_at = [&](int k, int j) -> double &
        {
            return dp[static_cast<std::size_t>(k) * static_cast<std::size_t>(stride) +
                      static_cast<std::size_t>(j)];
        };
        auto bal_at = [&](int k, int j) -> double &
        {
            return dp_bal[static_cast<std::size_t>(k) * static_cast<std::size_t>(stride) +
                          static_cast<std::size_t>(j)];
        };
        auto parent_at = [&](int k, int j) -> int &
        {
            return parent[static_cast<std::size_t>(k) * static_cast<std::size_t>(stride) +
                          static_cast<std::size_t>(j)];
        };

        dp_at(0, 0) = 0.0;
        bal_at(0, 0) = 0.0;

        for (int k = 1; k <= max_k; ++k)
        {
            for (int j = k; j <= n; ++j)
            {
                const int min_i = std::max(k - 1, seg_start[static_cast<std::size_t>(j)]);
                double best_val = neg_inf;
                double best_bal = neg_inf;
                int best_i = -1;
                for (int i = min_i; i < j; ++i)
                {
                    const double prev = dp_at(k - 1, i);
                    if (!std::isfinite(prev))
                        continue;
                    if (!m.is_feasible(i, j))
                        continue;
                    const double cand = prev + m.fisher_info(i, j);
                    const double b_frac = b_tot > 0.0 ? m.sum_bkg(i, j) / b_tot : 0.0;
                    const double cand_bal = bal_at(k - 1, i) - b_frac * b_frac;
                    const double tol = 1e-12 * std::max(1.0, std::fabs(best_val));
                    if (best_i < 0 || cand > best_val + tol ||
                        (std::fabs(cand - best_val) <= tol && cand_bal > best_bal))
                    {
                        best_val = cand;
                        best_bal = cand_bal;
                        best_i = i;
                    }
                }
                dp_at(k, j) = best_val;
                bal_at(k, j) = best_bal;
                parent_at(k, j) = best_i;
            }
        }

        int best_k = -1;
        double best_total = neg_inf;
        double best_total_bal = neg_inf;
        for (int k = n_segments; k <= max_k; ++k)
        {
            const double val = dp_at(k, n);
            if (!std::isfinite(val))
                continue;
            const double bal = bal_at(k, n);
            const double tol = 1e-12 * std::max(1.0, std::fabs(best_total));
            if (best_k < 0 || val > best_total + tol ||
                (std::fabs(val - best_total) <= tol &&
                 (k > best_k || (k == best_k && bal > best_total_bal))))
            {
                best_total = val;
                best_total_bal = bal;
                best_k = k;
            }
        }

        if (best_k < 0)
            throw std::runtime_error("syst::derive_adaptive_binning: no feasible DP partition found");

        std::vector<std::pair<int, int>> bins;
        bins.reserve(static_cast<std::size_t>(best_k));
        int cur_j = n;
        for (int k = best_k; k >= 1; --k)
        {
            const int prev_i = parent_at(k, cur_j);
            if (prev_i < 0)
                throw std::runtime_error("syst::derive_adaptive_binning: DP backtrace failed");
            bins.emplace_back(prev_i, cur_j);
            cur_j = prev_i;
        }
        std::reverse(bins.begin(), bins.end());
        return bins;
    }

    std::vector<std::pair<int, int>> solve_mixture_quantile_merge(
        const BinMetrics &m,
        const std::vector<int> &forced_cuts,
        const AdaptiveBinningSpec &spec)
    {
        if (!std::isfinite(spec.mixture_signal_fraction) ||
            spec.mixture_signal_fraction < 0.0 ||
            spec.mixture_signal_fraction > 1.0)
        {
            throw std::runtime_error("syst::derive_adaptive_binning: mixture_signal_fraction must be in [0, 1]");
        }

        const int n_segments = static_cast<int>(forced_cuts.size()) - 1;
        const int target_total = std::min(m.nbins, std::max(n_segments, spec.target_bins));

        const double s_tot = m.sum_sig(0, m.nbins);
        const double b_tot = m.sum_bkg(0, m.nbins);
        const double alpha = spec.mixture_signal_fraction;

        std::vector<double> mix_density(static_cast<std::size_t>(m.nbins), 0.0);
        for (int i = 0; i < m.nbins; ++i)
        {
            const std::size_t idx = static_cast<std::size_t>(i);
            const double ps = s_tot > 0.0 ? m.sig_raw[idx] / s_tot : 0.0;
            const double pb = b_tot > 0.0 ? m.bkg_raw[idx] / b_tot : 0.0;
            if (s_tot > 0.0 && b_tot > 0.0)
                mix_density[idx] = alpha * ps + (1.0 - alpha) * pb;
            else if (s_tot > 0.0)
                mix_density[idx] = ps;
            else
                mix_density[idx] = pb;
        }
        const std::vector<double> mix_prefix = build_prefix_1d(mix_density);

        // Allocate initial quantile bins across pinned segments proportionally to mixture mass.
        std::vector<int> seg_counts(static_cast<std::size_t>(n_segments), 1);
        int remaining = target_total - n_segments;
        std::vector<double> seg_masses(static_cast<std::size_t>(n_segments), 0.0);
        for (int s = 0; s < n_segments; ++s)
        {
            seg_masses[static_cast<std::size_t>(s)] =
                query_prefix_1d(mix_prefix, forced_cuts[static_cast<std::size_t>(s)], forced_cuts[static_cast<std::size_t>(s + 1)]);
        }

        if (remaining > 0)
        {
            std::vector<double> ideals(static_cast<std::size_t>(n_segments), 0.0);
            for (int s = 0; s < n_segments; ++s)
            {
                const int cap = forced_cuts[static_cast<std::size_t>(s + 1)] - forced_cuts[static_cast<std::size_t>(s)];
                const double extra = static_cast<double>(remaining) * seg_masses[static_cast<std::size_t>(s)];
                const int add = std::min(cap - 1, static_cast<int>(std::floor(extra)));
                seg_counts[static_cast<std::size_t>(s)] += add;
                ideals[static_cast<std::size_t>(s)] = extra - static_cast<double>(add);
                remaining -= add;
            }
            while (remaining > 0)
            {
                int best_s = -1;
                double best_rem = -1.0;
                for (int s = 0; s < n_segments; ++s)
                {
                    const int cap = forced_cuts[static_cast<std::size_t>(s + 1)] - forced_cuts[static_cast<std::size_t>(s)];
                    if (seg_counts[static_cast<std::size_t>(s)] >= cap)
                        continue;
                    if (ideals[static_cast<std::size_t>(s)] > best_rem)
                    {
                        best_rem = ideals[static_cast<std::size_t>(s)];
                        best_s = s;
                    }
                }
                if (best_s < 0)
                    break;
                ++seg_counts[static_cast<std::size_t>(best_s)];
                ideals[static_cast<std::size_t>(best_s)] = -1.0;
                --remaining;
            }
        }

        std::vector<std::pair<int, int>> all_bins;
        for (int s = 0; s < n_segments; ++s)
        {
            const int left = forced_cuts[static_cast<std::size_t>(s)];
            const int right = forced_cuts[static_cast<std::size_t>(s + 1)];
            const int k_seg = seg_counts[static_cast<std::size_t>(s)];
            const double seg_mass = seg_masses[static_cast<std::size_t>(s)];

            std::vector<std::pair<int, int>> seg_bins;
            if (k_seg <= 1)
            {
                seg_bins.emplace_back(left, right);
            }
            else
            {
                std::vector<double> cdf(static_cast<std::size_t>(right - left + 1), 0.0);
                for (int i = left; i <= right; ++i)
                {
                    if (seg_mass > 0.0)
                    {
                        cdf[static_cast<std::size_t>(i - left)] =
                            query_prefix_1d(mix_prefix, left, i) / seg_mass;
                    }
                    else
                    {
                        cdf[static_cast<std::size_t>(i - left)] =
                            static_cast<double>(i - left) / static_cast<double>(right - left);
                    }
                }
                cdf.back() = 1.0;

                int prev = left;
                for (int t = 1; t < k_seg; ++t)
                {
                    const double target_q = static_cast<double>(t) / static_cast<double>(k_seg);
                    const int min_cut = prev + 1;
                    const int max_cut = right - (k_seg - t);
                    int best_cut = min_cut;
                    double best_diff = std::numeric_limits<double>::infinity();
                    for (int cand = min_cut; cand <= max_cut; ++cand)
                    {
                        const double diff = std::fabs(cdf[static_cast<std::size_t>(cand - left)] - target_q);
                        if (diff < best_diff)
                        {
                            best_diff = diff;
                            best_cut = cand;
                        }
                    }
                    seg_bins.emplace_back(prev, best_cut);
                    prev = best_cut;
                }
                seg_bins.emplace_back(prev, right);
            }

            // Merge right-to-left until every bin inside this pinned segment passes feasibility.
            int idx = static_cast<int>(seg_bins.size()) - 1;
            while (idx >= 0)
            {
                const auto &[b, e] = seg_bins[static_cast<std::size_t>(idx)];
                if (m.is_feasible(b, e))
                {
                    --idx;
                    continue;
                }
                if (idx > 0)
                {
                    seg_bins[static_cast<std::size_t>(idx - 1)].second = e;
                    seg_bins.erase(seg_bins.begin() + idx);
                    --idx;
                }
                else if (seg_bins.size() > 1)
                {
                    seg_bins[0].second = seg_bins[1].second;
                    seg_bins.erase(seg_bins.begin() + 1);
                }
                else
                {
                    break;
                }
            }

            all_bins.insert(all_bins.end(), seg_bins.begin(), seg_bins.end());
        }

        return all_bins;
    }

    AdaptiveBinningResult finalize_result(const BinMetrics &m,
                                          const std::vector<std::pair<int, int>> &bins,
                                          const AdaptiveBinningSpec &spec)
    {
        if (bins.empty())
            throw std::runtime_error("syst::derive_adaptive_binning: produced zero bins");

        AdaptiveBinningResult out;
        out.policy_name = spec.policy_name;
        out.policy_version = spec.policy_version;
        out.bin_edges.reserve(bins.size() + 1);
        out.bin_edges.push_back(m.fine_edges[static_cast<std::size_t>(bins.front().first)]);

        for (const auto &[begin, end] : bins)
        {
            out.fine_bin_begin.push_back(begin);
            out.fine_bin_end.push_back(end);
            out.bin_edges.push_back(m.fine_edges[static_cast<std::size_t>(end)]);

            const double s = m.sum_sig(begin, end);
            const double b = m.sum_bkg(begin, end);
            const double tot = s + b;
            const double w2 = m.sum_w2(begin, end);
            const double fs = m.frac_stat(begin, end);
            const double fi = m.fisher_info(begin, end);

            out.signal_nominal.push_back(s);
            out.background_nominal.push_back(b);
            out.reference_nominal.push_back(tot);
            out.reference_sumw2.push_back(w2);
            out.frac_stat.push_back(fs);
            out.fisher_info.push_back(fi);
            out.total_fisher_info += fi;
        }
        return out;
    }

    void validate_binning_map(const AdaptiveBinningResult &binning)
    {
        const std::size_t coarse = binning.fine_bin_begin.size();
        if (coarse == 0 ||
            binning.fine_bin_end.size() != coarse ||
            binning.bin_edges.size() != coarse + 1)
        {
            throw std::runtime_error("syst::AdaptiveBinning: malformed AdaptiveBinningResult");
        }
        if (binning.fine_bin_begin.front() != 0)
            throw std::runtime_error("syst::AdaptiveBinning: binning must start at fine bin 0");
        for (std::size_t c = 0; c < coarse; ++c)
        {
            if (binning.fine_bin_begin[c] >= binning.fine_bin_end[c])
                throw std::runtime_error("syst::AdaptiveBinning: empty coarse bin range");
            if (c > 0 && binning.fine_bin_begin[c] != binning.fine_bin_end[c - 1])
                throw std::runtime_error("syst::AdaptiveBinning: non-contiguous coarse bin range");
            if (!(binning.bin_edges[c + 1] > binning.bin_edges[c]))
                throw std::runtime_error("syst::AdaptiveBinning: bin_edges must be strictly increasing");
        }
    }

    std::vector<double> sigma_from_shifts(const std::vector<double> &shift_vectors,
                                          int row_count,
                                          int nbins)
    {
        std::vector<double> sigma(static_cast<std::size_t>(nbins), 0.0);
        if (row_count <= 0 || shift_vectors.empty())
            return sigma;
        for (int r = 0; r < row_count; ++r)
        {
            for (int b = 0; b < nbins; ++b)
            {
                const double s = shift_vectors[static_cast<std::size_t>(r) * static_cast<std::size_t>(nbins) +
                                               static_cast<std::size_t>(b)];
                sigma[static_cast<std::size_t>(b)] += s * s;
            }
        }
        for (double &v : sigma)
            v = std::sqrt(std::max(0.0, v));
        return sigma;
    }

    std::vector<double> sigma_from_covariance_flat(const std::vector<double> &cov, int nbins)
    {
        std::vector<double> sigma(static_cast<std::size_t>(nbins), 0.0);
        if (cov.empty())
            return sigma;
        for (int b = 0; b < nbins; ++b)
        {
            const double var = cov[static_cast<std::size_t>(b) * static_cast<std::size_t>(nbins) +
                                   static_cast<std::size_t>(b)];
            sigma[static_cast<std::size_t>(b)] = std::sqrt(std::max(0.0, var));
        }
        return sigma;
    }

    DistributionIO::UniverseFamily rebin_family(const DistributionIO::UniverseFamily &source,
                                                const std::vector<double> &coarse_nominal,
                                                const AdaptiveBinningResult &binning)
    {
        DistributionIO::UniverseFamily out;
        if (source.empty())
            return out;

        const int coarse_nbins = binning.coarse_nbins();
        const int fine_nbins = binning.fine_nbins();
        const bool same_grid = (coarse_nbins == fine_nbins);

        out.branch_name = source.branch_name;
        out.n_variations = source.n_variations;
        out.eigen_rank = source.eigen_rank;
        out.eigenvalues = source.eigenvalues;
        out.covariance = syst::rebin_covariance(source.covariance, binning);
        if (source.n_variations > 0 && !source.universe_histograms.empty())
        {
            out.universe_histograms = syst::rebin_bin_major_payload(
                source.universe_histograms,
                static_cast<int>(source.n_variations),
                binning);
        }
        if (source.eigen_rank > 0 && !source.eigenmodes.empty())
        {
            out.eigenmodes = syst::rebin_bin_major_payload(
                source.eigenmodes,
                source.eigen_rank,
                binning);
        }

        if (!out.covariance.empty())
        {
            out.sigma = sigma_from_covariance_flat(out.covariance, coarse_nbins);
        }
        else if (!out.universe_histograms.empty() && out.n_variations > 0)
        {
            out.sigma.assign(static_cast<std::size_t>(coarse_nbins), 0.0);
            const int nu = static_cast<int>(out.n_variations);
            for (int b = 0; b < coarse_nbins; ++b)
            {
                double acc = 0.0;
                for (int u = 0; u < nu; ++u)
                {
                    const double diff =
                        out.universe_histograms[static_cast<std::size_t>(b) * static_cast<std::size_t>(nu) +
                                                static_cast<std::size_t>(u)] -
                        coarse_nominal[static_cast<std::size_t>(b)];
                    acc += diff * diff;
                }
                out.sigma[static_cast<std::size_t>(b)] = std::sqrt(std::max(0.0, acc / static_cast<double>(nu)));
            }
        }
        else if (!out.eigenmodes.empty() && out.eigen_rank > 0)
        {
            out.sigma.assign(static_cast<std::size_t>(coarse_nbins), 0.0);
            for (int b = 0; b < coarse_nbins; ++b)
            {
                double acc = 0.0;
                for (int m = 0; m < out.eigen_rank; ++m)
                {
                    const double val =
                        out.eigenmodes[static_cast<std::size_t>(b) * static_cast<std::size_t>(out.eigen_rank) +
                                       static_cast<std::size_t>(m)];
                    acc += val * val;
                }
                out.sigma[static_cast<std::size_t>(b)] = std::sqrt(std::max(0.0, acc));
            }
        }
        else if (same_grid)
        {
            out.sigma = source.sigma;
        }
        else
        {
            throw std::runtime_error(
                "syst::rebin_spectrum: cached sigma-only family " + source.branch_name +
                " cannot be rebinned; rebuild the cache with covariance, eigenmodes, or retained universe histograms");
        }

        return out;
    }
}

namespace syst
{
    const char *adaptive_binning_method_name(AdaptiveBinningMethod method) noexcept
    {
        switch (method)
        {
        case AdaptiveBinningMethod::kTransfoD:
            return "TransfoD";
        case AdaptiveBinningMethod::kFisherOptimalDP:
            return "FisherOptimalDP";
        case AdaptiveBinningMethod::kMixtureQuantileMerge:
            return "MixtureQuantileMerge";
        }
        return "Unknown";
    }

    AdaptiveBinInputs make_adaptive_bin_inputs(
        const std::vector<DistributionIO::Spectrum> &signal_spectra,
        const std::vector<DistributionIO::Spectrum> &background_spectra)
    {
        const DistributionIO::Spectrum *ref = nullptr;
        if (!signal_spectra.empty())
            ref = &signal_spectra.front();
        else if (!background_spectra.empty())
            ref = &background_spectra.front();
        else
            throw std::runtime_error("syst::make_adaptive_bin_inputs: at least one spectrum is required");

        AdaptiveBinInputs inputs;
        inputs.fine_nbins = ref->spec.nbins;
        inputs.xmin = ref->spec.xmin;
        inputs.xmax = ref->spec.xmax;
        if (inputs.fine_nbins <= 0 || !(inputs.xmax > inputs.xmin))
            throw std::runtime_error("syst::make_adaptive_bin_inputs: invalid reference histogram range");

        const std::size_t n = static_cast<std::size_t>(inputs.fine_nbins);
        inputs.signal_nominal.assign(n, 0.0);
        inputs.signal_sumw2.assign(n, 0.0);
        inputs.background_nominal.assign(n, 0.0);
        inputs.background_sumw2.assign(n, 0.0);

        for (const auto &s : signal_spectra)
            accumulate_spectrum_into_inputs(s, true, inputs);
        for (const auto &b : background_spectra)
            accumulate_spectrum_into_inputs(b, false, inputs);

        return inputs;
    }

    AdaptiveBinInputs make_adaptive_bin_inputs(
        const std::vector<DistributionIO::Spectrum> &expected_spectra)
    {
        return make_adaptive_bin_inputs(expected_spectra, {});
    }

    AdaptiveBinningResult derive_adaptive_binning(const AdaptiveBinInputs &inputs,
                                                  const AdaptiveBinningSpec &spec)
    {
        const BinMetrics metrics = build_metrics(inputs, spec);
        const std::vector<int> forced_cuts = resolve_forced_cuts(metrics, spec);

        std::vector<std::pair<int, int>> bins;
        switch (spec.method)
        {
        case AdaptiveBinningMethod::kTransfoD:
            bins = solve_transfo_d(metrics, forced_cuts, spec);
            break;
        case AdaptiveBinningMethod::kFisherOptimalDP:
            bins = solve_fisher_dp(metrics, forced_cuts, spec);
            break;
        case AdaptiveBinningMethod::kMixtureQuantileMerge:
            bins = solve_mixture_quantile_merge(metrics, forced_cuts, spec);
            break;
        }
        return finalize_result(metrics, bins, spec);
    }

    AdaptiveBinningResult derive_adaptive_binning(
        const std::vector<DistributionIO::Spectrum> &signal_spectra,
        const std::vector<DistributionIO::Spectrum> &background_spectra,
        const AdaptiveBinningSpec &spec)
    {
        return derive_adaptive_binning(make_adaptive_bin_inputs(signal_spectra, background_spectra), spec);
    }

    AdaptiveBinningResult derive_adaptive_binning(
        const DistributionIO::Spectrum &signal_spectrum,
        const DistributionIO::Spectrum &background_spectrum,
        const AdaptiveBinningSpec &spec)
    {
        return derive_adaptive_binning(
            make_adaptive_bin_inputs(
                std::vector<DistributionIO::Spectrum>{signal_spectrum},
                std::vector<DistributionIO::Spectrum>{background_spectrum}),
            spec);
    }

    std::vector<double> rebin_values(const std::vector<double> &source,
                                     const AdaptiveBinningResult &binning)
    {
        if (source.empty())
            return {};
        validate_binning_map(binning);
        const int fine_nbins = binning.fine_nbins();
        if (source.size() != static_cast<std::size_t>(fine_nbins))
            throw std::runtime_error("syst::rebin_values: source size does not match fine bins");

        const int coarse_nbins = binning.coarse_nbins();
        std::vector<double> out(static_cast<std::size_t>(coarse_nbins), 0.0);
        for (int c = 0; c < coarse_nbins; ++c)
        {
            double sum = 0.0;
            for (int f = binning.fine_bin_begin[static_cast<std::size_t>(c)];
                 f < binning.fine_bin_end[static_cast<std::size_t>(c)];
                 ++f)
            {
                sum += source[static_cast<std::size_t>(f)];
            }
            out[static_cast<std::size_t>(c)] = sum;
        }
        return out;
    }

    std::vector<double> rebin_covariance(const std::vector<double> &source_covariance,
                                         const AdaptiveBinningResult &binning)
    {
        if (source_covariance.empty())
            return {};
        validate_binning_map(binning);
        const int fine_nbins = binning.fine_nbins();
        const int coarse_nbins = binning.coarse_nbins();
        if (source_covariance.size() != static_cast<std::size_t>(fine_nbins) * static_cast<std::size_t>(fine_nbins))
            throw std::runtime_error("syst::rebin_covariance: covariance payload size mismatch");

        std::vector<double> out(static_cast<std::size_t>(coarse_nbins) * static_cast<std::size_t>(coarse_nbins), 0.0);
        for (int cr = 0; cr < coarse_nbins; ++cr)
        {
            const int r_begin = binning.fine_bin_begin[static_cast<std::size_t>(cr)];
            const int r_end = binning.fine_bin_end[static_cast<std::size_t>(cr)];
            for (int cc = 0; cc < coarse_nbins; ++cc)
            {
                const int c_begin = binning.fine_bin_begin[static_cast<std::size_t>(cc)];
                const int c_end = binning.fine_bin_end[static_cast<std::size_t>(cc)];
                double sum = 0.0;
                for (int fr = r_begin; fr < r_end; ++fr)
                {
                    for (int fc = c_begin; fc < c_end; ++fc)
                    {
                        sum += source_covariance[static_cast<std::size_t>(fr) * static_cast<std::size_t>(fine_nbins) +
                                                 static_cast<std::size_t>(fc)];
                    }
                }
                out[static_cast<std::size_t>(cr) * static_cast<std::size_t>(coarse_nbins) +
                    static_cast<std::size_t>(cc)] = sum;
            }
        }
        return out;
    }

    std::vector<double> rebin_source_major_payload(const std::vector<double> &source_payload,
                                                   int row_count,
                                                   const AdaptiveBinningResult &binning)
    {
        if (source_payload.empty() || row_count <= 0)
            return {};
        validate_binning_map(binning);
        const int fine_nbins = binning.fine_nbins();
        const int coarse_nbins = binning.coarse_nbins();
        if (source_payload.size() != static_cast<std::size_t>(row_count) * static_cast<std::size_t>(fine_nbins))
            throw std::runtime_error("syst::rebin_source_major_payload: payload size mismatch");

        std::vector<double> out(static_cast<std::size_t>(row_count) * static_cast<std::size_t>(coarse_nbins), 0.0);
        for (int row = 0; row < row_count; ++row)
        {
            for (int c = 0; c < coarse_nbins; ++c)
            {
                double sum = 0.0;
                for (int f = binning.fine_bin_begin[static_cast<std::size_t>(c)];
                     f < binning.fine_bin_end[static_cast<std::size_t>(c)];
                     ++f)
                {
                    sum += source_payload[static_cast<std::size_t>(row) * static_cast<std::size_t>(fine_nbins) +
                                          static_cast<std::size_t>(f)];
                }
                out[static_cast<std::size_t>(row) * static_cast<std::size_t>(coarse_nbins) +
                    static_cast<std::size_t>(c)] = sum;
            }
        }
        return out;
    }

    std::vector<double> rebin_bin_major_payload(const std::vector<double> &source_payload,
                                                int column_count,
                                                const AdaptiveBinningResult &binning)
    {
        if (source_payload.empty() || column_count <= 0)
            return {};
        validate_binning_map(binning);
        const int fine_nbins = binning.fine_nbins();
        const int coarse_nbins = binning.coarse_nbins();
        if (source_payload.size() != static_cast<std::size_t>(fine_nbins) * static_cast<std::size_t>(column_count))
            throw std::runtime_error("syst::rebin_bin_major_payload: payload size mismatch");

        std::vector<double> out(static_cast<std::size_t>(coarse_nbins) * static_cast<std::size_t>(column_count), 0.0);
        for (int c = 0; c < coarse_nbins; ++c)
        {
            for (int f = binning.fine_bin_begin[static_cast<std::size_t>(c)];
                 f < binning.fine_bin_end[static_cast<std::size_t>(c)];
                 ++f)
            {
                for (int col = 0; col < column_count; ++col)
                {
                    out[static_cast<std::size_t>(c) * static_cast<std::size_t>(column_count) +
                        static_cast<std::size_t>(col)] +=
                        source_payload[static_cast<std::size_t>(f) * static_cast<std::size_t>(column_count) +
                                       static_cast<std::size_t>(col)];
                }
            }
        }
        return out;
    }

    DistributionIO::Spectrum rebin_spectrum(const DistributionIO::Spectrum &source,
                                            const AdaptiveBinningResult &binning)
    {
        validate_binning_map(binning);
        const int fine_nbins = binning.fine_nbins();
        const int coarse_nbins = binning.coarse_nbins();
        if (source.spec.nbins != fine_nbins)
            throw std::runtime_error("syst::rebin_spectrum: source nbins does not match binning fine_nbins");

        DistributionIO::Spectrum out;
        out.spec = source.spec;
        out.spec.nbins = coarse_nbins;
        out.spec.xmin = binning.bin_edges.front();
        out.spec.xmax = binning.bin_edges.back();

        out.nominal = rebin_values(source.nominal, binning);
        out.sumw2 = rebin_values(source.sumw2, binning);

        out.detector_source_labels = source.detector_source_labels;
        out.detector_sample_keys = source.detector_sample_keys;
        out.detector_source_count = source.detector_source_count;
        out.detector_shift_vectors =
            rebin_source_major_payload(source.detector_shift_vectors, source.detector_source_count, binning);
        out.detector_covariance = rebin_covariance(source.detector_covariance, binning);

        out.detector_template_count = source.detector_template_count;
        out.detector_templates =
            rebin_source_major_payload(source.detector_templates, source.detector_template_count, binning);

        std::vector<double> det_sigma(static_cast<std::size_t>(coarse_nbins), 0.0);
        bool have_det_sigma = false;
        if (!out.detector_covariance.empty())
        {
            det_sigma = sigma_from_covariance_flat(out.detector_covariance, coarse_nbins);
            have_det_sigma = true;
        }
        else if (!out.detector_shift_vectors.empty() && out.detector_source_count > 0)
        {
            det_sigma = sigma_from_shifts(out.detector_shift_vectors, out.detector_source_count, coarse_nbins);
            have_det_sigma = true;
        }

        if (have_det_sigma)
        {
            out.detector_down.resize(static_cast<std::size_t>(coarse_nbins), 0.0);
            out.detector_up.resize(static_cast<std::size_t>(coarse_nbins), 0.0);
            for (int b = 0; b < coarse_nbins; ++b)
            {
                const std::size_t idx = static_cast<std::size_t>(b);
                out.detector_down[idx] = std::max(0.0, out.nominal[idx] - det_sigma[idx]);
                out.detector_up[idx] = out.nominal[idx] + det_sigma[idx];
            }
        }
        else if (!out.detector_templates.empty() && out.detector_template_count > 0)
        {
            out.detector_down = out.nominal;
            out.detector_up = out.nominal;
            for (int t = 0; t < out.detector_template_count; ++t)
            {
                for (int b = 0; b < coarse_nbins; ++b)
                {
                    const double val =
                        out.detector_templates[static_cast<std::size_t>(t) * static_cast<std::size_t>(coarse_nbins) +
                                               static_cast<std::size_t>(b)];
                    out.detector_down[static_cast<std::size_t>(b)] =
                        std::min(out.detector_down[static_cast<std::size_t>(b)], val);
                    out.detector_up[static_cast<std::size_t>(b)] =
                        std::max(out.detector_up[static_cast<std::size_t>(b)], val);
                }
            }
            for (int b = 0; b < coarse_nbins; ++b)
            {
                const std::size_t idx = static_cast<std::size_t>(b);
                det_sigma[idx] = std::max(out.nominal[idx] - out.detector_down[idx],
                                          out.detector_up[idx] - out.nominal[idx]);
            }
            have_det_sigma = true;
        }
        else if (coarse_nbins == fine_nbins && !source.detector_down.empty() && !source.detector_up.empty())
        {
            out.detector_down = source.detector_down;
            out.detector_up = source.detector_up;
            for (int b = 0; b < coarse_nbins; ++b)
            {
                const std::size_t idx = static_cast<std::size_t>(b);
                det_sigma[idx] = std::max(out.nominal[idx] - out.detector_down[idx],
                                          out.detector_up[idx] - out.nominal[idx]);
            }
            have_det_sigma = true;
        }

        out.genie_knob_source_labels = source.genie_knob_source_labels;
        out.genie_knob_source_count = source.genie_knob_source_count;
        out.genie_knob_shift_vectors =
            rebin_source_major_payload(source.genie_knob_shift_vectors, source.genie_knob_source_count, binning);
        out.genie_knob_covariance = rebin_covariance(source.genie_knob_covariance, binning);

        std::vector<double> knob_sigma(static_cast<std::size_t>(coarse_nbins), 0.0);
        if (!out.genie_knob_covariance.empty())
            knob_sigma = sigma_from_covariance_flat(out.genie_knob_covariance, coarse_nbins);
        else if (!out.genie_knob_shift_vectors.empty() && out.genie_knob_source_count > 0)
            knob_sigma = sigma_from_shifts(out.genie_knob_shift_vectors, out.genie_knob_source_count, coarse_nbins);

        out.genie = rebin_family(source.genie, out.nominal, binning);
        out.flux = rebin_family(source.flux, out.nominal, binning);
        out.reint = rebin_family(source.reint, out.nominal, binning);

        const bool have_any_band =
            have_det_sigma ||
            !out.genie_knob_covariance.empty() ||
            !out.genie_knob_shift_vectors.empty() ||
            !out.genie.empty() ||
            !out.flux.empty() ||
            !out.reint.empty();

        if (have_any_band)
        {
            out.total_down.resize(static_cast<std::size_t>(coarse_nbins), 0.0);
            out.total_up.resize(static_cast<std::size_t>(coarse_nbins), 0.0);
            for (int b = 0; b < coarse_nbins; ++b)
            {
                const std::size_t idx = static_cast<std::size_t>(b);
                double var = det_sigma[idx] * det_sigma[idx] + knob_sigma[idx] * knob_sigma[idx];
                if (!out.genie.sigma.empty())
                    var += out.genie.sigma[idx] * out.genie.sigma[idx];
                if (!out.flux.sigma.empty())
                    var += out.flux.sigma[idx] * out.flux.sigma[idx];
                if (!out.reint.sigma.empty())
                    var += out.reint.sigma[idx] * out.reint.sigma[idx];
                const double sigma = std::sqrt(std::max(0.0, var));
                out.total_down[idx] = std::max(0.0, out.nominal[idx] - sigma);
                out.total_up[idx] = out.nominal[idx] + sigma;
            }
        }
        else if (coarse_nbins == fine_nbins && !source.total_down.empty() && !source.total_up.empty())
        {
            out.total_down = source.total_down;
            out.total_up = source.total_up;
        }

        return out;
    }
}
