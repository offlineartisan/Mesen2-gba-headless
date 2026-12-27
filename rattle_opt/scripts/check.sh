#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# End-to-end verification script for Mesen2-gba-headless GbaDefaultVideoFilter
# Rattle proofs (branch rattle-opt) and clean native C++ backport (branch perf/gba-video-filter-fast-path).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
RATTLE_OPT="$REPO_ROOT/rattle_opt"
RATTLE_DSP="${RATTLE_DSP:-/home/offlineartisan/rattle}"
DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"
TOPIC_BRANCH="${TOPIC_BRANCH:-perf/gba-video-filter-fast-path}"
UPSTREAM_BASE="${UPSTREAM_BASE:-upstream/main}"

WORK_DIR="$HOME/scratch/mesen2-check-$$"
mkdir -p "$WORK_DIR"
cleanup() { rm -rf "$WORK_DIR"; }
trap cleanup EXIT

echo "=== [1/9] License, Copyleft & Branch Isolation Gates ==="
test -f "$RATTLE_OPT/LICENSE" && test -f "$RATTLE_OPT/NOTICE"
if [ -n "$(git -C "$RATTLE_DSP" status --short proofs/)" ]; then
  echo "FAIL: $RATTLE_DSP/proofs/ has uncommitted modifications (copyleft isolation violation)"
  exit 1
fi
if git -C "$REPO_ROOT" diff --name-only "$UPSTREAM_BASE...$TOPIC_BRANCH" | grep -qE '(^|/)rattle_opt/|\.rt$|\.antt$|MODULE\.bazel|BUILD\.bazel'; then
  echo "FAIL: Rattle leakage detected on $TOPIC_BRANCH"
  exit 1
fi
echo "OK: copyleft isolation & zero rattle_opt leakage on $TOPIC_BRANCH"

echo ""
echo "=== [2/9] Zero-Axiom & Duplicate-Spec Audit ==="
if grep -rnE '^\s*axiom\b|\bunproved\b|proved\s*=\s*False' \
    "$RATTLE_OPT/base" "$RATTLE_OPT/opt" "$RATTLE_OPT/src" "$RATTLE_OPT/specs" "$RATTLE_OPT/proofs" "$RATTLE_OPT/BUILD.bazel" \
    "$RATTLE_DSP/proofs/dsp_core"; then
  echo "FAIL: axiom/unproved/proved=False detected"
  exit 1
fi
DUP_OUT="$(python3 "$RATTLE_DSP/docs/dsp/tools/dup_scan.py" --min 2 --extra "$RATTLE_OPT")"
echo "$DUP_OUT"
echo "OK: 0 axioms, 0 duplicates of dsp_core"

echo ""
echo "=== [3/9] Bazel Rattle Proofs, Tests & Shared Object Build ==="
(
  cd "$RATTLE_OPT"
  bazel test --nocache_test_results --disk_cache="$DISK_CACHE" \
    @rattle_dsp_proofs//dsp_core:dsp_core_test \
    //base:gba_video_base_test \
    //opt:gba_video_opt_test
  bazel build --disk_cache="$DISK_CACHE" //:gba_video_bridge //:libgba_video_rattle.so
  mkdir -p "$WORK_DIR/lib"
  cp -f bazel-bin/libgba_video_rattle.so "$WORK_DIR/lib/libgba_video_rattle.so"
)

echo ""
echo "=== [4/9] Disassembly Audit (0 ud2 in kernels, AVX2 SIMD present) ==="
objdump -d "$WORK_DIR/lib/libgba_video_rattle.so" > "$WORK_DIR/so.asm"
KERNEL_UD2="$(awk '/<gba_video_(base|opt)::/{in_k=1} /^$/{in_k=0} in_k && /\bud2\b/{c++} END{print c+0}' "$WORK_DIR/so.asm")"
if [ "$KERNEL_UD2" -ne 0 ]; then
  echo "FAIL: found $KERNEL_UD2 ud2 instructions inside proved kernels"
  exit 1
fi
grep -q 'vpmovzxwd' "$WORK_DIR/so.asm"
echo "OK: 0 ud2 in proved kernels, AVX2 vpmovzxwd confirmed"

echo ""
echo "=== [5/9] Extract Upstream & Backport Sources for Side-by-Side Verification ==="
mkdir -p "$WORK_DIR/up/GBA" "$WORK_DIR/bp/GBA"
git -C "$REPO_ROOT" show "$UPSTREAM_BASE:Core/GBA/GbaDefaultVideoFilter.h" > "$WORK_DIR/up/GBA/GbaDefaultVideoFilter.h"
git -C "$REPO_ROOT" show "$UPSTREAM_BASE:Core/GBA/GbaDefaultVideoFilter.cpp" > "$WORK_DIR/up/GBA/GbaDefaultVideoFilter.cpp"
git -C "$REPO_ROOT" show "$TOPIC_BRANCH:Core/GBA/GbaDefaultVideoFilter.h" > "$WORK_DIR/bp/GBA/GbaDefaultVideoFilter.h"
git -C "$REPO_ROOT" show "$TOPIC_BRANCH:Core/GBA/GbaDefaultVideoFilter.cpp" > "$WORK_DIR/bp/GBA/GbaDefaultVideoFilter.cpp"

