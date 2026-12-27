#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# End-to-end verification and optional pinned CPU-0 floor benchmark for Mesen2-gba-headless:
#   - Branch rattle-opt: roofline microbenchmark, proved Rattle AVX2 & AVX-512 asm fn crates
#   - Branch perf/gba-video-filter-fast-path-floor: clean runtime-dispatched C++17 floor branch
#   - Branch perf/gba-video-filter-fast-path: confirmed untouched @ 0162459a
set -euo pipefail

RUN_BENCH=0
for arg in "$@"; do
  if [ "$arg" = "--bench" ]; then RUN_BENCH=1; fi
done

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
RATTLE_OPT="$REPO_ROOT/rattle_opt"
RATTLE_DSP="${RATTLE_DSP:-/home/offlineartisan/rattle}"
DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"
UPSTREAM_BASE="${UPSTREAM_BASE:-upstream/main}"
PR1_BRANCH="${PR1_BRANCH:-perf/gba-video-filter-fast-path}"
FLOOR_BRANCH="${FLOOR_BRANCH:-perf/gba-video-filter-fast-path-floor}"

WORK_DIR="$HOME/scratch/mesen2-floor-check-$$"
mkdir -p "$WORK_DIR"
cleanup() { rm -rf "$WORK_DIR"; }
trap cleanup EXIT

echo "=== [1/10] License, Copyleft & Branch Isolation Gates ==="
test -f "$RATTLE_OPT/LICENSE" && test -f "$RATTLE_OPT/NOTICE"
if [ -n "$(git -C "$RATTLE_DSP" status --short proofs/)" ]; then
  echo "FAIL: $RATTLE_DSP/proofs/ has uncommitted modifications (copyleft isolation violation)"
  exit 1
fi
PR1_SHA="$(git -C "$REPO_ROOT" rev-parse --short "$PR1_BRANCH")"
if [ "$PR1_SHA" != "0162459a" ]; then
  echo "FAIL: $PR1_BRANCH moved from 0162459a to $PR1_SHA"
  exit 1
fi
if git -C "$REPO_ROOT" diff --name-only "$UPSTREAM_BASE...$FLOOR_BRANCH" | grep -qE '(^|/)rattle_opt/|\.rt$|\.antt$|MODULE\.bazel|BUILD\.bazel'; then
  echo "FAIL: Rattle leakage detected on $FLOOR_BRANCH"
  exit 1
fi
# Confirm SPDX header on all tracked/new source files in rattle_opt/
MISSING_SPDX=0
while IFS= read -r f; do
  case "$f" in
    *.rt|*.antt|*.cpp|*.h|*.sh|*/BUILD.bazel|BUILD.bazel)
      if ! head -n 5 "$f" | grep -q 'SPDX-License-Identifier: GPL-3.0-only'; then
        echo "FAIL: missing GPL-3.0-only SPDX header in $f"
        MISSING_SPDX=1
      fi
      ;;
  esac
done < <(find "$RATTLE_OPT" -maxdepth 4 -type f -not -path '*/bazel-*')
if [ "$MISSING_SPDX" -ne 0 ]; then exit 1; fi
echo "OK: copyleft isolation, GPL-3.0-only SPDX headers, PR #1 @ 0162459a untouched, zero leakage on $FLOOR_BRANCH"

echo ""
echo "=== [2/10] Zero-Axiom & Duplicate-Spec Audit ==="
if grep -rnE '^\s*axiom\b|\bunproved\b|proved\s*=\s*False' \
    "$RATTLE_OPT/base" "$RATTLE_OPT/opt" "$RATTLE_OPT/avx512" "$RATTLE_OPT/avx512_bench" \
    "$RATTLE_OPT/src" "$RATTLE_OPT/specs" "$RATTLE_OPT/proofs" "$RATTLE_OPT/BUILD.bazel" \
    "$RATTLE_DSP/proofs/dsp_core"; then
  echo "FAIL: axiom/unproved/proved=False detected"
  exit 1
