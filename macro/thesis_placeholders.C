// Generates ROOT placeholder plots for ../thesis using ThesisStyle and test.root.
// Intended to run inside the ROOT Docker container via tools/render-thesis-placeholders.sh.

#include "/thesis/macros/thesis_style.C"

#include <TAxis.h>
#include <TBox.h>
#include <TCanvas.h>
#include <TColor.h>
#include <TEfficiency.h>
#include <TF1.h>
#include <TFile.h>
#include <TGaxis.h>
#include <TGraph.h>
#include <TGraphAsymmErrors.h>
#include <TH1D.h>
#include <TH2D.h>
#include <TH2F.h>
#include <THStack.h>
#include <TLatex.h>
#include <TLegend.h>
#include <TLegendEntry.h>
#include <TLine.h>
#include <TRandom3.h>
#include <TROOT.h>
#include <TStyle.h>
#include <TSystem.h>
#include <TTree.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ThesisPlaceholders {

constexpr double kActiveMinX = 0.0;
constexpr double kActiveMaxX = 256.35;
constexpr double kActiveMinY = -116.5;
constexpr double kActiveMaxY = 116.5;
constexpr double kActiveMinZ = 0.0;
constexpr double kActiveMaxZ = 1036.8;
constexpr double kFvMargin = 10.0;
constexpr double kExcludedZMin = 675.0;
constexpr double kExcludedZMax = 775.0;

bool in_canonical_fv(float x, float y, float z)
{
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
        return false;
    }
    if (x < kActiveMinX + kFvMargin || x > kActiveMaxX - kFvMargin) {
        return false;
    }
    if (y < kActiveMinY + kFvMargin || y > kActiveMaxY - kFvMargin) {
        return false;
    }
    if (z < kActiveMinZ + kFvMargin || z > kActiveMaxZ - kFvMargin) {
        return false;
    }
    if (z > kExcludedZMin && z < kExcludedZMax) {
        return false;
    }
    return true;
}

double sanitise_cv_weight(double w)
{
    return (std::isfinite(w) && w > 0.0) ? w : 1.0;
}

double decode_universe_weight(unsigned short raw)
{
    if (raw == 65535U) {
        return 1.0;
    }
    const double w = static_cast<double>(raw) / 1000.0;
    return (std::isfinite(w) && w > 0.0) ? w : 1.0;
}

int find_bin(int nbins, double xmin, double xmax, double value)
{
    if (!std::isfinite(value) || value < xmin || value > xmax) {
        return -1;
    }
    if (value == xmax) {
        return nbins - 1;
    }
    const double width = (xmax - xmin) / static_cast<double>(nbins);
    const int idx = static_cast<int>((value - xmin) / width);
    return (idx >= 0 && idx < nbins) ? idx : -1;
}

void setup_1d_canvas(
    TCanvas& canvas,
    const ThesisStyle::CanvasLayout& layout,
    double top_margin = -1.0,
    double bottom_margin = -1.0,
    bool grid_y = false)
{
    ThesisStyle::style_canvas(canvas, layout);
    canvas.SetTickx(1);
    canvas.SetTicky(layout.right_axis ? 0 : 1);
    canvas.SetGridy(grid_y ? 1 : 0);
    if (top_margin > 0.0) {
        canvas.SetTopMargin(top_margin);
    }
    if (bottom_margin > 0.0) {
        canvas.SetBottomMargin(bottom_margin);
    }
}

void setup_heatmap_canvas(TCanvas& canvas, double top_margin = -1.0)
{
    ThesisStyle::style_wide_heatmap_canvas(canvas);
    canvas.SetTickx(1);
    canvas.SetTicky(1);
    if (top_margin > 0.0) {
        canvas.SetTopMargin(top_margin);
    }
}

void style_frame(TH2D& frame, const char* x_title, const char* y_title)
{
    frame.SetStats(false);
    frame.SetTitle("");
    frame.GetXaxis()->SetTitle(x_title);
    frame.GetYaxis()->SetTitle(y_title);
    frame.GetXaxis()->SetNdivisions(510);
    frame.GetYaxis()->SetNdivisions(506);
    frame.GetXaxis()->SetTitleFont(42);
    frame.GetYaxis()->SetTitleFont(42);
    frame.GetXaxis()->SetLabelFont(42);
    frame.GetYaxis()->SetLabelFont(42);
    frame.GetXaxis()->SetTitleSize(ThesisStyle::kAxisTitleSize);
    frame.GetYaxis()->SetTitleSize(ThesisStyle::kAxisTitleSize);
    frame.GetXaxis()->SetLabelSize(ThesisStyle::kAxisLabelSize);
    frame.GetYaxis()->SetLabelSize(ThesisStyle::kAxisLabelSize);
    frame.GetXaxis()->SetTitleOffset(1.03);
    frame.GetYaxis()->SetTitleOffset(1.10);
    frame.GetXaxis()->SetTickLength(0.018);
    frame.GetYaxis()->SetTickLength(0.018);
    frame.GetXaxis()->SetAxisColor(kBlack);
    frame.GetYaxis()->SetAxisColor(kBlack);
    frame.GetXaxis()->SetLabelColor(kBlack);
    frame.GetYaxis()->SetLabelColor(kBlack);
    frame.GetXaxis()->SetTitleColor(kBlack);
    frame.GetYaxis()->SetTitleColor(kBlack);
    frame.Draw("AXIS");
}

void draw_header_note(
    const char* text,
    double x_ndc,
    double y_ndc = 0.938,
    double text_size = 0.0215)
{
    TLatex label;
    label.SetNDC(true);
    label.SetTextFont(42);
    label.SetTextSize(text_size);
    label.SetTextAlign(12);
    label.SetTextColor(TColor::GetColor("#374151"));
    label.DrawLatex(x_ndc, y_ndc, text);
}

void style_category_hist(
    TH1& hist,
    const char* fill_hex,
    const char* line_hex,
    int fill_style = 1001,
    int line_width = 1)
{
    hist.SetFillColor(TColor::GetColor(fill_hex));
    hist.SetFillStyle(fill_style);
    hist.SetLineColor(TColor::GetColor(line_hex));
    hist.SetLineWidth(line_width);
}

struct CategoryStyle {
    int code;
    const char* name;
    const char* label;
    const char* fill_hex;
    const char* line_hex;
    int fill_style;
};

const std::vector<CategoryStyle>& category_styles()
{
    static const std::vector<CategoryStyle> styles = {
        {10, "numu_cc_np0pi", "#nu_{#mu}CC Np0#pi", "#1f5fff", "#123bba", 1001},
        {11, "numu_cc_0pnpi", "#nu_{#mu}CC 0p1#pi^{#pm}", "#00a6d6", "#006f91", 1001},
        {12, "numu_cc_pi0gg", "#nu_{#mu}CC #pi^{0}/#gamma#gamma", "#ff6d00", "#a64200", 1001},
        {13, "numu_cc_npnpi", "#nu_{#mu}CC multi-#pi^{#pm}", "#8b5cf6", "#5b21b6", 1001},
        {20, "numu_cc_other", "#nu_{#mu}CC Other", "#6b7280", "#374151", 1001},
        {14, "nc", "#nu_{x}NC", "#d6c900", "#8d8300", 1001},
        {19, "nue_cc", "#nu_{e}CC", "#ff5f7d", "#be123c", 1001},
        {2,  "out_fv", "Out FV", "#9ca3af", "#4b5563", 1001},
        {15, "strange_signal", "Strange / #Lambda^{0}", "#00a65a", "#006f3c", 1001},
    };
    return styles;
}

int classify_event(
    bool in_fv,
    int nu_pdg,
    int int_ccnc,
    bool truth_has_strange_fs,
    const std::vector<int>* prim_pdg)
{
    if (!in_fv) {
        return 2;
    }
    if (int_ccnc == 1) {
        return 14;
    }
    if (truth_has_strange_fs) {
        return 15;
    }
    if (std::abs(nu_pdg) == 12 && int_ccnc == 0) {
        return 19;
    }
    if (std::abs(nu_pdg) == 14 && int_ccnc == 0) {
        int n_p = 0;
        int n_pi = 0;
        int n_pi0 = 0;
        int n_gamma = 0;
        if (prim_pdg) {
            for (int pdg : *prim_pdg) {
                const int ap = std::abs(pdg);
                if (ap == 2212) ++n_p;
                else if (ap == 211) ++n_pi;
                else if (ap == 111) ++n_pi0;
                else if (ap == 22) ++n_gamma;
            }
        }
        if (n_pi == 0 && n_p > 0) return 10;
        if (n_pi == 1 && n_pi0 == 0) return 11;
        if (n_pi0 > 0 || n_gamma >= 2) return 12;
        if (n_pi > 1) return 13;
        return 20;
    }
    return 2;
}

struct FixtureData {
    struct Event {
        int selection_pass = 0;
        int software_trigger = 0;
        int num_slices = 0;
        float topological_score = 0.f;
        float reco_x = 0.f;
        float reco_y = 0.f;
        float reco_z = 0.f;
        float nu_vtx_x = 0.f;
        float nu_vtx_y = 0.f;
        float nu_vtx_z = 0.f;
        float nu_E = 0.f;
        float mu_p = 0.f;
        float mu_theta = 0.f;
        float Q2 = 0.f;
        float kin_W = 0.f;
        float pe_beam = 0.f;
        float pe_veto = 0.f;
        float slice_cluster_fraction = 0.f;
        int int_mode = -1;
        int int_ccnc = -1;
        bool is_numu_cc = false;
        int num_pfps = 0;
        int num_tracks = 0;
        int num_showers = 0;
        int active_u = 0;
        int active_v = 0;
        int active_w = 0;
        int full_active_u = 0;
        int full_active_v = 0;
        int full_active_w = 0;
        bool vtx_in_img_u = false;
        bool vtx_in_full_u = false;
        double cv_weight = 1.0;
        int category = 2;
        std::vector<int> sem_slice_u;
        std::vector<int> sem_full_u;
        std::vector<float> track_shower_scores;
        std::vector<unsigned short> w_genie;
        std::vector<unsigned short> w_ppfx;
        std::vector<unsigned short> w_reint;
    };

    std::vector<Event> events;
    std::vector<double> subrun_pots;
    std::vector<std::string> semantic_labels;
};

