# ntup

<p align="center">
  <img src="https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white" alt="C++17" />
  <img src="https://img.shields.io/badge/Stack-ROOT%20%7C%20SQLite3%20%7C%20Eigen3-0284c7" alt="ROOT | SQLite3 | Eigen3" />
  <img src="https://img.shields.io/badge/Targets-IO%20%7C%20Ana%20%7C%20Syst%20%7C%20Plot-16a34a" alt="IO | Ana | Syst | Plot" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-lightgrey" alt="License: MIT" /></a>
</p>

**Persistent ROOT Analysis Pipeline, Two-Lane Systematics Cache, and C++17 / CMake Library Suite — Explicit Data Flow from File Lists to Covariance & Fit Inputs.**

ntup turns upstream neutrino ntuple shards into a small, explicit ladder of persistent ROOT surfaces—`SampleIO -> DatasetIO -> EventListIO -> DistributionIO`—with SQLite-backed run-database POT normalization, NuMI/BNB sample provenance, and flat C++17 libraries so downstream plotting, SBNFit-style covariance exports (`mk_cov`), and optional native Collie channel files (`mk_collie`) stay decoupled from raw input trees and fit execution.

---

## Architecture & Module Boundaries

1. **Persistence Layer (`io/` — `amarantin::IO`):**
   Persistence-only ROOT I/O defining the on-disk contract without analysis or systematic policy: `ShardIO` (per-shard subrun, entry, and POT scans), `SampleIO` (logical-sample identity, shard provenance, and explicit SQLite run-DB normalization policy), `DatasetIO` (scoped collection of keyed logical samples plus embedded `run_subrun_normalisation`), `EventListIO` (selected event/subrun trees with `__w_norm__`, `__w_cv__`, `__w__`, `__w2__`, and persisted category/signal branches), and `DistributionIO` (cached fine-binned spectra, `sumw2`, detector shifts, optional `genie_knobs`, and multisim payloads).
2. **Build-Time Analysis & Systematics (`ana/` — `amarantin::Ana`, `syst/` — `amarantin::Syst`):**
   `ana::build_event_list(...)` validates branch-name and type consistency across input files and translates `DatasetIO` into `EventListIO` using `ana::SignalDefinition` (measurement truth contract and sample-selection rules), `ana::SampleDef`, and `cuts::` presets, while `snapshot::sample(...)` / `snapshot::merged(...)` export flat trees for training or inspection. `syst::build_systematics_cache(...)` and `syst::evaluate(...)` build a two-lane uncertainty cache—detector-variation samples (`--detvars`) plus nominal-sample reweighting (`--genie`, `--genie-knobs`, `--flux` preferring `weightsPPFX` with fallback to `weightsFlux`, and `--reint`) with optional retained universes and eigenmode compression.
3. **Rendering, CLI Orchestration & Downstream Handoff (`plot/` — `amarantin::Plot`, `app/`, `tools/`):**
   `plot/` is rendering-only (`plot_utils::Plotter`, `StackedHist`, `UnstackedHist`, `EfficiencyPlot`, `EventDisplay`, and `EventListPlotting`). `app/` provides thin CLI executables (`mk_sample`, `mk_dataset`, `mk_eventlist`, `mk_dist`, `mk_cov`, and optional `mk_collie` when configured with `-DAMARANTIN_BUILD_COLLIE_EXPORT=ON`). External fits run out-of-repo (e.g., `~/programs/collie`); `samples-dag.mk` and `tools/` (`mklist.sh`, `render-sample-catalog.sh`, `run-macro`) stay lightweight make/shell glue.

---

## Quickstart

### 1. Build Libraries, CLI Tools & Checks

```bash
# Configure and build C++17 libraries (IO, Ana, Syst, Plot) and CLI tools
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel

# Run post-build checks (includes the test.root pipeline smoke when present)
cmake --build build --target check
```

Or build inside the portable development container (on Fermilab GPVMs, run `source ./.container.sh && source ./.setup.sh` first):

```bash
docker build -t amarantin-dev .
docker run --rm -it -v "$PWD":/work -w /work amarantin-dev bash
```

To also build the optional native Collie exporter `mk_collie`, pass `-DAMARANTIN_BUILD_COLLIE_EXPORT=ON -DCMAKE_PREFIX_PATH="$HOME/programs/collie/install"`.

### 2. Run the Pipeline & Inspect Outputs

```bash
# 1. Render catalog TSVs into sample manifests, defs, and build logical SampleIO + DatasetIO roots
bash tools/render-sample-catalog.sh
make -f samples-dag.mk DATASETS_FILE=cards/generated/datasets.mk samples
make -f samples-dag.mk DATASETS_FILE=cards/generated/datasets.mk datasets

# 2. Build a selected EventListIO container with embedded normalization & CV weights
build/bin/mk_eventlist \
  --event-tree EventSelectionFilter \
  --subrun-tree SubRun \
  --selection "selected != 0" \
  build/eventlists/run1_fhc.root \
  build/datasets/run1_fhc.root

# 3. Cache a fine-binned observable with detector + reweighting systematics
build/bin/mk_dist \
  --selection "__pass_muon__" \
  --detvars beam-sce,beam-wiremodx \
  --fine-nbins 400 \
  --genie --genie-knobs --flux --reint --retain-universes \
  build/dists/run1_fhc.root \
  build/eventlists/run1_fhc.root \
  beam topological_score 50 0 1

# 4. Export SBNFit-style fractional/absolute covariance (add --manifest <file> for stacked exports)
build/bin/mk_cov \
  --matrix-name frac_covariance \
  build/dists/run1_fhc.root \
  beam \
  build/exports/beam.frac_cov.root

# 5. Inspect persisted surfaces via ROOT macros
bash tools/run-macro inspect_weights build/eventlists/run1_fhc.root beam
bash tools/run-macro inspect_systematics build/dists/run1_fhc.root beam
bash tools/run-macro inspect_covariance build/exports/beam.frac_cov.root
```

### 3. Downstream CMake Integration

```cmake
find_package(amarantin CONFIG REQUIRED)

target_link_libraries(your_target PRIVATE
  amarantin::IO    # or amarantin::Ana, amarantin::Syst, amarantin::Plot
)
```

---

## Documentation

- Architecture & invariants: [DESIGN.md](DESIGN.md) · [INVARIANTS.md](INVARIANTS.md) · [docs/repo-internals.puml](docs/repo-internals.puml)
- Guides & references: [COMMANDS](COMMANDS) · [INSTALL](INSTALL) · [USAGE](USAGE)
- Module notes: [io/README](io/README) · [ana/README](ana/README) · [syst/README](syst/README) · [plot/README](plot/README) · [cards/README](cards/README)