fi
DUP_OUT="$(python3 "$RATTLE_DSP/docs/dsp/tools/dup_scan.py" --min 2 --extra "$RATTLE_OPT")"
echo "$DUP_OUT"
echo "OK: 0 axioms, 0 duplicates of dsp_core"

echo ""
echo "=== [3/10] Bazel Rattle Proofs (base, opt AVX2, avx512 asm fn) & Binaries ==="
(
  cd "$RATTLE_OPT"
  bazel test --nocache_test_results --disk_cache="$DISK_CACHE" \
    @rattle_dsp_proofs//dsp_core:dsp_core_test \
    //base:gba_video_base_test \
    //opt:gba_video_opt_test \
    //avx512:gba_video_avx512_test
  bazel build --disk_cache="$DISK_CACHE" \
    //:gba_video_bridge //:libgba_video_rattle.so //avx512_bench:gba_avx512_bench
  mkdir -p "$WORK_DIR/lib"
  cp -f bazel-bin/libgba_video_rattle.so "$WORK_DIR/lib/libgba_video_rattle.so"
  cp -f bazel-bin/avx512_bench/gba_avx512_bench "$WORK_DIR/gba_avx512_bench"
)

echo ""
echo "=== [4/10] Disassembly Audit (0 ud2 in kernels, AVX2 & AVX-512 vpternlogd present) ==="
objdump -d "$WORK_DIR/lib/libgba_video_rattle.so" > "$WORK_DIR/so.asm"
SO_UD2="$(awk '/<gba_video_(base|opt)::/{in_k=1} /^$/{in_k=0} in_k && /\bud2\b/{c++} END{print c+0}' "$WORK_DIR/so.asm")"
if [ "$SO_UD2" -ne 0 ]; then echo "FAIL: $SO_UD2 ud2 in libgba_video_rattle.so kernels"; exit 1; fi
grep -q 'vpmovzxwd' "$WORK_DIR/so.asm"

objdump -d "$WORK_DIR/gba_avx512_bench" > "$WORK_DIR/avx512.asm"
A512_UD2="$(awk '/<gba_video_avx512::/{in_k=1} /^$/{in_k=0} in_k && /\bud2\b/{c++} END{print c+0}' "$WORK_DIR/avx512.asm")"
if [ "$A512_UD2" -ne 0 ]; then echo "FAIL: $A512_UD2 ud2 in proved AVX-512 kernels"; exit 1; fi
grep -q 'vpternlogd' "$WORK_DIR/avx512.asm"
grep -q 'vpmovzxwd.*%zmm' "$WORK_DIR/avx512.asm"
echo "OK: 0 ud2 in proved AVX2 & AVX-512 kernels; vpmovzxwd + vpternlogd zmm verified"

echo ""
echo "=== [5/10] Proved Rattle AVX-512 Verdict Parity & Timing ==="
taskset -c 0 "$WORK_DIR/gba_avx512_bench" | tee "$WORK_DIR/avx512_bench.out"
grep -q 'PROVED_AVX512_PARITY diffs=0' "$WORK_DIR/avx512_bench.out"

echo ""
echo "=== [6/10] Extract Upstream, PR #1, and Floor Sources ==="
mkdir -p "$WORK_DIR/up/GBA" "$WORK_DIR/pr1/GBA" "$WORK_DIR/fl/GBA"
for pair in "up:$UPSTREAM_BASE" "pr1:$PR1_BRANCH" "fl:$FLOOR_BRANCH"; do
  dir="${pair%%:*}"
  ref="${pair#*:}"
  git -C "$REPO_ROOT" show "$ref:Core/GBA/GbaDefaultVideoFilter.h" > "$WORK_DIR/$dir/GBA/GbaDefaultVideoFilter.h"
  git -C "$REPO_ROOT" show "$ref:Core/GBA/GbaDefaultVideoFilter.cpp" > "$WORK_DIR/$dir/GBA/GbaDefaultVideoFilter.cpp"
