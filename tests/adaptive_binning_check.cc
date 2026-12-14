#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

#include "AdaptiveBinning.hh"
#include "DistributionIO.hh"

namespace
{
    void require(bool condition, const std::string &message)
    {
        if (!condition)
            throw std::runtime_error("adaptive_binning_check failed: " + message);
    }

    void require_close(double actual, double expected, double tol, const std::string &message)
    {
        const double scale = std::max({1.0, std::fabs(actual), std::fabs(expected)});
        if (std::fabs(actual - expected) > tol * scale)
        {
            throw std::runtime_error(
                "adaptive_binning_check failed: " + message +
                " (actual=" + std::to_string(actual) +
                ", expected=" + std::to_string(expected) + ")");
        }
    }

    template <typename Fn>
    void require_throws(Fn &&fn, const std::string &message)
    {
        bool threw = false;
        try
        {
            fn();
        }
        catch (const std::exception &)
        {
            threw = true;
        }
        require(threw, "expected exception: " + message);
    }

    double gaussian_density(double x, double mean, double sigma)
    {
        const double z = (x - mean) / sigma;
        return std::exp(-0.5 * z * z) / (sigma * std::sqrt(2.0 * std::acos(-1.0)));
    }

    syst::AdaptiveBinInputs make_synthetic_dx_inputs(int fine_nbins = 120)
    {
        syst::AdaptiveBinInputs inputs;
        inputs.fine_nbins = fine_nbins;
        inputs.xmin = -6.0;
        inputs.xmax = 6.0;
        inputs.signal_nominal.assign(static_cast<std::size_t>(fine_nbins), 0.0);
        inputs.signal_sumw2.assign(static_cast<std::size_t>(fine_nbins), 0.0);
        inputs.background_nominal.assign(static_cast<std::size_t>(fine_nbins), 0.0);
        inputs.background_sumw2.assign(static_cast<std::size_t>(fine_nbins), 0.0);
        inputs.total_covariance.assign(static_cast<std::size_t>(fine_nbins * fine_nbins), 0.0);

        const double dx = (inputs.xmax - inputs.xmin) / static_cast<double>(fine_nbins);
        std::vector<double> syst_shift(static_cast<std::size_t>(fine_nbins), 0.0);
        for (int i = 0; i < fine_nbins; ++i)
        {
            const double x = inputs.xmin + (static_cast<double>(i) + 0.5) * dx;
            const double s = 240.0 * gaussian_density(x, 2.4, 1.10) * dx;
            const double b_cc = 4800.0 * gaussian_density(x, -2.1, 1.35) * dx;
            const double b_nc = 1400.0 * gaussian_density(x, -1.5, 1.55) * dx;
            const double b_ext = 850.0 * gaussian_density(x, -2.6, 1.65) * dx;
            const double b = b_cc + b_nc + b_ext;

            const std::size_t idx = static_cast<std::size_t>(i);
            inputs.signal_nominal[idx] = s;
            inputs.signal_sumw2[idx] = 0.25 * s; // 4x oversampled MC effective weight ~0.25
            inputs.background_nominal[idx] = b;
            inputs.background_sumw2[idx] = 0.50 * b;
            syst_shift[idx] = 0.12 * (s + b);
        }

        // Correlated 12% normalization uncertainty across all bins.
        for (int r = 0; r < fine_nbins; ++r)
        {
            for (int c = 0; c < fine_nbins; ++c)
            {
                inputs.total_covariance[static_cast<std::size_t>(r * fine_nbins + c)] =
                    syst_shift[static_cast<std::size_t>(r)] * syst_shift[static_cast<std::size_t>(c)];
            }
        }
        return inputs;
    }