FixtureData load_fixture(const std::string& input_path)
{
    TFile file(input_path.c_str(), "READ");
    if (file.IsZombie()) {
        throw std::runtime_error("Failed to open input ROOT file: " + input_path);
    }

    auto* tree = dynamic_cast<TTree*>(file.Get("nuselection/EventSelectionFilter"));
    if (!tree) {
        tree = dynamic_cast<TTree*>(file.Get("EventSelectionFilter"));
    }
    if (!tree) {
        throw std::runtime_error("Missing EventSelectionFilter tree in: " + input_path);
    }

    Int_t selection_pass = 0;
    Int_t software_trigger = 0;
    Int_t num_slices = 0;
    Float_t topological_score = 0.f;
    Float_t reco_x = 0.f, reco_y = 0.f, reco_z = 0.f;
    Float_t nu_vtx_x = 0.f, nu_vtx_y = 0.f, nu_vtx_z = 0.f;
    Float_t nu_vtx_raw_x = 0.f, nu_vtx_raw_y = 0.f, nu_vtx_raw_z = 0.f;
    Float_t nu_E = 0.f, mu_p = 0.f, mu_theta = 0.f;
    Float_t Q2 = 0.f, kin_W = 0.f;
    Float_t pe_beam = 0.f, pe_veto = 0.f, slice_cluster_fraction = 0.f;
    Int_t nu_pdg = 0, int_ccnc = 0, int_mode = -1;
    Bool_t is_numu_cc = kFALSE, truth_has_strange_fs = kFALSE;
    Int_t num_pfps = 0, num_tracks = 0, num_showers = 0;
    Int_t active_u = 0, active_v = 0, active_w = 0;
    Int_t full_active_u = 0, full_active_v = 0, full_active_w = 0;
    Bool_t vtx_in_img_u = kFALSE, vtx_in_full_u = kFALSE;
    Float_t weight_st = 1.f, ppfx_cv = 1.f;

    std::vector<int>* prim_pdg = nullptr;
    std::vector<int>* sem_slice_u = nullptr;
    std::vector<int>* sem_full_u = nullptr;
    std::vector<std::string>* sem_names = nullptr;
    std::vector<float>* ts_scores = nullptr;
    std::vector<unsigned short>* w_genie = nullptr;
    std::vector<unsigned short>* w_ppfx = nullptr;
    std::vector<unsigned short>* w_reint = nullptr;

    tree->SetBranchAddress("selection_pass", &selection_pass);
    tree->SetBranchAddress("software_trigger", &software_trigger);
    tree->SetBranchAddress("num_slices", &num_slices);
    tree->SetBranchAddress("topological_score", &topological_score);
    tree->SetBranchAddress("reco_neutrino_vertex_sce_x", &reco_x);
    tree->SetBranchAddress("reco_neutrino_vertex_sce_y", &reco_y);
    tree->SetBranchAddress("reco_neutrino_vertex_sce_z", &reco_z);
    tree->SetBranchAddress("nu_vtx_sce_x", &nu_vtx_x);
    tree->SetBranchAddress("nu_vtx_sce_y", &nu_vtx_y);
    tree->SetBranchAddress("nu_vtx_sce_z", &nu_vtx_z);
    tree->SetBranchAddress("nu_vtx_x", &nu_vtx_raw_x);
    tree->SetBranchAddress("nu_vtx_y", &nu_vtx_raw_y);
    tree->SetBranchAddress("nu_vtx_z", &nu_vtx_raw_z);
    tree->SetBranchAddress("nu_E", &nu_E);
    tree->SetBranchAddress("mu_p", &mu_p);
    tree->SetBranchAddress("mu_theta", &mu_theta);
    tree->SetBranchAddress("Q2", &Q2);
    tree->SetBranchAddress("kin_W", &kin_W);
    tree->SetBranchAddress("optical_filter_pe_beam", &pe_beam);
    tree->SetBranchAddress("optical_filter_pe_veto", &pe_veto);
    tree->SetBranchAddress("slice_cluster_fraction", &slice_cluster_fraction);
    tree->SetBranchAddress("nu_pdg", &nu_pdg);
    tree->SetBranchAddress("int_ccnc", &int_ccnc);
    tree->SetBranchAddress("int_mode", &int_mode);
    tree->SetBranchAddress("is_nu_mu_cc", &is_numu_cc);
    tree->SetBranchAddress("truth_has_strange_fs", &truth_has_strange_fs);
    tree->SetBranchAddress("num_pfps", &num_pfps);
    tree->SetBranchAddress("num_tracks", &num_tracks);
    tree->SetBranchAddress("num_showers", &num_showers);
    tree->SetBranchAddress("active_pixels_u", &active_u);
    tree->SetBranchAddress("active_pixels_v", &active_v);
    tree->SetBranchAddress("active_pixels_w", &active_w);
    tree->SetBranchAddress("full_active_pixels_u", &full_active_u);
    tree->SetBranchAddress("full_active_pixels_v", &full_active_v);
    tree->SetBranchAddress("full_active_pixels_w", &full_active_w);
    tree->SetBranchAddress("is_vtx_in_image_u", &vtx_in_img_u);
    tree->SetBranchAddress("is_vtx_in_full_image_u", &vtx_in_full_u);
    tree->SetBranchAddress("weightSplineTimesTune", &weight_st);
    tree->SetBranchAddress("ppfx_cv", &ppfx_cv);
    tree->SetBranchAddress("prim_pdg", &prim_pdg);
    tree->SetBranchAddress("slice_semantic_active_pixels_u", &sem_slice_u);
    tree->SetBranchAddress("full_semantic_active_pixels_u", &sem_full_u);
    tree->SetBranchAddress("semantic_label_names", &sem_names);
    tree->SetBranchAddress("track_shower_scores", &ts_scores);
    tree->SetBranchAddress("weightsGenie", &w_genie);
    tree->SetBranchAddress("weightsPPFX", &w_ppfx);
    tree->SetBranchAddress("weightsReint", &w_reint);

    FixtureData out;
    const Long64_t n = tree->GetEntries();
    out.events.reserve(static_cast<std::size_t>(n));

    for (Long64_t i = 0; i < n; ++i) {
        tree->GetEntry(i);
        if (out.semantic_labels.empty() && sem_names && !sem_names->empty()) {
            out.semantic_labels = *sem_names;
        }

        FixtureData::Event ev;
        ev.selection_pass = selection_pass;
        ev.software_trigger = software_trigger;
        ev.num_slices = num_slices;
        ev.topological_score = topological_score;
        ev.reco_x = reco_x;
        ev.reco_y = reco_y;
        ev.reco_z = reco_z;
        ev.nu_vtx_x = nu_vtx_x;
        ev.nu_vtx_y = nu_vtx_y;
        ev.nu_vtx_z = nu_vtx_z;
        ev.nu_E = nu_E;
        ev.mu_p = mu_p;
        ev.mu_theta = mu_theta;
        ev.Q2 = Q2;
        ev.kin_W = kin_W;
        ev.pe_beam = pe_beam;
        ev.pe_veto = pe_veto;
        ev.slice_cluster_fraction = slice_cluster_fraction;
        ev.int_mode = int_mode;
        ev.int_ccnc = int_ccnc;
        ev.is_numu_cc = is_numu_cc != kFALSE;
        ev.num_pfps = num_pfps;
        ev.num_tracks = num_tracks;
        ev.num_showers = num_showers;
        ev.active_u = active_u;
        ev.active_v = active_v;
        ev.active_w = active_w;
        ev.full_active_u = full_active_u;
        ev.full_active_v = full_active_v;
        ev.full_active_w = full_active_w;
        ev.vtx_in_img_u = vtx_in_img_u != kFALSE;
        ev.vtx_in_full_u = vtx_in_full_u != kFALSE;
        ev.cv_weight = sanitise_cv_weight(weight_st) * sanitise_cv_weight(ppfx_cv);
        ev.category = classify_event(
            in_canonical_fv(nu_vtx_raw_x, nu_vtx_raw_y, nu_vtx_raw_z),
            nu_pdg,
            int_ccnc,
            truth_has_strange_fs != kFALSE,
            prim_pdg);
        if (sem_slice_u) ev.sem_slice_u = *sem_slice_u;
        if (sem_full_u) ev.sem_full_u = *sem_full_u;
        if (ts_scores) ev.track_shower_scores = *ts_scores;
        if (w_genie) ev.w_genie = *w_genie;
        if (w_ppfx) ev.w_ppfx = *w_ppfx;
        if (w_reint) ev.w_reint = *w_reint;
        out.events.push_back(std::move(ev));
    }

    auto* sr = dynamic_cast<TTree*>(file.Get("nuselection/SubRun"));
    if (!sr) sr = dynamic_cast<TTree*>(file.Get("SubRun"));
    if (sr && sr->GetBranch("pot")) {
        Double_t pot = 0.0;
        sr->SetBranchAddress("pot", &pot);
        for (Long64_t i = 0; i < sr->GetEntries(); ++i) {
            sr->GetEntry(i);
            if (std::isfinite(pot) && pot > 0.0) {
                out.subrun_pots.push_back(pot);
            }
        }
    }

    return out;
}

template <typename ValueFn, typename FilterFn>
void plot_stacked_fixture_variable(
    const FixtureData& data,
    const std::string& out_stem,
    const std::string& htag,
    const std::string& x_title,
    const std::string& y_title,
    int nbins,
    double xmin,
    double xmax,
    ValueFn value_fn,
    FilterFn filter_fn)
{
    std::map<int, std::unique_ptr<TH1D>> hists;
    for (const auto& st : category_styles()) {
        const std::string hname = "h_" + std::string(st.name) + "_" + htag;
        auto h = std::make_unique<TH1D>(hname.c_str(), "", nbins, xmin, xmax);
        h->SetDirectory(nullptr);
        style_category_hist(*h, st.fill_hex, st.line_hex, st.fill_style, 1);
        hists.emplace(st.code, std::move(h));
    }

    auto h_total = std::make_unique<TH1D>(("h_total_" + htag).c_str(), "", nbins, xmin, xmax);
    h_total->SetDirectory(nullptr);
    h_total->Sumw2();

    for (const auto& ev : data.events) {
        if (!filter_fn(ev)) continue;
        const double val = value_fn(ev);
        if (!std::isfinite(val) || val < xmin || val >= xmax) continue;
        auto it = hists.find(ev.category);
        if (it != hists.end()) {
            it->second->Fill(val, ev.cv_weight);
        }
        h_total->Fill(val, ev.cv_weight);
    }

    std::vector<std::pair<int, double>> active;
    for (const auto& st : category_styles()) {
        const double integral = hists[st.code]->Integral();
        if (integral > 0.0) {
            active.emplace_back(st.code, integral);
        }
    }
    std::sort(active.begin(), active.end(), [](const auto& a, const auto& b) {
        return a.second < b.second;
    });

    THStack stack(("stack_" + htag).c_str(), "");
    for (const auto& [code, _] : active) {
        stack.Add(hists[code].get(), "HIST");
    }

    double max_y = 0.0;
    for (int b = 1; b <= h_total->GetNbinsX(); ++b) {
        max_y = std::max(max_y, h_total->GetBinContent(b) + h_total->GetBinError(b));
    }
    max_y = (max_y > 0.0) ? max_y * 1.14 : 10.0;

    TCanvas canvas(("c_" + htag).c_str(), "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.175);

    TH2D frame(("frame_" + htag).c_str(), "", 1, xmin, xmax, 1, 0.0, max_y);
    style_frame(frame, x_title.c_str(), y_title.c_str());

    stack.Draw("HIST SAME");

    auto h_unc = std::unique_ptr<TH1D>(static_cast<TH1D*>(h_total->Clone(("h_unc_" + htag).c_str())));
    h_unc->SetDirectory(nullptr);
    h_unc->SetFillColor(TColor::GetColor("#374151"));
    h_unc->SetFillStyle(3345);
    h_unc->SetLineColor(TColor::GetColor("#374151"));
    h_unc->SetMarkerSize(0);
    h_unc->Draw("E2 SAME");

    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.892, 0.905, 0.982);
    ThesisStyle::style_legend(legend, 0.0215);
    legend.SetNColumns(5);
    legend.SetMargin(0.18);
    legend.SetEntrySeparation(0.06);
    for (int idx = static_cast<int>(active.size()) - 1; idx >= 0; --idx) {
        const int code = active[static_cast<std::size_t>(idx)].first;
        for (const auto& st : category_styles()) {
            if (st.code == code) {
                legend.AddEntry(hists[code].get(), st.label, "f");
                break;
            }
        }
    }
    legend.AddEntry(h_unc.get(), "MC stat. unc.", "f");
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, CV-weighted)", 0.095, 0.858);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_cutflow_stages(const FixtureData& data, const std::string& out_stem)
{
    constexpr int nstages = 5;
    const std::array<const char*, nstages> stage_names = {
        "All fixture", "Trigger", "Slice", "Fiducial", "Selected"
    };

    std::map<int, std::unique_ptr<TH1D>> hists;
    for (const auto& st : category_styles()) {
        auto h = std::make_unique<TH1D>(
            ("h_cf_" + std::string(st.name)).c_str(), "", nstages, 0.0, static_cast<double>(nstages));
        h->SetDirectory(nullptr);
        style_category_hist(*h, st.fill_hex, st.line_hex, st.fill_style, 1);
        for (int s = 0; s < nstages; ++s) {
            h->GetXaxis()->SetBinLabel(s + 1, stage_names[static_cast<std::size_t>(s)]);
        }
        hists.emplace(st.code, std::move(h));
    }

    std::array<double, nstages> totals{};
    for (const auto& ev : data.events) {
        const bool pass_trig = ev.software_trigger > 0;
        const bool pass_slice = pass_trig && ev.num_slices == 1 && ev.topological_score > 0.06f;
        const bool pass_fv = pass_slice && in_canonical_fv(ev.reco_x, ev.reco_y, ev.reco_z);
        const bool pass_sel = pass_fv && ev.selection_pass != 0;
        const std::array<bool, nstages> flags = {true, pass_trig, pass_slice, pass_fv, pass_sel};
        for (int s = 0; s < nstages; ++s) {
            if (!flags[static_cast<std::size_t>(s)]) continue;
            auto it = hists.find(ev.category);
            if (it != hists.end()) {
                it->second->Fill(static_cast<double>(s) + 0.5, ev.cv_weight);
            }
            totals[static_cast<std::size_t>(s)] += ev.cv_weight;
        }
    }

    std::vector<std::pair<int, double>> active;
    for (const auto& st : category_styles()) {
        if (hists[st.code]->Integral() > 0.0) {
            active.emplace_back(st.code, hists[st.code]->Integral());
        }
    }
    std::sort(active.begin(), active.end(), [](const auto& a, const auto& b) {
        return a.second < b.second;
    });

    THStack stack("stack_cutflow", "");
    for (const auto& [code, _] : active) {
        stack.Add(hists[code].get(), "HIST");
    }

    const double max_y = std::max(10.0, *std::max_element(totals.begin(), totals.end()) * 1.14);

    TCanvas canvas("c_cutflow", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kLabelHeavy1D, 0.175);

    TH2D frame("frame_cutflow", "", nstages, 0.0, static_cast<double>(nstages), 1, 0.0, max_y);
    for (int s = 0; s < nstages; ++s) {
        frame.GetXaxis()->SetBinLabel(s + 1, stage_names[static_cast<std::size_t>(s)]);
    }
    style_frame(frame, "Selection stage", "Events (CV weight)");
    frame.GetXaxis()->SetLabelSize(0.036);

    stack.Draw("HIST SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.115, 0.892, 0.905, 0.982);
    ThesisStyle::style_legend(legend, 0.0215);
    legend.SetNColumns(5);
    legend.SetMargin(0.18);
    legend.SetEntrySeparation(0.06);
    for (int idx = static_cast<int>(active.size()) - 1; idx >= 0; --idx) {
        const int code = active[static_cast<std::size_t>(idx)].first;
        for (const auto& st : category_styles()) {
            if (st.code == code) {
                legend.AddEntry(hists[code].get(), st.label, "f");
                break;
            }
        }
    }
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, CV-weighted)", 0.115, 0.858);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_reco_vertex_maps(
    const FixtureData& data,
    const std::string& xy_stem,
    const std::string& xz_stem)
{
    const auto colors = ThesisStyle::palette();
    gStyle->SetPalette(kBird);
    gStyle->SetNumberContours(255);

    // XY map
    {
        TH2D h_xy("h_vtx_xy", "", 26, -10.0, 266.0, 26, -130.0, 130.0);
        h_xy.SetDirectory(nullptr);
        for (const auto& ev : data.events) {
            if (ev.selection_pass == 0) continue;
            if (!std::isfinite(ev.reco_x) || !std::isfinite(ev.reco_y)) continue;
            h_xy.Fill(ev.reco_x, ev.reco_y);
        }

        TCanvas canvas("c_vtx_xy", "", 2800, 1575);
        setup_heatmap_canvas(canvas);
        ThesisStyle::style_heatmap_axes(
            h_xy, "Reconstructed SCE vertex x [cm]", "Reconstructed SCE vertex y [cm]", "Selected events", 1.25);
        h_xy.Draw("COLZ");

        TBox fv_box(kActiveMinX + kFvMargin, kActiveMinY + kFvMargin,
                    kActiveMaxX - kFvMargin, kActiveMaxY - kFvMargin);
        fv_box.SetFillStyle(0);
        fv_box.SetLineColor(colors.flux_axis);
        fv_box.SetLineStyle(11);
        fv_box.SetLineWidth(2);
        fv_box.Draw("L SAME");
        gPad->RedrawAxis();

        draw_header_note("Placeholder (test.root fixture, dashed box = canonical FV)", 0.135);
        ThesisStyle::save_canvas(canvas, xy_stem);
    }

    // XZ map
    {
        TH2D h_xz("h_vtx_xz", "", 40, -20.0, 1056.0, 26, -10.0, 266.0);
        h_xz.SetDirectory(nullptr);
        for (const auto& ev : data.events) {
            if (ev.selection_pass == 0) continue;
            if (!std::isfinite(ev.reco_z) || !std::isfinite(ev.reco_x)) continue;
            h_xz.Fill(ev.reco_z, ev.reco_x);
        }

        TCanvas canvas("c_vtx_xz", "", 2800, 1575);
        setup_heatmap_canvas(canvas);
        ThesisStyle::style_heatmap_axes(
            h_xz, "Reconstructed SCE vertex z [cm]", "Reconstructed SCE vertex x [cm]", "Selected events", 1.25);
        h_xz.Draw("COLZ");

        TBox fv_up(kActiveMinZ + kFvMargin, kActiveMinX + kFvMargin,
                   kExcludedZMin, kActiveMaxX - kFvMargin);
        TBox fv_dn(kExcludedZMax, kActiveMinX + kFvMargin,
                   kActiveMaxZ - kFvMargin, kActiveMaxX - kFvMargin);
        for (auto* b : {&fv_up, &fv_dn}) {
            b->SetFillStyle(0);
            b->SetLineColor(colors.flux_axis);
            b->SetLineStyle(11);
            b->SetLineWidth(2);
            b->Draw("L SAME");
        }
        gPad->RedrawAxis();

        draw_header_note("Placeholder (test.root fixture, dead region z in [675, 775] cm excluded)", 0.135);
        ThesisStyle::save_canvas(canvas, xz_stem);
    }
    (void)colors;
}