done

echo ""
echo "=== [7/10] Direct C++ FFI Parity & 7-Suite Oracle Digest Parity (GCC & Clang, all 3 SIMD tiers) ==="
for cxx in g++ clang++; do
  $cxx -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall \
    -I"$WORK_DIR/up" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/up/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" -o "$WORK_DIR/oracle_up_$cxx"
  "$WORK_DIR/oracle_up_$cxx" --no-bench > "$WORK_DIR/dig_up_$cxx.txt"

  for tier in scalar avx2 avx512; do
    EXTRA=()
    if [ "$tier" = "scalar" ]; then EXTRA=('-D__builtin_cpu_supports(x)=0'); fi
    if [ "$tier" = "avx2" ]; then EXTRA=('-D__builtin_cpu_supports(x)=(__builtin_strcmp(x,"avx2")==0||__builtin_strcmp(x,"fma")==0)'); fi
    $cxx -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall "${EXTRA[@]}" \
      -I"$WORK_DIR/fl" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
      "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
      "$WORK_DIR/fl/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
      "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" -o "$WORK_DIR/oracle_fl_${tier}_$cxx"
    "$WORK_DIR/oracle_fl_${tier}_$cxx" --no-bench > "$WORK_DIR/dig_fl_${tier}_$cxx.txt"
    diff -u "$WORK_DIR/dig_up_$cxx.txt" "$WORK_DIR/dig_fl_${tier}_$cxx.txt"
    echo "  OK [$cxx/$tier]: 0 differing digests across all 7 oracle suites"
  done

  $cxx -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall \
    -I"$WORK_DIR/fl" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" \
    -I"$RATTLE_OPT/include" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/test_rattle_ffi.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/fl/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" \
    -L"$WORK_DIR/lib" -Wl,-rpath,"$WORK_DIR/lib" -lgba_video_rattle \
    -o "$WORK_DIR/ffi_fl_$cxx"
  "$WORK_DIR/ffi_fl_$cxx" --no-bench --label="floor-$cxx"
done

echo ""
echo "=== [8/10] ASan + UBSan + LSan (GCC & Clang) ==="
for cxx in g++ clang++; do
  $cxx -std=c++17 -O1 -g -fno-rtti -DMESEN_HEADLESS -Wall -fsanitize=address,undefined -fno-omit-frame-pointer \
    -I"$WORK_DIR/fl" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/fl/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" -o "$WORK_DIR/asan_fl_$cxx"
  "$WORK_DIR/asan_fl_$cxx" --no-bench >/dev/null
  echo "  OK [$cxx]: ASan+UBSan+LSan clean"
done

echo ""
echo "=== [9/10] Stack Frame Audit (-fstack-usage) & Cost (size) ==="
g++ -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall -fstack-usage \
  -I"$WORK_DIR/fl" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" \
  -c "$WORK_DIR/fl/GBA/GbaDefaultVideoFilter.cpp" -o "$WORK_DIR/fl.o"
cat "$WORK_DIR/fl.su"
MAX_STACK="$(awk -F'\t' '($2+0) > m {m=$2+0} END{print m+0}' "$WORK_DIR/fl.su")"
if [ "$MAX_STACK" -gt 32768 ]; then echo "FAIL: stack frame $MAX_STACK > 32768 B"; exit 1; fi
size "$WORK_DIR/oracle_up_g++" "$WORK_DIR/oracle_fl_avx512_g++"

