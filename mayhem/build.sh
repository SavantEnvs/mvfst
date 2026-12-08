#!/usr/bin/env bash
# mayhem/build.sh — build mvfst's fuzz harnesses (sanitized) and a slice of its gtest suite (normal
# flags). folly/fizz/fmt/fast_float are prebuilt by mayhem/Dockerfile under /opt/toolchains/deps
# ($MVFST_DEPS_PREFIX); everything else is apt. Re-runnable and offline.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${MVFST_DEPS_PREFIX:?set by mayhem/Dockerfile}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
OUT="$SRC/mayhem/out"
mkdir -p "$OUT"

# 1+2) mvfst + harnesses, instrumented: ASan/UBSan (halting) + SanCov on all mvfst code, DWARF 3.
#      -O1 WITHOUT -DNDEBUG, so MVDCHECK/DCHECK asserts stay live on the fuzzed paths.
FUZZ_FLAGS="$SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS"
cmake -G Ninja -S "$SRC/mayhem/fuzz" -B "$SRC/mayhem/build-fuzz" \
  -DCMAKE_BUILD_TYPE=Mayhem \
  -DCMAKE_C_FLAGS_MAYHEM="-O1" -DCMAKE_CXX_FLAGS_MAYHEM="-O1" \
  -DCMAKE_C_FLAGS="$FUZZ_FLAGS" -DCMAKE_CXX_FLAGS="$FUZZ_FLAGS" \
  -DCMAKE_PREFIX_PATH="$MVFST_DEPS_PREFIX" \
  -DBUILD_SHARED_LIBS=OFF \
  -DLIB_FUZZING_ENGINE="$LIB_FUZZING_ENGINE" \
  -DSTANDALONE_FUZZ_MAIN="$STANDALONE_FUZZ_MAIN" \
  -DMAYHEM_LSAN_OFF="$SRC/mayhem/lsan_off.cc"   # __lsan_is_turned_off(), linked into every fuzz + standalone binary
HARNESSES="fuzz_decode_frames fuzz_read_codec fuzz_transport_knobs fuzz_app_token fuzz_transport_params fuzz_server_transport fuzz_client_transport fuzz_server_worker"
targets=""
for h in $HARNESSES; do targets="$targets $h $h-standalone"; done
cmake --build "$SRC/mayhem/build-fuzz" -j"$MAYHEM_JOBS" --target $targets
for h in $HARNESSES; do
  install -m 755 "$SRC/mayhem/build-fuzz/$h" "$SRC/mayhem/build-fuzz/$h-standalone" "$OUT/"
done

# 3) upstream's whole gtest suite (every quic_add_test target, as upstream CI's getdeps test runs),
#    NORMAL flags (Release: upstream's optimisation and NDEBUG, without debug info, to keep the
#    ~50 static test binaries small).
cmake -G Ninja -S "$SRC" -B "$SRC/mayhem/build-tests" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS" \
  -DCMAKE_PREFIX_PATH="$MVFST_DEPS_PREFIX" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTS=ON
cmake --build "$SRC/mayhem/build-tests" -j"$MAYHEM_JOBS"