    void check_partition_and_constraints(const syst::AdaptiveBinInputs &inputs,
                                         const syst::AdaptiveBinningResult &res,
                                         const syst::AdaptiveBinningSpec &spec)
    {
        const int coarse = res.coarse_nbins();
        require(coarse >= 1, "coarse_nbins >= 1");
        require(static_cast<int>(res.bin_edges.size()) == coarse + 1, "bin_edges size");
        require(static_cast<int>(res.fine_bin_end.size()) == coarse, "fine_bin_end size");
        require(res.fine_bin_begin.front() == 0, "starts at fine bin 0");
        require(res.fine_bin_end.back() == inputs.fine_nbins, "ends at fine_nbins");
        require_close(res.bin_edges.front(), inputs.xmin, 1e-12, "left domain edge");
        require_close(res.bin_edges.back(), inputs.xmax, 1e-12, "right domain edge");

        double tot_s_in = 0.0;
        double tot_b_in = 0.0;
        for (int i = 0; i < inputs.fine_nbins; ++i)
        {
            tot_s_in += inputs.signal_nominal[static_cast<std::size_t>(i)];
            tot_b_in += inputs.background_nominal[static_cast<std::size_t>(i)];
        }

        double tot_s_out = 0.0;
        double tot_b_out = 0.0;
        for (int c = 0; c < coarse; ++c)
        {
            const std::size_t idx = static_cast<std::size_t>(c);
            require(res.bin_edges[idx + 1] > res.bin_edges[idx], "strictly increasing edges");
            require(res.fine_bin_end[idx] - res.fine_bin_begin[idx] >= spec.min_fine_bins_per_coarse,
                    "min_fine_bins_per_coarse");
            if (c > 0)
                require(res.fine_bin_begin[idx] == res.fine_bin_end[idx - 1], "contiguous fine bins");

            require(res.reference_nominal[idx] + 1e-9 >= spec.min_expected, "min_expected satisfied");
            require(res.background_nominal[idx] + 1e-9 >= spec.min_background, "min_background satisfied");
            if (spec.max_frac_stat > 0.0)
                require(res.frac_stat[idx] <= spec.max_frac_stat + 1e-9, "max_frac_stat satisfied");

            tot_s_out += res.signal_nominal[idx];
            tot_b_out += res.background_nominal[idx];
        }
        require_close(tot_s_out, tot_s_in, 1e-11, "signal yield conserved");
        require_close(tot_b_out, tot_b_in, 1e-11, "background yield conserved");
    }

    void test_all_three_methods_and_pins()
    {
        const auto inputs = make_synthetic_dx_inputs(120);

        for (auto method : {syst::AdaptiveBinningMethod::kTransfoD,
                            syst::AdaptiveBinningMethod::kFisherOptimalDP,
                            syst::AdaptiveBinningMethod::kMixtureQuantileMerge})
        {
            syst::AdaptiveBinningSpec spec;
            spec.method = method;
            spec.min_expected = 10.0;
            spec.min_background = 3.0;
            spec.max_frac_stat = 0.25;
            spec.min_fine_bins_per_coarse = 2;
            spec.pinned_edges = {0.5};
            spec.transfo_signal_weight = 8.0;
            spec.transfo_background_weight = 4.0;
            spec.target_bins = 14;
            spec.mixture_signal_fraction = 0.7;

            const auto res = syst::derive_adaptive_binning(inputs, spec);
            check_partition_and_constraints(inputs, res, spec);

            bool found_pin = false;
            for (double edge : res.bin_edges)
            {
                if (std::fabs(edge - 0.5) < 1e-9)
                    found_pin = true;
            }
            require(found_pin, std::string("pinned edge 0.5 preserved for ") +
                                   syst::adaptive_binning_method_name(method));
        }

        // Verify DP achieves >= Fisher info of other methods at matching target bin budget.
        syst::AdaptiveBinningSpec td_spec;
        td_spec.method = syst::AdaptiveBinningMethod::kTransfoD;
        td_spec.min_expected = 10.0;
        td_spec.max_frac_stat = 0.25;
        const auto td = syst::derive_adaptive_binning(inputs, td_spec);

        syst::AdaptiveBinningSpec dp_spec = td_spec;
        dp_spec.method = syst::AdaptiveBinningMethod::kFisherOptimalDP;
        dp_spec.target_bins = td.coarse_nbins();
        const auto dp = syst::derive_adaptive_binning(inputs, dp_spec);
        require(dp.total_fisher_info + 1e-12 >= td.total_fisher_info,
                "DP Fisher info >= TransfoD Fisher info at same bin count");
    }

    void test_dp_zero_signal_background_balance()
    {
        syst::AdaptiveBinInputs inputs;
        inputs.fine_nbins = 20;
        inputs.xmin = 0.0;
        inputs.xmax = 20.0;
        inputs.signal_nominal.assign(20, 0.0);
        inputs.background_nominal.assign(20, 100.0);
        inputs.signal_nominal[19] = 50.0;

        syst::AdaptiveBinningSpec spec;
        spec.method = syst::AdaptiveBinningMethod::kFisherOptimalDP;
        spec.min_expected = 50.0;
        spec.max_frac_stat = 0.25;
        spec.target_bins = 5;
        spec.include_syst_in_fisher = false;

        const auto res = syst::derive_adaptive_binning(inputs, spec);
        require(res.coarse_nbins() == 5, "DP uses target_bins across S=0 region");
        // Last bin should isolate the signal bin [19, 20), and first 19 bins split ~4.75 fine bins each.
        require(res.fine_bin_begin.back() == 19 && res.fine_bin_end.back() == 20,
                "DP isolates signal-bearing bin");
        for (int c = 0; c < 4; ++c)
        {
            const int width = res.fine_bin_end[static_cast<std::size_t>(c)] -
                              res.fine_bin_begin[static_cast<std::size_t>(c)];
            require(width >= 4 && width <= 5, "DP splits S=0 background region into balanced quantiles");
        }
    }