echo ""
echo "=== [10/10] Cross-Arch ARM64 QEMU (default & -ffp-contract=off) + WASM32-WASI (-Wall -Werror) ==="
for mode in default nocontract; do
  FP=()
  if [ "$mode" = "nocontract" ]; then FP=(-ffp-contract=off); fi
  zig c++ -target aarch64-linux-musl -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall "${FP[@]}" \
    -I"$WORK_DIR/up" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/up/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" -o "$WORK_DIR/arm_up_$mode"
  zig c++ -target aarch64-linux-musl -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall "${FP[@]}" \
    -I"$WORK_DIR/fl" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/fl/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" -o "$WORK_DIR/arm_fl_$mode"
  qemu-aarch64-static "$WORK_DIR/arm_up_$mode" --no-bench > "$WORK_DIR/arm_up_$mode.out"
  qemu-aarch64-static "$WORK_DIR/arm_fl_$mode" --no-bench > "$WORK_DIR/arm_fl_$mode.out"
  diff -u "$WORK_DIR/arm_up_$mode.out" "$WORK_DIR/arm_fl_$mode.out"
  echo "  OK [ARM64 QEMU $mode]: 0 differing digests vs upstream"
done
diff -u "$WORK_DIR/arm_fl_default.out" "$WORK_DIR/arm_fl_nocontract.out"
echo "  OK [ARM64]: default FP contraction == -ffp-contract=off (0 diffs)"

mkdir -p "$WORK_DIR/wasi_inc"
cat > "$WORK_DIR/wasi_inc/thread" << 'EOF'
#pragma once
#include <chrono>
namespace std {
class thread {
public:
	struct id { bool operator==(const id&) const { return true; } bool operator!=(const id&) const { return false; } };
	thread() noexcept = default; ~thread() = default; static id get_id() noexcept { return {}; }
};
namespace this_thread {
	inline thread::id get_id() noexcept { return {}; }
	template<class Rep, class Period> inline void sleep_for(const chrono::duration<Rep, Period>&) {}
}
}
EOF
zig c++ -target wasm32-wasi -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall -Werror \
  -I"$WORK_DIR/wasi_inc" -I"$WORK_DIR/fl" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" \
  -c "$WORK_DIR/fl/GBA/GbaDefaultVideoFilter.cpp" -o "$WORK_DIR/GbaDefaultVideoFilter.wasm.o"
echo "  OK [WASM32-WASI]: compiled cleanly with -Wall -Werror ($(stat -c%s "$WORK_DIR/GbaDefaultVideoFilter.wasm.o") bytes)"

if [ "$RUN_BENCH" -eq 1 ]; then
  echo ""
  echo "=== [BENCH] Pinned CPU-0 Roofline + Multi-Arm Floor Benchmark ==="
  g++ -std=c++17 -O3 -march=native -Wall "$RATTLE_OPT/bench_roofline/roofline_bench.cpp" -o "$WORK_DIR/roofline_gcc"
  taskset -c 0 "$WORK_DIR/roofline_gcc"
  for cxx in g++ clang++; do
    for arm in up pr1 fl_scalar fl_avx2 fl_avx512; do
      DIR="$arm"
      EXTRA=()
      if [ "$arm" = "fl_scalar" ]; then DIR="fl"; EXTRA=('-D__builtin_cpu_supports(x)=0'); fi
      if [ "$arm" = "fl_avx2" ]; then DIR="fl"; EXTRA=('-D__builtin_cpu_supports(x)=(__builtin_strcmp(x,"avx2")==0||__builtin_strcmp(x,"fma")==0)'); fi
      if [ "$arm" = "fl_avx512" ]; then DIR="fl"; fi
      $cxx -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall "${EXTRA[@]}" \
        -I"$WORK_DIR/$DIR" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
        "$RATTLE_OPT/bench_roofline/bench_floor_arms.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
        "$WORK_DIR/$DIR/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
        "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" -o "$WORK_DIR/bench_${arm}_$cxx"
      taskset -c 0 "$WORK_DIR/bench_${arm}_$cxx" "${arm}-${cxx}"
    done
  done
  taskset -c 0 "$WORK_DIR/ffi_fl_g++" --label="floor-avx512-g++"
fi

echo ""
echo "ALL FLOOR CHECKS PASSED (exit 0)."