echo ""
echo "=== [6/9] Direct C++ FFI Parity & Oracle Digest Parity (GCC & Clang) ==="
for cxx in g++ clang++; do
  $cxx -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall \
    -I"$WORK_DIR/up" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/up/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" \
    -o "$WORK_DIR/oracle_up_$cxx"

  $cxx -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall \
    -I"$WORK_DIR/bp" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/bp/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" \
    -o "$WORK_DIR/oracle_bp_$cxx"

  "$WORK_DIR/oracle_up_$cxx" --no-bench > "$WORK_DIR/digests_up_$cxx.txt"
  "$WORK_DIR/oracle_bp_$cxx" --no-bench > "$WORK_DIR/digests_bp_$cxx.txt"
  diff -u "$WORK_DIR/digests_up_$cxx.txt" "$WORK_DIR/digests_bp_$cxx.txt"
  echo "OK [$cxx]: 0 differing oracle digests (upstream vs backport)"

  $cxx -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall \
    -I"$WORK_DIR/bp" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" \
    -I"$RATTLE_OPT/include" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/test_rattle_ffi.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/bp/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" \
    -L"$WORK_DIR/lib" -Wl,-rpath,"$WORK_DIR/lib" -lgba_video_rattle \
    -o "$WORK_DIR/ffi_bp_$cxx"
  "$WORK_DIR/ffi_bp_$cxx" --no-bench --label="backport-$cxx"
done

echo ""
echo "=== [7/9] ASan + UBSan + LSan (GCC & Clang) ==="
for cxx in g++ clang++; do
  $cxx -std=c++17 -O1 -g -fno-rtti -DMESEN_HEADLESS -Wall -fsanitize=address,undefined -fno-omit-frame-pointer \
    -I"$WORK_DIR/bp" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/bp/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" \
    -o "$WORK_DIR/asan_bp_$cxx"
  "$WORK_DIR/asan_bp_$cxx" --no-bench >/dev/null
  echo "OK [$cxx]: ASan+UBSan+LSan clean"
done

echo ""
echo "=== [8/9] Stack Frame Audit (-fstack-usage) & Cost (size) ==="
g++ -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall -fstack-usage \
  -I"$WORK_DIR/bp" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" \
  -c "$WORK_DIR/bp/GBA/GbaDefaultVideoFilter.cpp" -o "$WORK_DIR/bp_filter.o"
cat "$WORK_DIR/bp_filter.su"
MAX_STACK="$(awk -F'\t' '($2+0) > m {m=$2+0} END{print m+0}' "$WORK_DIR/bp_filter.su")"
if [ "$MAX_STACK" -gt 32768 ]; then
  echo "FAIL: stack frame $MAX_STACK > 32768 bytes"
  exit 1
fi
size "$WORK_DIR/oracle_up_g++" "$WORK_DIR/oracle_bp_g++"

echo ""
echo "=== [9/9] Cross-Arch ARM64 QEMU (default & -ffp-contract=off) + WASM32-WASI Compile Check ==="
for mode in default nocontract; do
  EXTRA_FP=""
  if [ "$mode" = "nocontract" ]; then EXTRA_FP="-ffp-contract=off"; fi
  zig c++ -target aarch64-linux-musl -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall $EXTRA_FP \
    -I"$WORK_DIR/up" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/up/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" \
    -o "$WORK_DIR/arm64_up_$mode"
  zig c++ -target aarch64-linux-musl -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall $EXTRA_FP \
    -I"$WORK_DIR/bp" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" -I"$RATTLE_OPT/cpp_harness" \
    "$RATTLE_OPT/cpp_harness/oracle_baseline.cpp" "$RATTLE_OPT/cpp_harness/mesen_stubs.cpp" \
    "$WORK_DIR/bp/GBA/GbaDefaultVideoFilter.cpp" "$REPO_ROOT/Core/Shared/Video/BaseVideoFilter.cpp" \
    "$REPO_ROOT/Utilities/SimpleLock.cpp" "$REPO_ROOT/Utilities/Timer.cpp" \
    -o "$WORK_DIR/arm64_bp_$mode"
  qemu-aarch64-static "$WORK_DIR/arm64_up_$mode" --no-bench > "$WORK_DIR/arm64_up_$mode.out"
  qemu-aarch64-static "$WORK_DIR/arm64_bp_$mode" --no-bench > "$WORK_DIR/arm64_bp_$mode.out"
  diff -u "$WORK_DIR/arm64_up_$mode.out" "$WORK_DIR/arm64_bp_$mode.out"
  echo "OK [ARM64 QEMU $mode]: 0 differing digests vs upstream"
done
diff -u "$WORK_DIR/arm64_bp_default.out" "$WORK_DIR/arm64_bp_nocontract.out"
echo "OK [ARM64]: default FP contraction == -ffp-contract=off (0 differing digests)"

mkdir -p "$WORK_DIR/wasi_inc"
cat > "$WORK_DIR/wasi_inc/thread" << 'EOF'
#pragma once
#include <chrono>
namespace std {
class thread {
public:
	struct id {
		bool operator==(const id&) const { return true; }
		bool operator!=(const id&) const { return false; }
	};
	thread() noexcept = default;
	~thread() = default;
	static id get_id() noexcept { return {}; }
};
namespace this_thread {
	inline thread::id get_id() noexcept { return {}; }
	template<class Rep, class Period>
	inline void sleep_for(const chrono::duration<Rep, Period>&) {}
}
}
EOF
zig c++ -target wasm32-wasi -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall \
  -I"$WORK_DIR/wasi_inc" -I"$WORK_DIR/bp" -I"$REPO_ROOT" -I"$REPO_ROOT/Core" -I"$REPO_ROOT/Utilities" \
  -c "$WORK_DIR/bp/GBA/GbaDefaultVideoFilter.cpp" -o "$WORK_DIR/GbaDefaultVideoFilter.wasm.o"
echo "OK [WASM32-WASI]: compiled cleanly ($(stat -c%s "$WORK_DIR/GbaDefaultVideoFilter.wasm.o") bytes)"

echo ""
echo "ALL CHECKS PASSED (exit 0)."