    void test_collie_process_stability_guards()
    {
        syst::AdaptiveBinInputs inputs;
        inputs.fine_nbins = 8;
        inputs.xmin = 0.0;
        inputs.xmax = 8.0;
        inputs.signal_nominal = {5, 10, 15, 20, 30, 40, 20, 10};
        inputs.background_nominal = {100, 100, 80, 60, 40, 20, 10, 5};

        // Background process has nominal == 0 in bin 7, but non-zero systematic shift in bin 7,
        // and huge >100% relative shift in bin 6 that stabilizes when merged with bins 5..7.
        syst::ProcessBinPayload bkg_proc;
        bkg_proc.name = "bkg";
        bkg_proc.nominal = {100, 100, 80, 60, 40, 20, 10, 0};
        bkg_proc.shift_vectors = {{2.0, 2.0, 2.0, 2.0, 2.0, 2.0, 11.0, 2.0}};
        inputs.processes.push_back(bkg_proc);

        for (auto method : {syst::AdaptiveBinningMethod::kTransfoD,
                            syst::AdaptiveBinningMethod::kFisherOptimalDP,
                            syst::AdaptiveBinningMethod::kMixtureQuantileMerge})
        {
            syst::AdaptiveBinningSpec spec;
            spec.method = method;
            spec.min_expected = 10.0;
            spec.max_frac_stat = 0.40;
            spec.max_rel_syst_shift = 0.80;
            spec.require_positive_process_for_shifts = true;
            spec.target_bins = 5;
            spec.transfo_signal_weight = 4.0;
            spec.transfo_background_weight = 4.0;

            const auto res = syst::derive_adaptive_binning(inputs, spec);
            for (int c = 0; c < res.coarse_nbins(); ++c)
            {
                const int b = res.fine_bin_begin[static_cast<std::size_t>(c)];
                const int e = res.fine_bin_end[static_cast<std::size_t>(c)];
                double nom = 0.0;
                double shift = 0.0;
                for (int f = b; f < e; ++f)
                {
                    nom += bkg_proc.nominal[static_cast<std::size_t>(f)];
                    shift += bkg_proc.shift_vectors[0][static_cast<std::size_t>(f)];
                }
                require(nom > 0.0, "no zero-nominal bin with non-zero shift");
                require(std::fabs(shift) / nom <= 0.80 + 1e-9, "relative syst shift <= 0.80");
            }
        }
    }

