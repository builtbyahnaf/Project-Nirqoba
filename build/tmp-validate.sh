#!/usr/bin/env bash
# Final validation for the 0.621-beta round: unit tests, full integration suites
# (including memory-model), and the two configuration-parity scripts.
set -u
cd "$(dirname "$0")/.." || exit 1
LOGS=build/logs
mkdir -p "$LOGS"

run() {
  local name="$1"; shift
  "$@" > "$LOGS/$name.log" 2>&1
  local code=$?
  echo "$name exit=$code"
  return 0
}

run unit_release build/msvc-release/tests/nirqoba_unit_tests.exe
run unit_dev     build/msvc-dev/tests/nirqoba_unit_tests.exe
run integration_release_final python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --configuration Release
run integration_dev_final     python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe     --configuration Dev
run parity_checks             python scripts/check_runtime_check_parity.py
run equivalence_release       python scripts/compare_configuration_equivalence.py --compiler build/msvc-release/bin/nirqoba.exe
run equivalence_dev           python scripts/compare_configuration_equivalence.py --compiler build/msvc-dev/bin/nirqoba.exe

for f in unit_release unit_dev integration_release_final integration_dev_final parity_checks equivalence_release equivalence_dev; do
  echo "--- $f"
  tail -3 "$LOGS/$f.log"
done