void plot_vertex_resolution_xyz(const FixtureData& data, const std::string& out_stem)
{
    const auto colors = ThesisStyle::palette();
    TH1D hdx("h_res_x", "", 40, -10.0, 10.0);
    TH1D hdy("h_res_y", "", 40, -10.0, 10.0);
    TH1D hdz("h_res_z", "", 40, -10.0, 10.0);
    for (auto* h : {&hdx, &hdy, &hdz}) h->SetDirectory(nullptr);

    ThesisStyle::style_line(hdx, colors.particle_electron, 1, 2);
    ThesisStyle::style_line(hdy, colors.particle_muon, 11, 2);
    ThesisStyle::style_line(hdz, colors.particle_pion, 1, 2);

    for (const auto& ev : data.events) {
        if (ev.selection_pass == 0) continue;
        if (!in_canonical_fv(ev.reco_x, ev.reco_y, ev.reco_z)) continue;
        if (std::isfinite(ev.reco_x) && std::isfinite(ev.nu_vtx_x)) hdx.Fill(ev.reco_x - ev.nu_vtx_x);
        if (std::isfinite(ev.reco_y) && std::isfinite(ev.nu_vtx_y)) hdy.Fill(ev.reco_y - ev.nu_vtx_y);
        if (std::isfinite(ev.reco_z) && std::isfinite(ev.nu_vtx_z)) hdz.Fill(ev.reco_z - ev.nu_vtx_z);
    }

    const double max_y = std::max({hdx.GetMaximum(), hdy.GetMaximum(), hdz.GetMaximum(), 5.0}) * 1.15;

    TCanvas canvas("c_vtx_res", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155);
    TH2D frame("frame_vtx_res", "", 1, -10.0, 10.0, 1, 0.0, max_y);
    style_frame(frame, "Reco - true SCE vertex coordinate [cm]", "Selected fiducial events");

    hdx.Draw("HIST ][ SAME");
    hdy.Draw("HIST ][ SAME");
    hdz.Draw("HIST ][ SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.0225);
    legend.SetNColumns(3);
    legend.SetMargin(0.18);
    legend.AddEntry(&hdx, "#Delta x (drift)", "l");
    legend.AddEntry(&hdy, "#Delta y (vertical)", "l");
    legend.AddEntry(&hdz, "#Delta z (beam)", "l");
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, core within [-10, 10] cm)", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_track_shower_scores(const FixtureData& data, const std::string& out_stem)
{
    const auto colors = ThesisStyle::palette();
    TH1D h_cc("h_ts_cc", "", 25, 0.0, 1.0);
    TH1D h_nc("h_ts_nc", "", 25, 0.0, 1.0);
    h_cc.SetDirectory(nullptr);
    h_nc.SetDirectory(nullptr);
    ThesisStyle::style_line(h_cc, colors.antineutrino, 1, 2);
    ThesisStyle::style_line(h_nc, colors.flux_axis, 11, 2);

    for (const auto& ev : data.events) {
        if (ev.selection_pass == 0) continue;
        TH1D* target = nullptr;
        if (ev.int_ccnc == 0 && ev.is_numu_cc) target = &h_cc;
        else if (ev.int_ccnc == 1) target = &h_nc;
        if (!target) continue;
        for (float s : ev.track_shower_scores) {
            if (std::isfinite(s) && s >= 0.f && s <= 1.f) {
                target->Fill(s);
            }
        }
    }

    if (h_cc.Integral() > 0.0) h_cc.Scale(1.0 / (h_cc.Integral() * h_cc.GetBinWidth(1)));
    if (h_nc.Integral() > 0.0) h_nc.Scale(1.0 / (h_nc.Integral() * h_nc.GetBinWidth(1)));

    const double max_y = std::max({h_cc.GetMaximum(), h_nc.GetMaximum(), 1.0}) * 1.15;

    TCanvas canvas("c_ts_scores", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155);
    TH2D frame("frame_ts_scores", "", 1, 0.0, 1.0, 1, 0.0, max_y);
    style_frame(frame, "Pandora PFP track/shower score (0 = shower, 1 = track)", "Unit-normalised PFP density");

    h_cc.Draw("HIST ][ SAME");
    h_nc.Draw("HIST ][ SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.0225);
    legend.SetNColumns(2);
    legend.SetMargin(0.18);
    legend.AddEntry(&h_cc, "#nu_{#mu}CC selected PFPs", "l");
    legend.AddEntry(&h_nc, "#nu_{x}NC selected PFPs", "l");
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, track_shower_scores)", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_optical_pe_trigger(const FixtureData& data, const std::string& out_stem)
{
    constexpr int nbins = 25;
    constexpr double xmin = 0.0;
    constexpr double xmax = 2500.0;

    TH1D h_all("h_pe_all", "", nbins, xmin, xmax);
    TH1D h_trig("h_pe_trig", "", nbins, xmin, xmax);
    h_all.SetDirectory(nullptr);
    h_trig.SetDirectory(nullptr);

    for (const auto& ev : data.events) {
        if (!std::isfinite(ev.pe_beam) || ev.pe_beam <= 0.f || ev.pe_beam >= xmax) continue;
        h_all.Fill(ev.pe_beam);
        if (ev.selection_pass != 0) {
            h_trig.Fill(ev.pe_beam);
        }
    }

    TEfficiency eff(h_trig, h_all);
    eff.SetStatisticOption(TEfficiency::kFCP);
    eff.SetConfidenceLevel(0.68);
    std::unique_ptr<TGraphAsymmErrors> g_eff(eff.CreateGraph());

    const auto colors = ThesisStyle::palette();
    ThesisStyle::style_filled_histogram(
        h_all, colors.detector_scale, 1, 1, TColor::GetColor("#e5e7eb"), 1001);
    ThesisStyle::style_filled_histogram(
        h_trig, colors.antineutrino, 1, 1, TColor::GetColor("#bfdbfe"), 1001);

    const double max_counts = std::max(10.0, h_all.GetMaximum() * 1.15);
    constexpr double eff_ymax = 1.15;
    const double scale = max_counts / eff_ymax;

    std::unique_ptr<TGraphAsymmErrors> g_scaled(static_cast<TGraphAsymmErrors*>(g_eff->Clone("g_pe_eff_scaled")));
    for (int i = 0; i < g_scaled->GetN(); ++i) {
        double x = 0.0, y = 0.0;
        g_scaled->GetPoint(i, x, y);
        g_scaled->SetPoint(i, x, y * scale);
        g_scaled->SetPointEYlow(i, g_eff->GetErrorYlow(i) * scale);
        g_scaled->SetPointEYhigh(i, g_eff->GetErrorYhigh(i) * scale);
    }
    g_scaled->SetLineColor(colors.flux_axis);
    g_scaled->SetMarkerColor(colors.flux_axis);
    g_scaled->SetMarkerStyle(kFullCircle);
    g_scaled->SetMarkerSize(1.05);
    g_scaled->SetLineWidth(2);

    TCanvas canvas("c_pe_trig", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kSecondaryAxis, 0.155);
    TH2D frame("frame_pe_trig", "", 1, xmin, xmax, 1, 0.0, max_counts);
    style_frame(frame, "Beam-gate optical PE (optical_filter_pe_beam)", "Events");

    h_all.Draw("HIST SAME");
    h_trig.Draw("HIST SAME");
    g_scaled->Draw("PZ SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TGaxis right_axis(xmax, 0.0, xmax, max_counts, 0.0, eff_ymax, 506, "+L");
    ThesisStyle::style_secondary_axis(right_axis, colors.flux_axis, "Selection efficiency");
    right_axis.Draw();

    TLegend legend(0.095, 0.916, 0.865, 0.980);
    ThesisStyle::style_legend(legend, 0.0215);
    legend.SetNColumns(3);
    legend.SetMargin(0.18);
    legend.AddEntry(&h_all, "All events (PE > 0)", "f");
    legend.AddEntry(&h_trig, "Selected (selection_pass != 0)", "f");
    legend.AddEntry(g_scaled.get(), "Efficiency (68% CP)", "lep");
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, unweighted)", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_efficiency_2d(const FixtureData& data, const std::string& out_stem)
{
    constexpr int nx = 16;
    constexpr int ny = 12;
    TH2D h_tot("h_eff2d_tot", "", nx, 0.0, 4.0, ny, 0.0, 2.4);
    TH2D h_pass("h_eff2d_pass", "", nx, 0.0, 4.0, ny, 0.0, 2.4);
    TH2D h_eff("h_eff2d", "", nx, 0.0, 4.0, ny, 0.0, 2.4);
    for (auto* h : {&h_tot, &h_pass, &h_eff}) h->SetDirectory(nullptr);

    for (const auto& ev : data.events) {
        if (!std::isfinite(ev.nu_E) || !std::isfinite(ev.mu_p) || ev.mu_p <= 0.f) continue;
        h_tot.Fill(ev.nu_E, ev.mu_p);
        if (ev.selection_pass != 0) {
            h_pass.Fill(ev.nu_E, ev.mu_p);
        }
    }

    for (int ix = 1; ix <= nx; ++ix) {
        for (int iy = 1; iy <= ny; ++iy) {
            const double den = h_tot.GetBinContent(ix, iy);
            const double num = h_pass.GetBinContent(ix, iy);
            h_eff.SetBinContent(ix, iy, den > 0.0 ? num / den : 0.0);
        }
    }

    gStyle->SetPalette(kBird);
    gStyle->SetNumberContours(255);
    TCanvas canvas("c_eff2d", "", 2800, 1575);
    setup_heatmap_canvas(canvas);
    ThesisStyle::style_heatmap_axes(
        h_eff, "True neutrino energy E_{#nu} [GeV]", "True muon momentum p_{#mu} [GeV/c]", "Selection efficiency", 1.25);
    h_eff.SetMinimum(0.0);
    h_eff.SetMaximum(1.0);
    h_eff.Draw("COLZ");
    gPad->RedrawAxis();
    draw_header_note("Placeholder (test.root fixture, selection_pass != 0 / mu_p > 0)", 0.135);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_kinematics_q2_w_map(const FixtureData& data, const std::string& out_stem)
{
    TH2D h_qw("h_q2_w", "", 30, 0.5, 3.0, 24, 0.0, 2.0);
    h_qw.SetDirectory(nullptr);
    for (const auto& ev : data.events) {
        if (!std::isfinite(ev.kin_W) || !std::isfinite(ev.Q2) || ev.kin_W <= 0.f || ev.Q2 <= 0.f) continue;
        h_qw.Fill(ev.kin_W, ev.Q2, ev.cv_weight);
    }

    gStyle->SetPalette(kBird);
    gStyle->SetNumberContours(255);
    TCanvas canvas("c_q2_w", "", 2800, 1575);
    setup_heatmap_canvas(canvas);
    ThesisStyle::style_heatmap_axes(
        h_qw, "Hadronic invariant mass W [GeV/c^{2}]", "Four-momentum transfer Q^{2} [GeV^{2}/c^{2}]", "Events (CV weight)", 1.25);
    h_qw.Draw("COLZ");
    gPad->RedrawAxis();
    draw_header_note("Placeholder (test.root fixture, all 1,339 events)", 0.135);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_interaction_modes(const FixtureData& data, const std::string& out_stem)
{
    struct ModeSpec {
        int mode;
        const char* label;
        const char* fill_hex;
        const char* line_hex;
    };
    const std::array<ModeSpec, 5> modes = {{
        {0,  "QE",  "#1f5fff", "#123bba"},
        {10, "MEC", "#00a6d6", "#006f91"},
        {1,  "RES", "#d6c900", "#8d8300"},
        {2,  "DIS", "#ff5f7d", "#be123c"},
        {3,  "COH", "#00a65a", "#006f3c"},
    }};

    std::map<int, std::unique_ptr<TH1D>> hists;
    for (const auto& m : modes) {
        auto h = std::make_unique<TH1D>(("h_mode_" + std::to_string(m.mode)).c_str(), "", 25, 0.0, 5.0);
        h->SetDirectory(nullptr);
        style_category_hist(*h, m.fill_hex, m.line_hex, 1001, 1);
        hists.emplace(m.mode, std::move(h));
    }

    TH1D h_tot("h_mode_tot", "", 25, 0.0, 5.0);
    h_tot.SetDirectory(nullptr);

    for (const auto& ev : data.events) {
        if (ev.selection_pass == 0) continue;
        if (!std::isfinite(ev.nu_E) || ev.nu_E < 0.0 || ev.nu_E >= 5.0) continue;
        auto it = hists.find(ev.int_mode);
        if (it != hists.end()) {
            it->second->Fill(ev.nu_E, ev.cv_weight);
        }
        h_tot.Fill(ev.nu_E, ev.cv_weight);
    }

    THStack stack("stack_modes", "");
    for (int idx = static_cast<int>(modes.size()) - 1; idx >= 0; --idx) {
        if (hists[modes[static_cast<std::size_t>(idx)].mode]->Integral() > 0.0) {
            stack.Add(hists[modes[static_cast<std::size_t>(idx)].mode].get(), "HIST");
        }
    }

    const double max_y = std::max(10.0, h_tot.GetMaximum() * 1.15);
    TCanvas canvas("c_int_modes", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155);
    TH2D frame("frame_int_modes", "", 1, 0.0, 5.0, 1, 0.0, max_y);
    style_frame(frame, "True neutrino energy E_{#nu} [GeV]", "Selected events (CV weight)");

    stack.Draw("HIST SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.0225);
    legend.SetNColumns(5);
    legend.SetMargin(0.20);
    for (const auto& m : modes) {
        if (hists[m.mode]->Integral() > 0.0) {
            legend.AddEntry(hists[m.mode].get(), m.label, "f");
        }
    }
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, selection_pass != 0)", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_subrun_pot_distribution(const FixtureData& data, const std::string& out_stem)
{
    const auto colors = ThesisStyle::palette();
    TH1D h_pot("h_subrun_pot", "", 22, 0.0, 2.2);
    h_pot.SetDirectory(nullptr);
    ThesisStyle::style_filled_histogram(
        h_pot, colors.antineutrino, 1, 1, TColor::GetColor("#dbeafe"), 1001);

    for (double pot : data.subrun_pots) {
        h_pot.Fill(pot / 1.0e17);
    }

    const double max_y = std::max(4.0, h_pot.GetMaximum() * 1.15);
    TCanvas canvas("c_subrun_pot", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D);
    TH2D frame("frame_subrun_pot", "", 1, 0.0, 2.2, 1, 0.0, max_y);
    style_frame(frame, "SubRun generated exposure [10^{17} POT]", "SubRuns");
    h_pot.Draw("HIST SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    draw_header_note("Placeholder (test.root fixture, 46 SubRun entries)", 0.095);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_cropped_vs_full_pixels(const FixtureData& data, const std::string& out_stem)
{
    TH2D h_crop("h_crop_full", "", 24, 0.0, 60000.0, 24, 0.0, 24000.0);
    h_crop.SetDirectory(nullptr);
    for (const auto& ev : data.events) {
        if (ev.selection_pass == 0) continue;
        if (ev.full_active_u <= 0 || ev.active_u <= 0) continue;
        h_crop.Fill(ev.full_active_u, ev.active_u);
    }

    gStyle->SetPalette(kBird);
    gStyle->SetNumberContours(255);
    TCanvas canvas("c_crop_full", "", 2800, 1575);
    setup_heatmap_canvas(canvas);
    ThesisStyle::style_heatmap_axes(
        h_crop, "Full-window active pixels (Plane U)", "Cropped-window active pixels (Plane U)", "Selected slices", 1.25);
    h_crop.Draw("COLZ");

    TLine diag(0.0, 0.0, 24000.0, 24000.0);
    diag.SetLineColor(ThesisStyle::palette().flux_axis);
    diag.SetLineStyle(11);
    diag.SetLineWidth(2);
    diag.Draw("SAME");
    gPad->RedrawAxis();

    draw_header_note("Placeholder (test.root fixture, dashed line = y = x)", 0.135);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_semantic_cropped_vs_full(const FixtureData& data, const std::string& out_stem)
{
    constexpr std::size_t n_classes = 16;
    std::array<double, n_classes> slice_sums{};
    std::array<double, n_classes> full_sums{};
    int n_slice = 0, n_full = 0;

    for (const auto& ev : data.events) {
        if (ev.selection_pass == 0) continue;
        if (ev.sem_slice_u.size() == n_classes) {
            for (std::size_t k = 0; k < n_classes; ++k) slice_sums[k] += ev.sem_slice_u[k];
            ++n_slice;
        }
        if (ev.sem_full_u.size() == n_classes) {
            for (std::size_t k = 0; k < n_classes; ++k) full_sums[k] += ev.sem_full_u[k];
            ++n_full;
        }
    }

    const auto colors = ThesisStyle::palette();
    TH1D h_full("h_sem_full", "", static_cast<int>(n_classes), 0.0, static_cast<double>(n_classes));
    TH1D h_slice("h_sem_slice", "", static_cast<int>(n_classes), 0.0, static_cast<double>(n_classes));
    h_full.SetDirectory(nullptr);
    h_slice.SetDirectory(nullptr);
    ThesisStyle::style_filled_histogram(
        h_full, colors.detector_scale, 1, 1, TColor::GetColor("#e5e7eb"), 1001);
    ThesisStyle::style_line(h_slice, colors.antineutrino, 1, 2);

    double max_mean = 1.0;
    for (std::size_t k = 0; k < n_classes; ++k) {
        const double mf = n_full > 0 ? full_sums[k] / static_cast<double>(n_full) : 0.0;
        const double ms = n_slice > 0 ? slice_sums[k] / static_cast<double>(n_slice) : 0.0;
        h_full.SetBinContent(static_cast<int>(k + 1), std::max(mf, 1.0e-3));
        h_slice.SetBinContent(static_cast<int>(k + 1), std::max(ms, 1.0e-3));
        max_mean = std::max({max_mean, mf, ms});
        const char* label = (k < data.semantic_labels.size()) ? data.semantic_labels[k].c_str() : "";
        h_full.GetXaxis()->SetBinLabel(static_cast<int>(k + 1), label);
    }

    TCanvas canvas("c_sem_full_vs_slice", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kLabelHeavy1D, 0.155, 0.185);
    canvas.SetLogy(1);

    h_full.SetStats(false);
    h_full.SetTitle("");
    h_full.SetMinimum(0.01);
    h_full.SetMaximum(max_mean * 3.0);
    h_full.GetYaxis()->SetTitle("Mean Plane-U pixels per event");
    h_full.GetXaxis()->SetLabelSize(0.029);
    h_full.GetXaxis()->LabelsOption("u");
    h_full.GetYaxis()->SetTitleOffset(1.10);
    h_full.Draw("HIST");
    h_slice.Draw("HIST SAME");
    gPad->RedrawAxis();

    TLegend legend(0.115, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.0225);
    legend.SetNColumns(2);
    legend.SetMargin(0.18);
    legend.AddEntry(&h_full, "Full window (Plane U)", "f");
    legend.AddEntry(&h_slice, "Cropped slice window (Plane U)", "l");
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, cosmic rejection via slice cropping)", 0.115, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_vertex_in_window_efficiency(const FixtureData& data, const std::string& out_stem)
{
    constexpr int nbins = 20;
    constexpr double xmin = 0.0;
    constexpr double xmax = 1040.0;

    TH1D h_den("h_vwin_den", "", nbins, xmin, xmax);
    TH1D h_crop("h_vwin_crop", "", nbins, xmin, xmax);
    TH1D h_full("h_vwin_full", "", nbins, xmin, xmax);
    for (auto* h : {&h_den, &h_crop, &h_full}) h->SetDirectory(nullptr);

    for (const auto& ev : data.events) {
        if (ev.selection_pass == 0 || !std::isfinite(ev.nu_vtx_z)) continue;
        if (ev.nu_vtx_z < xmin || ev.nu_vtx_z >= xmax) continue;
        h_den.Fill(ev.nu_vtx_z);
        if (ev.vtx_in_img_u) h_crop.Fill(ev.nu_vtx_z);
        if (ev.vtx_in_full_u) h_full.Fill(ev.nu_vtx_z);
    }

    TEfficiency eff_crop(h_crop, h_den);
    TEfficiency eff_full(h_full, h_den);
    eff_crop.SetStatisticOption(TEfficiency::kFCP);
    eff_full.SetStatisticOption(TEfficiency::kFCP);
    std::unique_ptr<TGraphAsymmErrors> g_crop(eff_crop.CreateGraph());
    std::unique_ptr<TGraphAsymmErrors> g_full(eff_full.CreateGraph());

    const auto colors = ThesisStyle::palette();
    g_crop->SetLineColor(colors.antineutrino);
    g_crop->SetMarkerColor(colors.antineutrino);
    g_crop->SetMarkerStyle(kFullCircle);
    g_crop->SetMarkerSize(1.15);
    g_crop->SetLineWidth(2);

    g_full->SetLineColor(colors.flux_axis);
    g_full->SetMarkerColor(colors.flux_axis);
    g_full->SetMarkerStyle(kOpenSquare);
    g_full->SetMarkerSize(1.15);
    g_full->SetLineWidth(2);

    TCanvas canvas("c_vtx_in_win", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155, -1.0, true);
    TH2D frame("frame_vtx_in_win", "", 1, xmin, xmax, 1, 0.72, 1.04);
    style_frame(frame, "True SCE vertex z [cm]", "Vertex-in-image fraction (Plane U)");

    TLine unity(xmin, 1.0, xmax, 1.0);
    unity.SetLineColor(colors.detector_scale);
    unity.SetLineStyle(2);
    unity.SetLineWidth(2);
    unity.Draw("SAME");

    g_full->Draw("PZ SAME");
    g_crop->Draw("PZ SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.0225);
    legend.SetNColumns(2);
    legend.SetMargin(0.18);
    legend.AddEntry(g_crop.get(), "Cropped window (is_vtx_in_image_u)", "lep");
    legend.AddEntry(g_full.get(), "Full window (is_vtx_in_full_image_u)", "lep");
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, selection_pass != 0)", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_systematics_suite(
    const FixtureData& data,
    const std::string& env_stem,
    const std::string& cov_stem,
    const std::string& corr_stem,
    const std::string& fam_stem)
{
    constexpr int nbins = 20;
    constexpr double xmin = 0.0;
    constexpr double xmax = 1.0;

    std::vector<double> nominal(nbins, 0.0);
    constexpr std::size_t n_genie = 100;
    constexpr std::size_t n_ppfx = 100;
    constexpr std::size_t n_reint = 1000;

    std::vector<std::vector<double>> genie_u(n_genie, std::vector<double>(nbins, 0.0));
    std::vector<std::vector<double>> ppfx_u(n_ppfx, std::vector<double>(nbins, 0.0));
    std::vector<std::vector<double>> reint_u(n_reint, std::vector<double>(nbins, 0.0));

    for (const auto& ev : data.events) {
        if (ev.selection_pass == 0) continue;
        const int bin = find_bin(nbins, xmin, xmax, ev.topological_score);
        if (bin < 0) continue;

        nominal[static_cast<std::size_t>(bin)] += ev.cv_weight;

        for (std::size_t u = 0; u < n_genie; ++u) {
            const double w = (u < ev.w_genie.size()) ? decode_universe_weight(ev.w_genie[u]) : 1.0;
            genie_u[u][static_cast<std::size_t>(bin)] += ev.cv_weight * w;
        }
        for (std::size_t u = 0; u < n_ppfx; ++u) {
            const double w = (u < ev.w_ppfx.size()) ? decode_universe_weight(ev.w_ppfx[u]) : 1.0;
            ppfx_u[u][static_cast<std::size_t>(bin)] += ev.cv_weight * w;
        }
        for (std::size_t u = 0; u < n_reint; ++u) {
            const double w = (u < ev.w_reint.size()) ? decode_universe_weight(ev.w_reint[u]) : 1.0;
            reint_u[u][static_cast<std::size_t>(bin)] += ev.cv_weight * w;
        }
    }

    using Matrix = std::vector<std::vector<double>>;
    auto compute_family_cov = [&](const std::vector<std::vector<double>>& universes) {
        Matrix cov(nbins, std::vector<double>(nbins, 0.0));
        if (universes.empty()) return cov;
        const double inv_n = 1.0 / static_cast<double>(universes.size());
        for (const auto& univ : universes) {
            for (int i = 0; i < nbins; ++i) {
                const double di = univ[static_cast<std::size_t>(i)] - nominal[static_cast<std::size_t>(i)];
                for (int j = 0; j < nbins; ++j) {
                    const double dj = univ[static_cast<std::size_t>(j)] - nominal[static_cast<std::size_t>(j)];
                    cov[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] += inv_n * di * dj;
                }
            }
        }
        return cov;
    };

    const Matrix cov_genie = compute_family_cov(genie_u);
    const Matrix cov_ppfx = compute_family_cov(ppfx_u);
    const Matrix cov_reint = compute_family_cov(reint_u);
    Matrix cov(nbins, std::vector<double>(nbins, 0.0));
    for (int i = 0; i < nbins; ++i) {
        for (int j = 0; j < nbins; ++j) {
            cov[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] =
                cov_genie[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] +
                cov_ppfx[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] +
                cov_reint[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
        }
    }

    const auto colors = ThesisStyle::palette();
    TH1D h_nom("h_syst_nom", "", nbins, xmin, xmax);
    TH1D h_band("h_syst_band", "", nbins, xmin, xmax);
    TH1D h_up("h_syst_up", "", nbins, xmin, xmax);
    TH1D h_dn("h_syst_dn", "", nbins, xmin, xmax);
    for (auto* h : {&h_nom, &h_band, &h_up, &h_dn}) h->SetDirectory(nullptr);

    double max_y = 0.0;
    for (int i = 0; i < nbins; ++i) {
        const double y = nominal[static_cast<std::size_t>(i)];
        const double sig = std::sqrt(std::max(0.0, cov[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)]));
        h_nom.SetBinContent(i + 1, y);
        h_nom.SetBinError(i + 1, 0.0);
        h_band.SetBinContent(i + 1, y);
        h_band.SetBinError(i + 1, sig);
        h_up.SetBinContent(i + 1, y + sig);
        h_dn.SetBinContent(i + 1, std::max(0.0, y - sig));
        max_y = std::max(max_y, y + sig);
    }
    max_y = (max_y > 0.0) ? max_y * 1.24 : 10.0;

    ThesisStyle::style_line(h_nom, colors.reference, 1, 2);
    ThesisStyle::style_line(h_up, colors.flux_axis, 11, 2);
    ThesisStyle::style_line(h_dn, colors.antineutrino, 11, 2);
    h_band.SetFillColor(TColor::GetColor("#e2e8f0"));
    h_band.SetFillStyle(1001);
    h_band.SetLineColor(TColor::GetColor("#94a3b8"));
    h_band.SetLineWidth(1);
    h_band.SetMarkerSize(0);

    {
        TCanvas canvas("c_syst_env", "", 2800, 1575);
        setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155);
        TH2D frame("frame_syst_env", "", 1, xmin, xmax, 1, 0.0, max_y);
        style_frame(frame, "Topological score", "Weighted events (CV)");
        h_band.Draw("E2 SAME");
        h_up.Draw("HIST ][ SAME");
        h_dn.Draw("HIST ][ SAME");
        h_nom.Draw("HIST ][ SAME");
        frame.Draw("AXIS SAME");
        gPad->RedrawAxis();

        TLegend legend(0.095, 0.916, 0.905, 0.980);
        ThesisStyle::style_legend(legend, 0.022);
        legend.SetNColumns(4);
        legend.SetMargin(0.18);
        legend.AddEntry(&h_nom, "Nominal (CV)", "l");
        legend.AddEntry(&h_band, "#pm1#sigma total multisim", "f");
        legend.AddEntry(&h_up, "+1#sigma envelope", "l");
        legend.AddEntry(&h_dn, "-1#sigma envelope", "l");
        legend.Draw();

        draw_header_note("Placeholder (test.root fixture, 565 selected events; GENIE #oplus PPFX #oplus Reint)", 0.095, 0.873);
        ThesisStyle::save_canvas(canvas, env_stem);
    }

    // Fractional covariance heatmap & Pearson correlation heatmap
    TH2D h_cov("h_frac_cov", "", nbins, xmin, xmax, nbins, xmin, xmax);
    TH2D h_corr("h_corr_mat", "", nbins, xmin, xmax, nbins, xmin, xmax);
    h_cov.SetDirectory(nullptr);
    h_corr.SetDirectory(nullptr);
    double max_abs_cov = 0.0;
    for (int i = 0; i < nbins; ++i) {
        const double var_i = std::max(0.0, cov[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)]);
        for (int j = 0; j < nbins; ++j) {
            const double var_j = std::max(0.0, cov[static_cast<std::size_t>(j)][static_cast<std::size_t>(j)]);
            const double denom_f = nominal[static_cast<std::size_t>(i)] * nominal[static_cast<std::size_t>(j)];
            const double frac = denom_f > 0.0 ? cov[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] / denom_f : 0.0;
            h_cov.SetBinContent(i + 1, j + 1, frac);
            max_abs_cov = std::max(max_abs_cov, std::abs(frac));

            const double denom_c = std::sqrt(var_i * var_j);
            const double corr = denom_c > 0.0 ? cov[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] / denom_c : 0.0;
            h_corr.SetBinContent(i + 1, j + 1, std::clamp(corr, -1.0, 1.0));
        }
    }

    auto draw_diverging_matrix = [&](TH2D& hist, const char* cname, const char* z_title, double zlim, const std::string& stem) {
        TCanvas canvas(cname, "", 2800, 1575);
        setup_heatmap_canvas(canvas);
        ThesisStyle::apply_diverging_ratio_palette(0.5);
        ThesisStyle::style_heatmap_axes(
            hist, "Topological score (bin i)", "Topological score (bin j)", z_title, 1.35);
        hist.SetMinimum(-zlim);
        hist.SetMaximum(zlim);
        hist.Draw("COLZ");
        gPad->RedrawAxis();
        draw_header_note("Placeholder (test.root fixture, GENIE #oplus PPFX #oplus Reint)", 0.135);
        ThesisStyle::save_canvas(canvas, stem);
        gStyle->SetPalette(kBird);
        gStyle->SetNumberContours(255);
    };

    draw_diverging_matrix(h_cov, "c_frac_cov", "Fractional covariance", std::max(0.05, max_abs_cov), cov_stem);
    draw_diverging_matrix(h_corr, "c_corr_mat", "Correlation coefficient", 1.0, corr_stem);

    // Per-family fractional sigma breakdown
    TH1D h_fg("h_fam_genie", "", nbins, xmin, xmax);
    TH1D h_fp("h_fam_ppfx", "", nbins, xmin, xmax);
    TH1D h_fr("h_fam_reint", "", nbins, xmin, xmax);
    TH1D h_ft("h_fam_tot", "", nbins, xmin, xmax);
    for (auto* h : {&h_fg, &h_fp, &h_fr, &h_ft}) h->SetDirectory(nullptr);

    double max_frac = 0.0;
    for (int i = 0; i < nbins; ++i) {
        const double y = nominal[static_cast<std::size_t>(i)];
        auto frac_sig = [&](const Matrix& m) {
            return y > 0.0 ? 100.0 * std::sqrt(std::max(0.0, m[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)])) / y : 0.0;
        };
        const double sg = frac_sig(cov_genie);
        const double sp = frac_sig(cov_ppfx);
        const double sr = frac_sig(cov_reint);
        const double st = frac_sig(cov);
        h_fg.SetBinContent(i + 1, sg);
        h_fp.SetBinContent(i + 1, sp);
        h_fr.SetBinContent(i + 1, sr);
        h_ft.SetBinContent(i + 1, st);
        max_frac = std::max(max_frac, st);
    }

    ThesisStyle::style_line(h_ft, colors.reference, 1, 2);
    ThesisStyle::style_line(h_fg, colors.antineutrino, 11, 2);
    ThesisStyle::style_line(h_fp, colors.flux_axis, 12, 2);
    ThesisStyle::style_line(h_fr, colors.particle_pion, 14, 2);

    {
        const double ymax = std::max(10.0, max_frac * 1.15);
        TCanvas canvas("c_fam_breakdown", "", 2800, 1575);
        setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155);
        TH2D frame("frame_fam_breakdown", "", 1, xmin, xmax, 1, 0.0, ymax);
        style_frame(frame, "Topological score", "Fractional 1#sigma uncertainty [%]");

        h_fg.Draw("HIST ][ SAME");
        h_fp.Draw("HIST ][ SAME");
        h_fr.Draw("HIST ][ SAME");
        h_ft.Draw("HIST ][ SAME");
        frame.Draw("AXIS SAME");
        gPad->RedrawAxis();

        TLegend legend(0.095, 0.916, 0.905, 0.980);
        ThesisStyle::style_legend(legend, 0.0225);
        legend.SetNColumns(4);
        legend.SetMargin(0.18);
        legend.AddEntry(&h_ft, "Total", "l");
        legend.AddEntry(&h_fg, "GENIE", "l");
        legend.AddEntry(&h_fp, "PPFX flux", "l");
        legend.AddEntry(&h_fr, "Geant4 reint.", "l");
        legend.Draw();

        draw_header_note("Placeholder (test.root fixture)", 0.095, 0.873);
        ThesisStyle::save_canvas(canvas, fam_stem);
    }
}

void plot_synthetic_classifier_score(
    const std::string& out_stem,
    const std::string& note_label,
    double yield_scale,
    unsigned int seed)
{
    constexpr int nbins = 24;
    constexpr double xmin = -6.0;
    constexpr double xmax = 6.0;

    TH1D h_cc("h_synth_cc", "", nbins, xmin, xmax);
    TH1D h_nc("h_synth_nc", "", nbins, xmin, xmax);
    TH1D h_ext("h_synth_ext", "", nbins, xmin, xmax);
    TH1D h_sig("h_synth_sig", "", nbins, xmin, xmax);
    TH1D h_tot("h_synth_tot", "", nbins, xmin, xmax);
    TH1D h_data("h_synth_data", "", nbins, xmin, xmax);
    for (auto* h : {&h_cc, &h_nc, &h_ext, &h_sig, &h_tot, &h_data}) h->SetDirectory(nullptr);

    TRandom3 rng(seed);
    const int n_cc = static_cast<int>(std::round(4800 * yield_scale));
    const int n_nc = static_cast<int>(std::round(1400 * yield_scale));
    const int n_ext = static_cast<int>(std::round(850 * yield_scale));
    const int n_sig = static_cast<int>(std::round(240 * yield_scale));
    for (int i = 0; i < n_cc; ++i) h_cc.Fill(rng.Gaus(-2.1, 1.35));
    for (int i = 0; i < n_nc; ++i) h_nc.Fill(rng.Gaus(-1.5, 1.55));
    for (int i = 0; i < n_ext; ++i) h_ext.Fill(rng.Gaus(-2.6, 1.65));
    for (int i = 0; i < n_sig; ++i) h_sig.Fill(rng.Gaus(2.4, 1.10));

    style_category_hist(h_cc, "#1f5fff", "#123bba", 1001, 1);
    style_category_hist(h_nc, "#d6c900", "#8d8300", 1001, 1);
    style_category_hist(h_ext, "#d1d5db", "#6b7280", 1001, 1);
    style_category_hist(h_sig, "#00a65a", "#006f3c", 1001, 1);

    THStack stack("stack_synth_dx", "");
    stack.Add(&h_ext, "HIST");
    stack.Add(&h_nc, "HIST");
    stack.Add(&h_cc, "HIST");
    stack.Add(&h_sig, "HIST");

    for (int b = 1; b <= nbins; ++b) {
        const double mc = h_ext.GetBinContent(b) + h_nc.GetBinContent(b) +
                          h_cc.GetBinContent(b) + h_sig.GetBinContent(b);
        const double syst = 0.12 * mc;
        const double err = std::sqrt(mc + syst * syst);
        h_tot.SetBinContent(b, mc);
        h_tot.SetBinError(b, err);
        h_data.SetBinContent(b, rng.Poisson(mc));
    }

    h_tot.SetFillColor(TColor::GetColor("#374151"));
    h_tot.SetFillStyle(3345);
    h_tot.SetLineColor(TColor::GetColor("#374151"));
    h_tot.SetMarkerSize(0);
    h_data.SetMarkerStyle(kFullCircle);
    h_data.SetMarkerSize(1.05);
    h_data.SetLineColor(kBlack);
    h_data.SetLineWidth(2);

    const double max_y = std::max(h_tot.GetMaximum(), h_data.GetMaximum()) * 1.15;

    TCanvas canvas("c_synth_dx", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.180);
    TH2D frame("frame_synth_dx", "", 1, xmin, xmax, 1, 0.0, max_y);
    style_frame(frame, "Prior-corrected neural discriminant D(x)", "Expected / pseudo-data events");

    stack.Draw("HIST SAME");
    h_tot.Draw("E2 SAME");
    h_data.Draw("E1 SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.892, 0.905, 0.982);
    ThesisStyle::style_legend(legend, 0.022);
    legend.SetNColumns(3);
    legend.SetMargin(0.18);
    legend.SetEntrySeparation(0.06);
    legend.AddEntry(&h_sig, "Signal (#Omega_{fid})", "f");
    legend.AddEntry(&h_cc, "#nu_{#mu}CC", "f");
    legend.AddEntry(&h_nc, "#nu_{x}NC", "f");
    legend.AddEntry(&h_ext, "Cosmic / Out-FV", "f");
    legend.AddEntry(&h_tot, "MC stat. + syst. unc.", "f");
    legend.AddEntry(&h_data, "Pseudo-data", "lep");
    legend.Draw();

    draw_header_note(note_label.c_str(), 0.095, 0.856);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_synthetic_profile_scan(const std::string& out_stem)
{
    constexpr int npts = 101;
    std::vector<double> mu(npts), q_full(npts), q_stat(npts);
    const double mu_hat = 1.00;
    const double sigma_stat = 0.24;
    const double sigma_full = 0.34;
    for (int i = 0; i < npts; ++i) {
        const double x = 2.5 * static_cast<double>(i) / static_cast<double>(npts - 1);
        mu[static_cast<std::size_t>(i)] = x;
        q_full[static_cast<std::size_t>(i)] = std::pow((x - mu_hat) / sigma_full, 2);
        q_stat[static_cast<std::size_t>(i)] = std::pow((x - mu_hat) / sigma_stat, 2);
    }

    const auto colors = ThesisStyle::palette();
    TGraph g_full(npts, mu.data(), q_full.data());
    TGraph g_stat(npts, mu.data(), q_stat.data());
    ThesisStyle::style_line(g_full, colors.reference, 1, 2);
    ThesisStyle::style_line(g_stat, colors.antineutrino, 11, 2);

    TCanvas canvas("c_synth_qmu", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.130);
    TH2D frame("frame_synth_qmu", "", 1, 0.0, 2.5, 1, 0.0, 9.0);
    style_frame(frame, "Cross-section scale #mu = #bar{#sigma}_{#Omega} / #bar{#sigma}_{#Omega,0}", "-2#Delta ln L(#mu)");

    TLine line_1s(0.0, 1.0, 2.5, 1.0);
    TLine line_2s(0.0, 4.0, 2.5, 4.0);
    for (auto* l : {&line_1s, &line_2s}) {
        l->SetLineColor(colors.detector_scale);
        l->SetLineStyle(2);
        l->SetLineWidth(2);
        l->Draw("SAME");
    }

    g_stat.Draw("L SAME");
    g_full.Draw("L SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLatex thr;
    thr.SetTextFont(42);
    thr.SetTextSize(0.022);
    thr.SetTextAlign(31);
    thr.SetTextColor(colors.detector_scale);
    thr.DrawLatex(2.44, 1.18, "1#sigma (68%)");
    thr.DrawLatex(2.44, 4.18, "2#sigma (95%)");

    TLegend legend(0.42, 0.905, 0.905, 0.975);
    ThesisStyle::style_legend(legend, 0.0225);
    legend.SetNColumns(2);
    legend.SetMargin(0.18);
    legend.AddEntry(&g_full, "Stat. + Syst. (Asimov placeholder)", "l");
    legend.AddEntry(&g_stat, "Stat. only", "l");
    legend.Draw();

    draw_header_note("Synthetic placeholder", 0.095, 0.938);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_synthetic_training_loss(const std::string& out_stem)
{
    constexpr int npts = 101;
    std::vector<double> iter(npts), train_loss(npts), val_loss(npts);
    TRandom3 rng(9001);
    for (int i = 0; i < npts; ++i) {
        const double t = static_cast<double>(i) * 100.0;
        iter[static_cast<std::size_t>(i)] = t;
        const double decay = 0.18 + 0.51 * std::exp(-t / 2400.0);
        train_loss[static_cast<std::size_t>(i)] = decay + rng.Gaus(0.0, 0.008);
        val_loss[static_cast<std::size_t>(i)] = decay + 0.022 + 0.015 * (t / 10000.0) + rng.Gaus(0.0, 0.010);
    }

    const auto colors = ThesisStyle::palette();
    TGraph g_tr(npts, iter.data(), train_loss.data());
    TGraph g_va(npts, iter.data(), val_loss.data());
    ThesisStyle::style_line(g_tr, colors.antineutrino, 1, 2);
    ThesisStyle::style_line(g_va, colors.flux_axis, 11, 2);

    TCanvas canvas("c_train_loss", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155, -1.0, true);
    TH2D frame("frame_train_loss", "", 1, 0.0, 10000.0, 1, 0.10, 0.78);
    style_frame(frame, "Training iteration", "Balanced weighted cross-entropy loss");

    g_tr.Draw("L SAME");
    g_va.Draw("L SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.0225);
    legend.SetNColumns(2);
    legend.SetMargin(0.18);
    legend.AddEntry(&g_tr, "Training mini-batch loss", "l");
    legend.AddEntry(&g_va, "Held-out validation loss", "l");
    legend.Draw();

    draw_header_note("Synthetic placeholder (T = 10,000, polynomial LR schedule)", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_synthetic_roc_curve(const std::string& out_stem)
{
    constexpr int npts = 101;
    std::vector<double> eff(npts), rej_cnn(npts), rej_add(npts), rej_topo(npts);
    for (int i = 0; i < npts; ++i) {
        const double s = static_cast<double>(i) / static_cast<double>(npts - 1);
        eff[static_cast<std::size_t>(i)] = s;
        rej_cnn[static_cast<std::size_t>(i)] = 1.0 - std::pow(s, 4.2);
        rej_add[static_cast<std::size_t>(i)] = 1.0 - std::pow(s, 3.0);
        rej_topo[static_cast<std::size_t>(i)] = 1.0 - std::pow(s, 1.45);
    }

    const auto colors = ThesisStyle::palette();
    TGraph g_cnn(npts, eff.data(), rej_cnn.data());
    TGraph g_add(npts, eff.data(), rej_add.data());
    TGraph g_top(npts, eff.data(), rej_topo.data());
    ThesisStyle::style_line(g_cnn, colors.antineutrino, 1, 2);
    ThesisStyle::style_line(g_add, colors.particle_pion, 11, 2);
    ThesisStyle::style_line(g_top, colors.detector_scale, 12, 2);

    TCanvas canvas("c_roc", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155, -1.0, true);
    TH2D frame("frame_roc", "", 1, 0.0, 1.0, 1, 0.0, 1.04);
    style_frame(frame, "Signal efficiency #varepsilon_{sig}", "Background rejection (1 - #varepsilon_{bkg})");

    g_top.Draw("L SAME");
    g_add.Draw("L SAME");
    g_cnn.Draw("L SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.022);
    legend.SetNColumns(3);
    legend.SetMargin(0.18);
    legend.AddEntry(&g_cnn, "U+V+W Sparse U-ResNet", "l");
    legend.AddEntry(&g_add, "Additive plane-evidence", "l");
    legend.AddEntry(&g_top, "Pandora topological score", "l");
    legend.Draw();

    draw_header_note("Synthetic placeholder", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_synthetic_inference_latency(const std::string& out_stem)
{
    constexpr int npts = 25;
    std::vector<double> nact(npts), t_inf(npts), t_tot(npts);
    TRandom3 rng(555);
    for (int i = 0; i < npts; ++i) {
        const double occ = 1000.0 + 1000.0 * static_cast<double>(i);
        nact[static_cast<std::size_t>(i)] = occ;
        t_inf[static_cast<std::size_t>(i)] = 18.0 + 0.0024 * occ + rng.Gaus(0.0, 1.5);
        t_tot[static_cast<std::size_t>(i)] = t_inf[static_cast<std::size_t>(i)] + 36.0 + rng.Gaus(0.0, 2.2);
    }

    const auto colors = ThesisStyle::palette();
    TGraph g_inf(npts, nact.data(), t_inf.data());
    TGraph g_tot(npts, nact.data(), t_tot.data());
    ThesisStyle::style_line(g_inf, colors.antineutrino, 1, 2);
    ThesisStyle::style_line(g_tot, colors.flux_axis, 11, 2);
    g_inf.SetMarkerStyle(kFullCircle);
    g_inf.SetMarkerColor(colors.antineutrino);
    g_inf.SetMarkerSize(1.0);
    g_tot.SetMarkerStyle(kOpenSquare);
    g_tot.SetMarkerColor(colors.flux_axis);
    g_tot.SetMarkerSize(1.0);

    TCanvas canvas("c_inf_lat", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155, -1.0, true);
    TH2D frame("frame_inf_lat", "", 1, 0.0, 26000.0, 1, 0.0, 130.0);
    style_frame(frame, "Total 3-plane active pixels N_{act}", "Per-event runtime [ms]");

    g_inf.Draw("LP SAME");
    g_tot.Draw("LP SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.022);
    legend.SetNColumns(2);
    legend.SetMargin(0.18);
    legend.AddEntry(&g_tot, "Total Apptainer IPC latency (inf_t_exec_total_ms)", "lp");
    legend.AddEntry(&g_inf, "Sparse forward pass (inf_t_child_infer_ms)", "lp");
    legend.Draw();

    draw_header_note("Synthetic placeholder (inf_t_* empty on test.root)", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_synthetic_nuisance_pulls(const std::string& out_stem)
{
    const std::array<const char*, 12> labels = {
        "PPFX PC1", "PPFX PC2", "PPFX PC3",
        "MaCCQE", "NormCCMEC", "FrInel_{N}", "FrCEx_{#pi}",
        "G4 reint.", "Detector SCE", "WireMod X", "WireMod YZ", "Recomb."
    };
    const std::array<double, 12> pulls = {
        -0.18, 0.24, -0.09, 0.31, -0.22, 0.14, -0.11, 0.08, -0.27, 0.15, -0.06, 0.12
    };
    const std::array<double, 12> errs = {
        0.52, 0.68, 0.84, 0.61, 0.58, 0.77, 0.89, 0.82, 0.72, 0.85, 0.91, 0.88
    };

    const int n = static_cast<int>(labels.size());
    std::vector<double> x(n), ex(n, 0.0);
    for (int i = 0; i < n; ++i) x[static_cast<std::size_t>(i)] = static_cast<double>(i) + 0.5;

    TGraphAsymmErrors g_pull(n, x.data(), pulls.data(), ex.data(), ex.data(), errs.data(), errs.data());
    g_pull.SetMarkerStyle(kFullCircle);
    g_pull.SetMarkerSize(1.25);
    g_pull.SetMarkerColor(kBlack);
    g_pull.SetLineColor(kBlack);
    g_pull.SetLineWidth(2);

    TCanvas canvas("c_nuisance_pulls", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kLabelHeavy1D, 0.155, 0.215);

    TH2D frame("frame_pulls", "", n, 0.0, static_cast<double>(n), 1, -2.6, 2.6);
    for (int i = 0; i < n; ++i) {
        frame.GetXaxis()->SetBinLabel(i + 1, labels[static_cast<std::size_t>(i)]);
    }
    style_frame(frame, "Nuisance parameter", "Post-fit pull (#hat{#eta} - #eta_{0}) / #sigma_{prior}");
    frame.GetXaxis()->SetLabelSize(0.029);
    frame.GetXaxis()->SetTitleOffset(1.55);
    frame.GetXaxis()->LabelsOption("u");

    TBox b2(0.0, -2.0, static_cast<double>(n), 2.0);
    b2.SetFillColor(TColor::GetColor("#fef3c7"));
    b2.SetLineWidth(0);
    b2.Draw("SAME");

    TBox b1(0.0, -1.0, static_cast<double>(n), 1.0);
    b1.SetFillColor(TColor::GetColor("#d1fae5"));
    b1.SetLineWidth(0);
    b1.Draw("SAME");

    TLine zero(0.0, 0.0, static_cast<double>(n), 0.0);
    zero.SetLineColor(ThesisStyle::palette().detector_scale);
    zero.SetLineStyle(2);
    zero.SetLineWidth(2);
    zero.Draw("SAME");

    g_pull.Draw("PZ SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.115, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.022);
    legend.SetNColumns(3);
    legend.SetMargin(0.18);
    legend.AddEntry(&b1, "#pm1#sigma prior", "f");
    legend.AddEntry(&b2, "#pm2#sigma prior", "f");
    legend.AddEntry(&g_pull, "Post-fit pull & constraint (Asimov)", "lep");
    legend.Draw();

    draw_header_note("Synthetic placeholder", 0.115, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_synthetic_cls_llr(const std::string& out_stem)
{
    constexpr int nbins = 40;
    constexpr double xmin = -12.0;
    constexpr double xmax = 12.0;

    TH1D h_b("h_llr_b", "", nbins, xmin, xmax);
    TH1D h_sb("h_llr_sb", "", nbins, xmin, xmax);
    h_b.SetDirectory(nullptr);
    h_sb.SetDirectory(nullptr);

    TRandom3 rng(2026);
    for (int i = 0; i < 8000; ++i) {
        h_b.Fill(rng.Gaus(2.4, 2.3));
        h_sb.Fill(rng.Gaus(-2.6, 2.3));
    }
    h_b.Scale(1.0 / (h_b.Integral() * h_b.GetBinWidth(1)));
    h_sb.Scale(1.0 / (h_sb.Integral() * h_sb.GetBinWidth(1)));

    const auto colors = ThesisStyle::palette();
    ThesisStyle::style_filled_histogram(
        h_b, colors.antineutrino, 1, 2, TColor::GetColor("#bfdbfe"), 3345);
    ThesisStyle::style_filled_histogram(
        h_sb, colors.flux_axis, 11, 2, TColor::GetColor("#fecdd3"), 3354);

    const double max_y = std::max(h_b.GetMaximum(), h_sb.GetMaximum()) * 1.15;
    TCanvas canvas("c_cls_llr", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155);
    TH2D frame("frame_cls_llr", "", 1, xmin, xmax, 1, 0.0, max_y);
    style_frame(frame, "LLR = -2 ln(L_{s+b} / L_{b})", "Pseudoexperiment density");

    h_b.Draw("HIST SAME");
    h_sb.Draw("HIST SAME");

    const double llr_obs = -2.1;
    TLine l_obs(llr_obs, 0.0, llr_obs, max_y * 0.92);
    l_obs.SetLineColor(colors.reference);
    l_obs.SetLineStyle(2);
    l_obs.SetLineWidth(2);
    l_obs.Draw("SAME");

    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.022);
    legend.SetNColumns(3);
    legend.SetMargin(0.18);
    legend.AddEntry(&h_b, "Background-only (H_{b})", "f");
    legend.AddEntry(&h_sb, "Signal + background (H_{s+b})", "f");
    legend.AddEntry(&l_obs, "Median H_{s+b} / Asimov", "l");
    legend.Draw();

    draw_header_note("Synthetic placeholder", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_synthetic_toy_coverage(const std::string& out_stem)
{
    constexpr int nbins = 32;
    constexpr double xmin = -4.0;
    constexpr double xmax = 4.0;

    TH1D h_pull("h_toy_pull", "", nbins, xmin, xmax);
    h_pull.SetDirectory(nullptr);
    TRandom3 rng(7777);
    for (int i = 0; i < 4000; ++i) {
        h_pull.Fill(rng.Gaus(0.02, 1.01));
    }
    h_pull.Scale(1.0 / (h_pull.Integral() * h_pull.GetBinWidth(1)));

    const auto colors = ThesisStyle::palette();
    ThesisStyle::style_filled_histogram(
        h_pull, colors.antineutrino, 1, 1, TColor::GetColor("#dbeafe"), 1001);

    TF1 f_gaus("f_unit_gaus", "TMath::Gaus(x, 0.0, 1.0, true)", xmin, xmax);
    f_gaus.SetLineColor(colors.reference);
    f_gaus.SetLineStyle(11);
    f_gaus.SetLineWidth(2);

    const double max_y = std::max(h_pull.GetMaximum(), 0.42) * 1.15;
    TCanvas canvas("c_toy_cov", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155);
    TH2D frame("frame_toy_cov", "", 1, xmin, xmax, 1, 0.0, max_y);
    style_frame(frame, "Signal-strength pull (#hat{#mu} - #mu_{true}) / #sigma_{#mu}", "Pseudoexperiment density");

    h_pull.Draw("HIST SAME");
    f_gaus.Draw("SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.022);
    legend.SetNColumns(2);
    legend.SetMargin(0.18);
    legend.AddEntry(&h_pull, "Collie toy ensemble (N = 4,000)", "f");
    legend.AddEntry(&f_gaus, "Unit normal N(0, 1)", "l");
    legend.Draw();

    draw_header_note("Synthetic placeholder", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void draw_track_segment(
    TH2F& det_hist,
    TH2F& sem_hist,
    double x0,
    double y0,
    double x1,
    double y1,
    float adc_peak,
    int semantic_label,
    TRandom3& rng,
    bool add_bragg = false)
{
    const double dx = x1 - x0;
    const double dy = y1 - y0;
    const int steps = std::max(10, static_cast<int>(std::hypot(dx, dy) * 3.0));
    for (int s = 0; s <= steps; ++s) {
        const double t = static_cast<double>(s) / static_cast<double>(steps);
        const double cx = x0 + t * dx;
        const double cy = y0 + t * dy;
        const double bragg = add_bragg ? (1.0 + 1.8 * std::pow(t, 4)) : 1.0;
        for (int ox = -2; ox <= 2; ++ox) {
            for (int oy = -2; oy <= 2; ++oy) {
                const double r2 = static_cast<double>(ox * ox + oy * oy);
                if (r2 > 3.2) continue;
                const int bx = static_cast<int>(std::round(cx)) + ox;
                const int by = static_cast<int>(std::round(cy)) + oy;
                if (bx < 1 || bx > det_hist.GetNbinsX() || by < 1 || by > det_hist.GetNbinsY()) continue;
                const float val = static_cast<float>(adc_peak * bragg * std::exp(-0.55 * r2) * rng.Uniform(0.75, 1.25));
                if (val > 2.5f) {
                    const float prev = det_hist.GetBinContent(bx, by);
                    det_hist.SetBinContent(bx, by, prev + val);
                    sem_hist.SetBinContent(bx, by, static_cast<float>(semantic_label));
                }
            }
        }
    }
}

void plot_synthetic_event_displays(const std::string& out_dir)
{
    const std::array<const char*, 3> planes = {"U", "V", "W"};
    const std::array<const char*, 3> plane_lower = {"u", "v", "w"};

    constexpr int palette_size = 15;
    const int background = TColor::GetColor(230, 230, 230);
    std::array<int, palette_size> sem_palette = {
        background,
        TColor::GetColor("#666666"),
        TColor::GetColor("#e41a1c"),
        TColor::GetColor("#377eb8"),
        TColor::GetColor("#4daf4a"),
        TColor::GetColor("#ff7f00"),
        TColor::GetColor("#984ea3"),
        TColor::GetColor("#ffff33"),
        TColor::GetColor("#1b9e77"),
        TColor::GetColor("#f781bf"),
        TColor::GetColor("#a65628"),
        TColor::GetColor("#66a61e"),
        TColor::GetColor("#e6ab02"),
        TColor::GetColor("#a6cee3"),
        TColor::GetColor("#b15928")
    };
    const std::array<const char*, palette_size> sem_labels = {
        "#emptyset", "Cosmic", "#mu", "e^{-}", "#gamma",
        "#pi^{#pm}", "#pi^{0}", "n", "p", "K^{#pm}",
        "K^{0}", "#Lambda", "#Sigma^{#pm}", "#Sigma^{0}", "Other"
    };

    for (std::size_t p = 0; p < 3; ++p) {
        const std::string pname = planes[p];
        const std::string plower = plane_lower[p];

        TH2F h_det(("h_det_" + plower).c_str(), "", 512, 0.0, 512.0, 512, 0.0, 512.0);
        TH2F h_sem(("h_sem_" + plower).c_str(), "", 512, 0.0, 512.0, 512, 0.0, 512.0);
        h_det.SetDirectory(nullptr);
        h_sem.SetDirectory(nullptr);

        for (int ix = 1; ix <= 512; ++ix) {
            for (int iy = 1; iy <= 512; ++iy) {
                h_det.SetBinContent(ix, iy, 1.0f);
                h_sem.SetBinContent(ix, iy, 0.0f);
            }
        }

        TRandom3 rng(static_cast<unsigned int>(7000 + p * 101));
        const double vx = (p == 0) ? 185.0 : ((p == 1) ? 265.0 : 210.0);
        const double vy = 225.0;
        const double mu_dx = (p == 0) ? 190.0 : ((p == 1) ? -145.0 : 165.0);
        const double p1_dx = (p == 0) ? -34.0 : ((p == 1) ? 48.0 : -26.0);
        const double lv_x = vx + ((p == 0) ? 58.0 : ((p == 1) ? -48.0 : 42.0));
        const double lv_y = vy - 62.0;
        const double lp_dx = (p == 0) ? 56.0 : ((p == 1) ? 48.0 : 62.0);
        const double lpi_dx = (p == 0) ? 74.0 : ((p == 1) ? -72.0 : 28.0);
        const double cos_x0 = (p == 0) ? 70.0 : ((p == 1) ? 430.0 : 95.0);
        const double cos_x1 = (p == 0) ? 440.0 : ((p == 1) ? 85.0 : 415.0);

        draw_track_segment(h_det, h_sem, vx, vy, vx + mu_dx, vy + 95.0, 48.f, 2, rng, false);
        draw_track_segment(h_det, h_sem, vx, vy, vx + p1_dx, vy + 38.0, 130.f, 8, rng, true);
        draw_track_segment(h_det, h_sem, lv_x, lv_y, lv_x + lp_dx, lv_y - 42.0, 145.f, 8, rng, true);
        draw_track_segment(h_det, h_sem, lv_x, lv_y, lv_x + lpi_dx, lv_y - 102.0, 55.f, 5, rng, false);
        draw_track_segment(h_det, h_sem, cos_x0, 415.0, cos_x1, 320.0, 42.f, 1, rng, false);

        auto style_ed_axes = [](TH2F& h) {
            h.SetStats(false);
            h.SetTitle("");
            h.GetXaxis()->SetTitle("Local wire coordinate");
            h.GetYaxis()->SetTitle("Local drift coordinate");
            h.GetXaxis()->CenterTitle(true);
            h.GetYaxis()->CenterTitle(true);
            h.GetXaxis()->SetTitleFont(42);
            h.GetYaxis()->SetTitleFont(42);
            h.GetXaxis()->SetTitleSize(0.036);
            h.GetYaxis()->SetTitleSize(0.036);
            h.GetXaxis()->SetTitleOffset(0.85);
            h.GetYaxis()->SetTitleOffset(0.85);
            h.GetXaxis()->SetTickLength(0);
            h.GetYaxis()->SetTickLength(0);
            h.GetXaxis()->SetLabelSize(0);
            h.GetYaxis()->SetLabelSize(0);
            h.GetXaxis()->SetAxisColor(kBlack);
            h.GetYaxis()->SetAxisColor(kBlack);
        };

        {
            gStyle->SetPalette(kBird);
            gStyle->SetNumberContours(255);
            TCanvas canvas(("c_det_" + plower).c_str(), "", 1800, 1845);
            canvas.SetCanvasSize(1800, 1845);
            canvas.SetFillColor(kWhite);
            canvas.SetFrameFillColor(kWhite);
            canvas.SetFrameBorderMode(0);
            canvas.SetFrameLineColor(kBlack);
            canvas.SetFrameLineWidth(1);
            canvas.SetTopMargin(0.122);
            canvas.SetBottomMargin(0.10);
            canvas.SetLeftMargin(0.10);
            canvas.SetRightMargin(0.10);
            canvas.SetTicks(1, 1);
            canvas.SetLogz(1);

            h_det.SetMinimum(1.0);
            h_det.SetMaximum(1000.0);
            style_ed_axes(h_det);
            h_det.Draw("COL");
            h_det.Draw("AXIS SAME");
            gPad->RedrawAxis();

            const std::string note = "Synthetic placeholder - Detector ADC, Plane " + pname;
            draw_header_note(note.c_str(), 0.10, 0.935, 0.023);
            ThesisStyle::save_canvas(canvas, out_dir + "/placeholder-event-display-detector-" + plower);
        }

        {
            gStyle->SetPalette(palette_size, sem_palette.data());
            TCanvas canvas(("c_sem_" + plower).c_str(), "", 1800, 1845);
            canvas.SetCanvasSize(1800, 1845);
            canvas.SetFillColor(kWhite);
            canvas.SetFrameFillColor(background);
            canvas.SetFrameBorderMode(0);
            canvas.SetFrameLineColor(kBlack);
            canvas.SetFrameLineWidth(1);
            canvas.SetTopMargin(0.122);
            canvas.SetBottomMargin(0.10);
            canvas.SetLeftMargin(0.10);
            canvas.SetRightMargin(0.10);
            canvas.SetTicks(1, 1);

            h_sem.GetZaxis()->SetRangeUser(-0.5, palette_size - 0.5);
            style_ed_axes(h_sem);
            h_sem.Draw("COL");
            h_sem.Draw("AXIS SAME");
            gPad->RedrawAxis();

            TLegend legend(0.46, 0.916, 0.90, 0.954, "", "brNDC");
            ThesisStyle::style_legend(legend, 0.023);
            legend.SetNColumns(4);
            legend.SetMargin(0.32);
            legend.SetEntrySeparation(0.06);
            const std::array<int, 4> shown = {2, 8, 5, 1};
            for (int idx : shown) {
                TLegendEntry* entry = legend.AddEntry(
                    static_cast<TObject*>(nullptr), sem_labels[static_cast<std::size_t>(idx)], "f");
                entry->SetFillColor(sem_palette[static_cast<std::size_t>(idx)]);
                entry->SetLineColor(TColor::GetColor("#374151"));
                entry->SetFillStyle(1001);
            }
            legend.Draw();

            const std::string note = "Synthetic placeholder - Plane " + pname;
            draw_header_note(note.c_str(), 0.10, 0.935, 0.023);
            ThesisStyle::save_canvas(canvas, out_dir + "/placeholder-event-display-semantic-" + plower);
            gStyle->SetPalette(kBird);
        }
    }
}

void plot_active_pixels_planes(const FixtureData& data, const std::string& out_stem)
{
    const auto colors = ThesisStyle::palette();
    TH1D hu("h_act_u", "", 24, 0.0, 24000.0);
    TH1D hv("h_act_v", "", 24, 0.0, 24000.0);
    TH1D hw("h_act_w", "", 24, 0.0, 24000.0);
    hu.SetDirectory(nullptr);
    hv.SetDirectory(nullptr);
    hw.SetDirectory(nullptr);

    ThesisStyle::style_line(hu, colors.particle_electron, 1, 2);
    ThesisStyle::style_line(hv, colors.particle_muon, 11, 2);
    ThesisStyle::style_line(hw, colors.particle_pion, 1, 2);

    for (const auto& ev : data.events) {
        if (ev.selection_pass == 0) continue;
        if (ev.active_u > 0) hu.Fill(ev.active_u);
        if (ev.active_v > 0) hv.Fill(ev.active_v);
        if (ev.active_w > 0) hw.Fill(ev.active_w);
    }

    const double max_y = std::max({hu.GetMaximum(), hv.GetMaximum(), hw.GetMaximum()}) * 1.15;

    TCanvas canvas("c_active_pixels_planes", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kStandard1D, 0.155);
    TH2D frame("frame_active_pixels", "", 1, 0.0, 24000.0, 1, 0.0, max_y);
    style_frame(frame, "Cropped-window active pixels per slice", "Selected events");

    hu.Draw("HIST ][ SAME");
    hv.Draw("HIST ][ SAME");
    hw.Draw("HIST ][ SAME");
    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TLegend legend(0.095, 0.916, 0.905, 0.980);
    ThesisStyle::style_legend(legend, 0.0225);
    legend.SetNColumns(3);
    legend.SetMargin(0.18);
    legend.AddEntry(&hu, "U induction plane", "l");
    legend.AddEntry(&hv, "V induction plane", "l");
    legend.AddEntry(&hw, "W collection plane", "l");
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, 565 selected slices)", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_semantic_pixel_composition(const FixtureData& data, const std::string& out_stem)
{
    constexpr std::size_t n_classes = 16;
    std::array<double, n_classes> sums{};
    int count_events = 0;

    for (const auto& ev : data.events) {
        if (ev.selection_pass == 0 || ev.sem_slice_u.size() != n_classes) continue;
        for (std::size_t k = 0; k < n_classes; ++k) {
            sums[k] += static_cast<double>(ev.sem_slice_u[k]);
        }
        ++count_events;
    }

    TH1D h("h_sem_comp", "", static_cast<int>(n_classes), 0.0, static_cast<double>(n_classes));
    h.SetDirectory(nullptr);
    const auto colors = ThesisStyle::palette();
    ThesisStyle::style_filled_histogram(
        h, colors.antineutrino, 1, 1, TColor::GetColor("#dbeafe"), 1001);

    double max_mean = 1.0;
    for (std::size_t k = 0; k < n_classes; ++k) {
        const double mean = count_events > 0 ? sums[k] / static_cast<double>(count_events) : 0.0;
        h.SetBinContent(static_cast<int>(k + 1), std::max(mean, 1.0e-3));
        max_mean = std::max(max_mean, mean);
        const char* label = (k < data.semantic_labels.size()) ? data.semantic_labels[k].c_str() : "";
        h.GetXaxis()->SetBinLabel(static_cast<int>(k + 1), label);
    }

    TCanvas canvas("c_semantic_comp", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kLabelHeavy1D, -1.0, 0.185);
    canvas.SetLogy(1);

    h.SetStats(false);
    h.SetTitle("");
    h.SetMinimum(0.01);
    h.SetMaximum(max_mean * 3.0);
    h.GetYaxis()->SetTitle("Mean slice U pixels per event");
    h.GetXaxis()->SetLabelSize(0.029);
    h.GetXaxis()->LabelsOption("u");
    h.GetYaxis()->SetTitleOffset(1.10);
    h.Draw("HIST");
    gPad->RedrawAxis();

    draw_header_note("Placeholder (test.root fixture, slice_semantic_active_pixels_u)", 0.115);
    ThesisStyle::save_canvas(canvas, out_stem);
}

void plot_selection_efficiency(const FixtureData& data, const std::string& out_stem)
{
    constexpr int nbins = 25;
    constexpr double xmin = 0.0;
    constexpr double xmax = 5.0;

    TH1D h_total("h_eff_total", "", nbins, xmin, xmax);
    TH1D h_pass("h_eff_pass", "", nbins, xmin, xmax);
    h_total.SetDirectory(nullptr);
    h_pass.SetDirectory(nullptr);

    for (const auto& ev : data.events) {
        if (!std::isfinite(ev.nu_E) || ev.nu_E < xmin || ev.nu_E > xmax) continue;
        h_total.Fill(ev.nu_E);
        if (ev.selection_pass != 0) {
            h_pass.Fill(ev.nu_E);
        }
    }

    TEfficiency eff(h_pass, h_total);
    eff.SetStatisticOption(TEfficiency::kFCP);
    eff.SetConfidenceLevel(0.68);
    std::unique_ptr<TGraphAsymmErrors> g_eff(eff.CreateGraph());

    const auto colors = ThesisStyle::palette();
    ThesisStyle::style_filled_histogram(
        h_total, colors.detector_scale, 1, 1, TColor::GetColor("#e5e7eb"), 1001);
    ThesisStyle::style_filled_histogram(
        h_pass, colors.antineutrino, 1, 1, TColor::GetColor("#bfdbfe"), 1001);

    const double max_counts = std::max(10.0, h_total.GetMaximum() * 1.15);

    TCanvas canvas("c_eff_nu_e", "", 2800, 1575);
    setup_1d_canvas(canvas, ThesisStyle::kSecondaryAxis, 0.155);
    TH2D frame("frame_eff_nu_e", "", 1, xmin, xmax, 1, 0.0, max_counts);
    style_frame(frame, "True neutrino energy E_{#nu} [GeV]", "Events");

    h_total.Draw("HIST SAME");
    h_pass.Draw("HIST SAME");

    constexpr double eff_ymax = 1.05;
    const double scale = max_counts / eff_ymax;
    std::unique_ptr<TGraphAsymmErrors> g_scaled(static_cast<TGraphAsymmErrors*>(g_eff->Clone("g_eff_scaled")));
    for (int i = 0; i < g_scaled->GetN(); ++i) {
        double x = 0.0, y = 0.0;
        g_scaled->GetPoint(i, x, y);
        g_scaled->SetPoint(i, x, y * scale);
        g_scaled->SetPointEYlow(i, g_eff->GetErrorYlow(i) * scale);
        g_scaled->SetPointEYhigh(i, g_eff->GetErrorYhigh(i) * scale);
    }
    g_scaled->SetLineColor(colors.flux_axis);
    g_scaled->SetMarkerColor(colors.flux_axis);
    g_scaled->SetMarkerStyle(kFullCircle);
    g_scaled->SetMarkerSize(1.05);
    g_scaled->SetLineWidth(2);
    g_scaled->Draw("PZ SAME");

    frame.Draw("AXIS SAME");
    gPad->RedrawAxis();

    TGaxis right_axis(xmax, 0.0, xmax, max_counts, 0.0, eff_ymax, 506, "+L");
    ThesisStyle::style_secondary_axis(right_axis, colors.flux_axis, "Selection efficiency");
    right_axis.Draw();

    TLegend legend(0.095, 0.916, 0.865, 0.980);
    ThesisStyle::style_legend(legend, 0.0215);
    legend.SetNColumns(3);
    legend.SetMargin(0.18);
    legend.AddEntry(&h_total, "All fixture events", "f");
    legend.AddEntry(&h_pass, "Selected (selection_pass != 0)", "f");
    legend.AddEntry(g_scaled.get(), "Efficiency (68% CP)", "lep");
    legend.Draw();

    draw_header_note("Placeholder (test.root fixture, unweighted)", 0.095, 0.873);
    ThesisStyle::save_canvas(canvas, out_stem);
}

} // namespace ThesisPlaceholders

void thesis_placeholders(
    const char* input_path = "/ntup/test.root",
    const char* output_dir = "/thesis/figures/generated/placeholders")
{
    ThesisStyle::apply_global_style();

    const std::string out_dir(output_dir ? output_dir : "/thesis/figures/generated/placeholders");
    const ThesisPlaceholders::FixtureData data =
        ThesisPlaceholders::load_fixture(input_path ? input_path : "/ntup/test.root");

    using Event = ThesisPlaceholders::FixtureData::Event;
    auto pass_sel = [](const Event& ev) { return ev.selection_pass != 0; };

    // Real test.root fixture plots
    ThesisPlaceholders::plot_stacked_fixture_variable(
        data, out_dir + "/placeholder-topological-score-categories", "topo",
        "Pandora topological score", "Selected events (CV weight)",
        20, 0.0, 1.0,
        [](const Event& ev) { return ev.topological_score; }, pass_sel);

    ThesisPlaceholders::plot_stacked_fixture_variable(
        data, out_dir + "/placeholder-muon-momentum-categories", "mup",
        "True muon momentum p_{#mu} [GeV/c]", "Selected events (CV weight)",
        24, 0.0, 3.0,
        [](const Event& ev) { return ev.mu_p; },
        [](const Event& ev) { return ev.selection_pass != 0 && ev.mu_p > 0.f; });

    ThesisPlaceholders::plot_stacked_fixture_variable(
        data, out_dir + "/placeholder-pfp-multiplicity-categories", "npfp",
        "Reconstructed Pandora PFP multiplicity", "Selected events (CV weight)",
        12, 0.0, 12.0,
        [](const Event& ev) { return static_cast<double>(ev.num_pfps) + 0.5; }, pass_sel);

    ThesisPlaceholders::plot_cutflow_stages(data, out_dir + "/placeholder-cutflow-stages");
    ThesisPlaceholders::plot_reco_vertex_maps(
        data,
        out_dir + "/placeholder-reco-vertex-xy",
        out_dir + "/placeholder-reco-vertex-xz");
    ThesisPlaceholders::plot_vertex_resolution_xyz(data, out_dir + "/placeholder-vertex-resolution-xyz");
    ThesisPlaceholders::plot_track_shower_scores(data, out_dir + "/placeholder-track-shower-scores");
    ThesisPlaceholders::plot_optical_pe_trigger(data, out_dir + "/placeholder-optical-pe-trigger");
    ThesisPlaceholders::plot_efficiency_2d(data, out_dir + "/placeholder-efficiency-2d-nu-e-mu-p");
    ThesisPlaceholders::plot_kinematics_q2_w_map(data, out_dir + "/placeholder-kinematics-q2-w-map");
    ThesisPlaceholders::plot_interaction_modes(data, out_dir + "/placeholder-interaction-modes");
    ThesisPlaceholders::plot_subrun_pot_distribution(data, out_dir + "/placeholder-subrun-pot-distribution");

    ThesisPlaceholders::plot_active_pixels_planes(data, out_dir + "/placeholder-active-pixels-planes");
    ThesisPlaceholders::plot_semantic_pixel_composition(data, out_dir + "/placeholder-semantic-pixel-composition");
    ThesisPlaceholders::plot_cropped_vs_full_pixels(data, out_dir + "/placeholder-cropped-vs-full-pixels");
    ThesisPlaceholders::plot_semantic_cropped_vs_full(data, out_dir + "/placeholder-semantic-cropped-vs-full-u");
    ThesisPlaceholders::plot_vertex_in_window_efficiency(data, out_dir + "/placeholder-vertex-in-window-efficiency");
    ThesisPlaceholders::plot_selection_efficiency(data, out_dir + "/placeholder-selection-efficiency-nu-energy");

    ThesisPlaceholders::plot_systematics_suite(
        data,
        out_dir + "/placeholder-systematics-envelope-topological-score",
        out_dir + "/placeholder-fractional-covariance-topological-score",
        out_dir + "/placeholder-correlation-matrix-topological-score",
        out_dir + "/placeholder-systematics-family-breakdown");

    // Synthetic ROOT placeholders for absent/empty branches & downstream Collie/training outputs
    ThesisPlaceholders::plot_synthetic_classifier_score(
        out_dir + "/placeholder-classifier-score-distribution",
        "Synthetic placeholder (inf_scores empty on test.root)", 1.0, 42137);
    ThesisPlaceholders::plot_synthetic_classifier_score(
        out_dir + "/placeholder-classifier-score-fhc",
        "Synthetic placeholder (FHC, 10.314e20 POT scale)", 0.46, 42138);
    ThesisPlaceholders::plot_synthetic_classifier_score(
        out_dir + "/placeholder-classifier-score-rhc",
        "Synthetic placeholder (RHC, 11.987e20 POT scale)", 0.54, 42139);

    ThesisPlaceholders::plot_synthetic_profile_scan(out_dir + "/placeholder-profile-likelihood-scan");
    ThesisPlaceholders::plot_synthetic_training_loss(out_dir + "/placeholder-training-loss-curves");
    ThesisPlaceholders::plot_synthetic_roc_curve(out_dir + "/placeholder-classifier-roc-curve");
    ThesisPlaceholders::plot_synthetic_inference_latency(out_dir + "/placeholder-inference-latency-occupancy");
    ThesisPlaceholders::plot_synthetic_nuisance_pulls(out_dir + "/placeholder-nuisance-pulls-constraints");
    ThesisPlaceholders::plot_synthetic_cls_llr(out_dir + "/placeholder-cls-llr-pseudoexperiments");
    ThesisPlaceholders::plot_synthetic_toy_coverage(out_dir + "/placeholder-toy-coverage-bias");
    ThesisPlaceholders::plot_synthetic_event_displays(out_dir);

    std::cout << "thesis_placeholders=ok output_dir=" << out_dir << "\n";
}
