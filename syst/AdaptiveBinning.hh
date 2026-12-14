#ifndef SYST_ADAPTIVE_BINNING_HH
#define SYST_ADAPTIVE_BINNING_HH

#include <string>
#include <vector>

#include "DistributionIO.hh"

namespace syst
{
    enum class AdaptiveBinningMethod
    {
        kTransfoD,
        kFisherOptimalDP,
        kMixtureQuantileMerge
    };

    struct AdaptiveBinningSpec
    {
        AdaptiveBinningMethod method = AdaptiveBinningMethod::kTransfoD;

        double min_expected = 10.0;
        double min_background = 0.0;
        double max_frac_stat = 0.30;
        double min_effective_entries = 0.0;

        // Optional Collie/export stability guards against systematic shifts.
        double max_rel_syst_shift = 0.0;
        bool require_positive_process_for_shifts = true;

        int min_fine_bins_per_coarse = 1;
        std::vector<double> pinned_edges;

        // Method-specific controls.
        double transfo_signal_weight = 10.0;
        double transfo_background_weight = 5.0;
        int target_bins = 12;
        double mixture_signal_fraction = 0.70;
        bool include_syst_in_fisher = true;

        std::string policy_name = "adaptive_binning_v1";
        int policy_version = 1;
    };

    struct ProcessBinPayload
    {
        std::string name;
        std::vector<double> nominal;
        std::vector<double> sumw2;
        std::vector<std::vector<double>> shift_vectors;
        std::vector<double> covariance;
    };

    struct AdaptiveBinInputs
    {
        int fine_nbins = 0;
        double xmin = 0.0;
        double xmax = 0.0;
        std::vector<double> fine_edges;

        std::vector<double> signal_nominal;
        std::vector<double> signal_sumw2;
        std::vector<double> background_nominal;
        std::vector<double> background_sumw2;

        std::vector<double> total_covariance;
        std::vector<double> total_syst_var_diag;
        std::vector<ProcessBinPayload> processes;
    };

    struct AdaptiveBinningResult
    {
        std::vector<double> bin_edges;
        std::vector<int> fine_bin_begin;
        std::vector<int> fine_bin_end;

        std::vector<double> reference_nominal;
        std::vector<double> reference_sumw2;
        std::vector<double> signal_nominal;
        std::vector<double> background_nominal;
        std::vector<double> frac_stat;
        std::vector<double> fisher_info;
        double total_fisher_info = 0.0;

        std::string policy_name;
        int policy_version = 1;

        int coarse_nbins() const noexcept
        {
            return static_cast<int>(fine_bin_begin.size());
        }

        int fine_nbins() const noexcept
        {
            return fine_bin_end.empty() ? 0 : fine_bin_end.back();
        }
    };

    const char *adaptive_binning_method_name(AdaptiveBinningMethod method) noexcept;

    AdaptiveBinInputs make_adaptive_bin_inputs(
        const std::vector<DistributionIO::Spectrum> &signal_spectra,
        const std::vector<DistributionIO::Spectrum> &background_spectra);

    AdaptiveBinInputs make_adaptive_bin_inputs(
        const std::vector<DistributionIO::Spectrum> &expected_spectra);

    AdaptiveBinningResult derive_adaptive_binning(
        const AdaptiveBinInputs &inputs,
        const AdaptiveBinningSpec &spec = AdaptiveBinningSpec{});

    AdaptiveBinningResult derive_adaptive_binning(
        const std::vector<DistributionIO::Spectrum> &signal_spectra,
        const std::vector<DistributionIO::Spectrum> &background_spectra,
        const AdaptiveBinningSpec &spec = AdaptiveBinningSpec{});

    AdaptiveBinningResult derive_adaptive_binning(
        const DistributionIO::Spectrum &signal_spectrum,
        const DistributionIO::Spectrum &background_spectrum,
        const AdaptiveBinningSpec &spec = AdaptiveBinningSpec{});

    std::vector<double> rebin_values(const std::vector<double> &source,
                                     const AdaptiveBinningResult &binning);

    std::vector<double> rebin_covariance(const std::vector<double> &source_covariance,
                                         const AdaptiveBinningResult &binning);

    std::vector<double> rebin_source_major_payload(const std::vector<double> &source_payload,
                                                   int row_count,
                                                   const AdaptiveBinningResult &binning);

    std::vector<double> rebin_bin_major_payload(const std::vector<double> &source_payload,
                                                int column_count,
                                                const AdaptiveBinningResult &binning);

    DistributionIO::Spectrum rebin_spectrum(const DistributionIO::Spectrum &source,
                                            const AdaptiveBinningResult &binning);
}

#endif // SYST_ADAPTIVE_BINNING_HH
