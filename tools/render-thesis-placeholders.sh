#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root_dir="$(cd "${script_dir}/.." && pwd)"
thesis_dir="${THESIS_DIR:-$(cd "${root_dir}/../thesis" && pwd)}"
input_root="${1:-${root_dir}/test.root}"
output_dir="${2:-${thesis_dir}/figures/generated/placeholders}"

image="${ROOT_IMAGE:-rootproject/root:6.30.02-conda}"
platform="${ROOT_PLATFORM:-linux/arm64}"

if [[ ! -f "${input_root}" ]]; then
  printf 'missing input ROOT file: %s\n' "${input_root}" >&2
  exit 1
fi
if [[ ! -f "${thesis_dir}/macros/thesis_style.C" ]]; then
  printf 'missing thesis style macro: %s/macros/thesis_style.C\n' "${thesis_dir}" >&2
  exit 1
fi

case "${input_root}" in
  "${root_dir}"/*)
    container_input="/ntup/${input_root#"${root_dir}"/}"
    ;;
  *)
    printf 'input ROOT file must live inside %s: %s\n' "${root_dir}" "${input_root}" >&2
    exit 1
    ;;
esac

case "${output_dir}" in
  "${thesis_dir}"/*)
    container_output="/thesis/${output_dir#"${thesis_dir}"/}"
    ;;
  *)
    printf 'output directory must live inside %s: %s\n' "${thesis_dir}" "${output_dir}" >&2
    exit 1
    ;;
esac

if ! command -v docker >/dev/null 2>&1; then
  printf 'docker is required to run ROOT\n' >&2
  exit 127
fi
if ! docker info >/dev/null 2>&1; then
  printf 'docker daemon is not reachable\n' >&2
  exit 3
fi
if ! docker image inspect "${image}" >/dev/null 2>&1; then
  printf 'missing local ROOT Docker image: %s\n' "${image}" >&2
  exit 3
fi

mkdir -p "${output_dir}"

docker run --rm \
  --platform "${platform}" \
  -v "${root_dir}:/ntup:ro" \
  -v "${thesis_dir}:/thesis" \
  -w /thesis \
  "${image}" \
  root -l -b -q "/ntup/macro/thesis_placeholders.C(\"${container_input}\",\"${container_output}\")"

expected_stems=(
  "placeholder-topological-score-categories"
  "placeholder-muon-momentum-categories"
  "placeholder-pfp-multiplicity-categories"
  "placeholder-cutflow-stages"
  "placeholder-reco-vertex-xy"
  "placeholder-reco-vertex-xz"
  "placeholder-vertex-resolution-xyz"
  "placeholder-track-shower-scores"
  "placeholder-optical-pe-trigger"
  "placeholder-efficiency-2d-nu-e-mu-p"
  "placeholder-kinematics-q2-w-map"
  "placeholder-interaction-modes"
  "placeholder-subrun-pot-distribution"
  "placeholder-active-pixels-planes"
  "placeholder-semantic-pixel-composition"
  "placeholder-cropped-vs-full-pixels"
  "placeholder-semantic-cropped-vs-full-u"
  "placeholder-vertex-in-window-efficiency"
  "placeholder-selection-efficiency-nu-energy"
  "placeholder-systematics-envelope-topological-score"
  "placeholder-fractional-covariance-topological-score"
  "placeholder-correlation-matrix-topological-score"
  "placeholder-systematics-family-breakdown"
  "placeholder-classifier-score-distribution"
  "placeholder-classifier-score-fhc"
  "placeholder-classifier-score-rhc"
  "placeholder-profile-likelihood-scan"
  "placeholder-training-loss-curves"
  "placeholder-classifier-roc-curve"
  "placeholder-inference-latency-occupancy"
  "placeholder-nuisance-pulls-constraints"
  "placeholder-cls-llr-pseudoexperiments"
  "placeholder-toy-coverage-bias"
  "placeholder-event-display-detector-u"
  "placeholder-event-display-detector-v"
  "placeholder-event-display-detector-w"
  "placeholder-event-display-semantic-u"
  "placeholder-event-display-semantic-v"
  "placeholder-event-display-semantic-w"
)

for stem in "${expected_stems[@]}"; do
  for ext in pdf png; do
    if [[ ! -s "${output_dir}/${stem}.${ext}" ]]; then
      printf 'missing or empty placeholder plot: %s/%s.%s\n' "${output_dir}" "${stem}" "${ext}" >&2
      exit 1
    fi
  done
done

printf 'rendered %d placeholder plot pairs into %s\n' "${#expected_stems[@]}" "${output_dir}"