    void test_spectrum_integration_and_rebinning()
    {
        constexpr int n = 6;
        DistributionIO::Spectrum sig;
        sig.spec.sample_key = "signal";
        sig.spec.branch_expr = "dx";
        sig.spec.nbins = n;
        sig.spec.xmin = 0.0;
        sig.spec.xmax = 6.0;
        sig.nominal = {1.0, 2.0, 4.0, 12.0, 20.0, 6.0};
        sig.sumw2 = {0.5, 1.0, 2.0, 4.0, 5.0, 3.0};
        sig.detector_source_labels = {"sce"};
        sig.detector_sample_keys = {"signal-sce"};
        sig.detector_source_count = 1;
        sig.detector_shift_vectors = {0.1, 0.2, 0.3, -0.5, 1.0, 0.4};
        sig.detector_covariance.assign(n * n, 0.0);
        for (int r = 0; r < n; ++r)
        {
            for (int c = 0; c < n; ++c)
            {
                sig.detector_covariance[static_cast<std::size_t>(r * n + c)] =
                    sig.detector_shift_vectors[static_cast<std::size_t>(r)] *
                    sig.detector_shift_vectors[static_cast<std::size_t>(c)];
            }
        }

        sig.genie_knob_source_labels = {"MaCCQE"};
        sig.genie_knob_source_count = 1;
        sig.genie_knob_shift_vectors = {0.05, 0.1, 0.2, 0.6, 1.2, 0.3};
        sig.genie_knob_covariance.assign(n * n, 0.0);
        for (int r = 0; r < n; ++r)
        {
            for (int c = 0; c < n; ++c)
            {
                sig.genie_knob_covariance[static_cast<std::size_t>(r * n + c)] =
                    sig.genie_knob_shift_vectors[static_cast<std::size_t>(r)] *
                    sig.genie_knob_shift_vectors[static_cast<std::size_t>(c)];
            }
        }

        // Flux with retained universes only (2 universes, bin-major).
        sig.flux.branch_name = "weightsPPFX";
        sig.flux.n_variations = 2;
        sig.flux.universe_histograms = {
            1.1, 0.9,
            2.2, 1.8,
            4.4, 3.6,
            13.2, 10.8,
            22.0, 18.0,
            6.6, 5.4};

        // Reint with eigenmodes only (1 mode, bin-major).
        sig.reint.branch_name = "weightsReint";
        sig.reint.n_variations = 100;
        sig.reint.eigen_rank = 1;
        sig.reint.eigenvalues = {1.0};
        sig.reint.eigenmodes = {0.1, 0.1, 0.2, 0.5, 0.8, 0.2};

        DistributionIO::Spectrum bkg;
        bkg.spec = sig.spec;
        bkg.spec.sample_key = "overlay";
        bkg.nominal = {30.0, 25.0, 20.0, 10.0, 5.0, 2.0};
        bkg.sumw2 = {15.0, 12.5, 10.0, 5.0, 2.5, 1.0};

        syst::AdaptiveBinningSpec spec;
        spec.method = syst::AdaptiveBinningMethod::kTransfoD;
        spec.min_expected = 15.0;
        spec.max_frac_stat = 0.35;
        spec.transfo_signal_weight = 3.0;
        spec.transfo_background_weight = 2.0;

        const auto binning = syst::derive_adaptive_binning(sig, bkg, spec);
        require(binning.coarse_nbins() >= 2 && binning.coarse_nbins() < n, "reduces bins cleanly");

        const auto coarse_sig = syst::rebin_spectrum(sig, binning);
        require(coarse_sig.spec.nbins == binning.coarse_nbins(), "coarse spec nbins updated");

        const double fine_nom_sum = std::accumulate(sig.nominal.begin(), sig.nominal.end(), 0.0);
        const double coarse_nom_sum = std::accumulate(coarse_sig.nominal.begin(), coarse_sig.nominal.end(), 0.0);
        require_close(coarse_nom_sum, fine_nom_sum, 1e-12, "spectrum nominal conserved");

        const double fine_det_total_var =
            std::accumulate(sig.detector_covariance.begin(), sig.detector_covariance.end(), 0.0);
        const double coarse_det_total_var =
            std::accumulate(coarse_sig.detector_covariance.begin(), coarse_sig.detector_covariance.end(), 0.0);
        require_close(coarse_det_total_var, fine_det_total_var, 1e-12, "sum of covariance matrix entries conserved");

        // Verify flux sigma recomputed from retained universes (10% coherent shift in every bin).
        for (int c = 0; c < binning.coarse_nbins(); ++c)
        {
            require_close(coarse_sig.flux.sigma[static_cast<std::size_t>(c)],
                          0.10 * coarse_sig.nominal[static_cast<std::size_t>(c)],
                          1e-12,
                          "flux sigma exact from rebinned universes");
        }

        // Verify sigma-only family refuses coarsening.
        DistributionIO::Spectrum sigma_only = sig;
        sigma_only.genie.branch_name = "weightsGenie";
        sigma_only.genie.sigma.assign(n, 0.5);
        require_throws([&]() { (void)syst::rebin_spectrum(sigma_only, binning); },
                       "sigma-only family throws on coarsening");
    }

    void test_validation_errors()
    {
        auto inputs = make_synthetic_dx_inputs(20);
        inputs.signal_nominal[0] = -1.0;
        require_throws([&]() { (void)syst::derive_adaptive_binning(inputs); }, "negative nominal throws");

        auto ok_inputs = make_synthetic_dx_inputs(20);
        syst::AdaptiveBinningSpec dp_bad;
        dp_bad.method = syst::AdaptiveBinningMethod::kFisherOptimalDP;
        dp_bad.pinned_edges = {-2.0, 2.0}; // 3 segments
        dp_bad.target_bins = 2;
        require_throws([&]() { (void)syst::derive_adaptive_binning(ok_inputs, dp_bad); },
                       "target_bins < pinned segments throws");

        syst::AdaptiveBinningSpec infeasible_pin;
        infeasible_pin.pinned_edges = {5.5}; // [5.5, 6.0] has almost zero yield
        infeasible_pin.min_expected = 50.0;
        require_throws([&]() { (void)syst::derive_adaptive_binning(ok_inputs, infeasible_pin); },
                       "infeasible pinned segment throws");
    }
}

int main()
{
    try
    {
        test_all_three_methods_and_pins();
        test_dp_zero_signal_background_balance();
        test_collie_process_stability_guards();
        test_spectrum_integration_and_rebinning();
        test_validation_errors();
    }
    catch (const std::exception &ex)
    {
        std::cerr << ex.what() << '\n';
        return 1;
    }
    std::cout << "adaptive_binning_check=ok\n";
    return 0;
}
