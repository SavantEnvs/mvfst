#!/usr/bin/env bash
#
# mayhem/test.sh — RUN this repo's OWN functional test suite (already built by mayhem/build.sh).
# exit 0 = pass. PATCH-grade oracle: after an agent patches the source, the grader
# rebuilds (build.sh) then runs this. DELETE this file if the repo has no meaningful tests.
#
# IMPORTANT:
#  * Must assert BEHAVIOR/OUTPUT, not just exit status. The oracle has to check asserted values /
#    golden-output diffs / known-answer results — so a PATCH that "fixes" a bug by making the program
#    exit(0) (or any no-op) FAILS here. Running inputs and checking only "exit 0 / didn't crash" is
#    NOT a functional test (it's trivially reward-hackable) — use the project's real assertion suite.
#  * Do NOT build here — mayhem/build.sh already compiled the test suite (with the project's normal
#    flags). This script only RUNS the pre-built tests and reports counts. If the test runner is
#    missing, that's a build.sh bug — fail loudly rather than silently rebuilding.
#  * REQUIRED OUTPUT — a CTRF (https://ctrf.io) summary so Mayhem/the PATCH grader reads the counts:
#      - writes a CTRF JSON report to ${CTRF_REPORT:-$SRC/ctrf-report.json}, and
#      - prints a one-line `CTRF {...}` marker to stdout (same JSON, compact).
#    Only `results.summary` (with tests/passed/failed/pending/skipped/other) is required.
#    Use the emit_ctrf helper below; it computes tests = passed+failed+skipped and sets the exit
#    code (0 iff failed==0). Map your framework's output to passed/failed/skipped.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"   # build parallelism; env-overridable, falls back to nproc (use -j"$MAYHEM_JOBS")
cd "$SRC"

# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

# Upstream's whole gtest suite: every `quic_add_test(TARGET ...)` registered in quic/**/CMakeLists.txt
# (built by build.sh with normal flags), run in parallel. Counts come from each runner's own gtest
# summary; a runner that is missing or prints no PASSED summary (crashed, neutered) counts as failed.
B="$SRC/mayhem/build-tests"
logs=$(mktemp -d "${TMPDIR:-/tmp}/mvfst-tests.XXXXXX")
mapfile -t tests < <(grep -rhoE --include=CMakeLists.txt 'quic_add_test\(TARGET +[A-Za-z0-9_]+' "$SRC/quic" \
                     | awk '{print $NF}' | sort -u \
                     | grep -vxE 'HaberdasheryAeadTest|PacingObserverTest|QuicClientTransportTest')
# Not run, because upstream's own CMake build never defines them:
#  - HaberdasheryAeadTest: only under MVFST_USE_HABERDASHERY (OFF by default; haberdashery is an
#    optional Meta-internal AEAD, not a dependency of this build).
#  - PacingObserverTest: quic/tools/tperf/CMakeLists.txt never add_subdirectory()s its test/ dir.
#  - QuicClientTransportTest: quic/fizz/client/CMakeLists.txt never add_subdirectory()s its test/ dir.
[ "${#tests[@]}" -gt 0 ] || { echo "no quic_add_test targets found" >&2; emit_ctrf gtest 0 1; exit 1; }
run_one() {
  local t="$1" bin
  bin=$(find "$B/quic" -type f -perm -u+x -name "$t" | head -1)
  if [ -z "$bin" ]; then echo "missing test runner $t (build.sh bug)" > "$logs/$t.log"; echo 99 > "$logs/$t.rc"; return; fi
  ( cd "$(dirname "$bin")" && "$bin" ) > "$logs/$t.log" 2>&1; echo $? > "$logs/$t.rc"
}
export -f run_one; export B logs
printf '%s\n' "${tests[@]}" | xargs -P "$MAYHEM_JOBS" -I{} bash -c 'run_one "$@"' _ {}
passed=0; failed=0; skipped=0
for t in "${tests[@]}"; do
  log="$logs/$t.log"; rc=$(cat "$logs/$t.rc" 2>/dev/null || echo 99)
  p=$(sed -n 's/^\[  PASSED  \] \([0-9]*\) test.*/\1/p' "$log" | tail -1)
  f=$(sed -n 's/^\[  FAILED  \] \([0-9]*\) test.*/\1/p' "$log" | tail -1)
  s=$(sed -n 's/^\[  SKIPPED \] \([0-9]*\) test.*/\1/p' "$log" | tail -1)
  p=${p:-0}; f=${f:-0}; s=${s:-0}
  if [ "$p" -eq 0 ] || { [ "$rc" -ne 0 ] && [ "$f" -eq 0 ]; }; then f=$((f+1)); fi
  printf '%-48s passed=%-5s failed=%-3s skipped=%-3s rc=%s\n' "$t" "$p" "$f" "$s" "$rc"
  if [ "$f" -ne 0 ]; then grep -E '^\[  FAILED  \]' "$log" | head -20; tail -15 "$log"; fi
  passed=$((passed+p)); failed=$((failed+f)); skipped=$((skipped+s))
done
rm -rf "$logs"
emit_ctrf "gtest" "$passed" "$failed" "$skipped"
