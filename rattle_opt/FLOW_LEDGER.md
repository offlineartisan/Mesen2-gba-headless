# Flow Ledger: `mechanize-work/Mesen2-gba-headless` (`GbaDefaultVideoFilter`)

<!-- SPDX-License-Identifier: GPL-3.0-only -->

## License & Copyleft Gate

- **Effective license of touched files (`Core/GBA/GbaDefaultVideoFilter.{h,cpp}`):** `GPL-3.0-only` (repo root `LICENSE` + `MODIFICATIONS.md`; no separate per-file override).
- **`rattle_opt/` license:** `GPL-3.0-only` (`rattle_opt/LICENSE`, `rattle_opt/NOTICE`, SPDX headers on every file in `rattle_opt/`).
- **Branch isolation:** `rattle-opt` is strictly local and private (never pushed). Clean C++ backport lives on separate topic branch `perf/gba-video-filter-fast-path` off `upstream/main` (`bcfdd2543d27da60145bff01ebfbafa0a97a94fc`) with zero `rattle_opt/` files.
- **Copyleft isolation:** `$RATTLE_DSP/proofs/dsp_core/` untouched (`git -C /home/offlineartisan/rattle status --short` clean). `dsp_core` promotion blocked in this session; cleanroom math-only restatement required for any generic lemma.

## Step 1: Target Sheet, Oracle & Shipped Baseline

- **Host:** Linux x86-64, AMD Ryzen 9 7900X3D 12-Core Processor (AVX2, AVX-512), GCC 16.2.1 (`g++`), Clang 23.1.5 (`clang++`), Zig 0.17.1 (`zig c++`), QEMU `qemu-aarch64` 11.1.3, Bazel 9.4.0.
- **Upstream base commit:** `bcfdd2543d27da60145bff01ebfbafa0a97a94fc` (`upstream/main`).
- **Shipped headless execution trace:**
  - `Utilities/Audio/blip_buf.cpp`: 0 callers in `Core/` (dead code after non-GBA core removal).
  - `Utilities/Audio/HermiteResampler.cpp`: bypassed under `-DMESEN_HEADLESS` (`SoundMixer.cpp:103-110` returns early after stashing raw APU samples).
  - `Core/GBA/GbaDefaultVideoFilter.cpp`: executes **every frame** (38,400 pixels/frame, `240 × 160`) in both `-DMESEN_HEADLESS` (native & WASM) and desktop GBA builds via `GbaPpu::SendFrame()` → `VideoDecoder::UpdateFrame(frame, true, false)` → `DecodeFrame()` → `GbaDefaultVideoFilter::SendFrame()` → `ApplyFilter()`.
- **Contract:**
  - Pixel pipeline (`ApplyFilter`, `BlendPixels`, raw RGB555→ARGB8888, LUT lookup + frame blend): **Regime A** (exact integer / bit-exact, `0` LSB, `0` differing pixels).
  - Palette initialization (`InitLookupTable` with `GbaAdjustColors = true`): **Regime B** (`0 ULP` / `0` differing entries across all 32,768 RGB555 values under `-ffp-contract=off`, plus ARM64 default contraction audit).
- **Jev proof-match check:** Ran `python3 /home/offlineartisan/rattle/docs/dsp/tools/jev_proof_match.py match Core/GBA/GbaDefaultVideoFilter.cpp`; tool exited with parse diagnostic (`failed to locate body for pub fn load_f64x4 in dsp_core/src/lib.rt`). Inspected `DSP_CORE.md` and `dsp_core/src/lib.rt` directly: reusing `dsp_core::{load_u32x8, store_u32x8}` and `Rattle.dsp_core.specs.Lemmas.SimdLanes` (`u_bin_lane`, `u_splat_lane`, `simd_z_op`).

### Frozen Golden Oracle Digests (SHA-256 over canonical LE `uint32_t[38400]`)

Verified identical between `g++ 16.2.1` and `clang++ 23.1.5`, and `0` diffs against independent exact `ℤ` reference on raw RGB555 modes:

| Case | Frame 0 (`f0_all32k`) | Frame 1 (`f1_random`) | Frame 2 (`f2_coherent80`) |
|---|---|---|---|
| `default_blend_adjust` | `e5dd53842d99a7393e6721b2a243de6b49ce3fd2dc430a8b91e88f242bc26581` | `5adcbd305456d2517ccee30b74dd8f5c3f2275a317e79364148494fcdf74fe1e` | `b8703daf56021f3c5841aa256f8c4cadabdb6462e8c2de6e7ff5a3c97f51bdc1` |
| `noblend_adjust` | `9e2ecf042a65b521107b9b7b8b41d0751790b7d460b515c927ad275180bc6b21` | `ece48cb5e4bc4069812d8bc985be340ec45b6b83b2101602ecf0cb302dd1f21d` | `c61caceec4275b918a6bbb280c84183744944bcdf8c73a9c81e2021eb7f6565b` |
| `blend_raw555` | `1f67400747a88b0f319fe8b95d901dc7f1e3f2e114b5837a2291b5ec2060c4eb` | `2a2176ec839e701308b97cc5471b97458ed40297514b5ee44f326a4b659029b9` | `83165891fcfdddaaea897757fdad4b5e27fee21b6ecbb039c2547ac76a8a8476` |
| `noblend_raw555` | `bcf262200dc11be3404a70a35d11f1013c9919cabac2419b41df802961a5b49b` | `5a27134a0932b3244880a9a6a22e1ab63e51283c742923b1e424cc1f3d674406` | `46681d100063a6d40ff5a82e3cfad9015d10ed778818bb6eac1c1f5dbe13fc91` |
| `blend_adjust_coloropts` | `d743a2e8f30a26c5e628c1c68eb9c810ad37706966c45459f27a5e6a7db127b9` | `d9980b998fa4ef4a40d3b3f7be9547f19800c5a5a3e1a84f1477b8cc732c2a7c` | `e2dc76c52072b900e41971b74d3753a57a324d2e6e8f6e95d96c625503262966` |
| `noblend_raw555_coloropts` | `6c45338d54ab02c99d17651a15941443239ba7f668ad998d66b7ec66b09267d8` | `7da02b64c3d942c3cc878768058a5c436b3a01cc01caa65114bf05c6cfb57d88` | `082d78152dfcb070cc6702b38c33b207164e01e648e65d0625aa6b3fcddd45f7` |
| `midstream_toggle_blend` | — | `m1=5adcbd305456d2517ccee30b74dd8f5c3f2275a317e79364148494fcdf74fe1e` | `m2=83165891fcfdddaaea897757fdad4b5e27fee21b6ecbb039c2547ac76a8a8476` |

### Baseline Pinned CPU-0 Timings (`taskset -c 0`, 30 rounds × 200 frames, Ryzen 9 7900X3D)

Flags: `-std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall`

| Mode | GCC 16.2.1 (random) | GCC 16.2.1 (coherent80) | Clang 23.1.5 (random) | Clang 23.1.5 (coherent80) |
|---|---:|---:|---:|---:|
| `default_blend_adjust` (DEFAULT) | 35.356 µs/frame | 31.009 µs/frame | 32.966 µs/frame | 31.517 µs/frame |
| `noblend_adjust` | 13.474 µs/frame | 14.347 µs/frame | 12.756 µs/frame | 14.087 µs/frame |
| `blend_raw555` | 31.696 µs/frame | 31.524 µs/frame | 31.803 µs/frame | 31.689 µs/frame |
| `noblend_raw555` | 13.453 µs/frame | 14.304 µs/frame | 12.672 µs/frame | 13.995 µs/frame |
| `init_plus_frame0_adj` (startup + frame 0) | 2349.5 µs | — | 2297.5 µs | — |

## Step 2 & Step 3: Proved Rattle Crates, Disassembly Audit & Planted-Bug Verdicts

- **Proved crates (`#![total]`, `proved = True`, `0` axioms across `dsp_core`, `base`, `opt`, `gba_video_bridge`):**
  - `@rattle_dsp_proofs//dsp_core:dsp_core_test` — PASSED (`load_u32x8`, `store_u32x8`, `SimdLanes::{u_bin_lane, u_splat_lane}`, `ScheduleAlgebra::bit_and_two_pow_sub_one`).
  - `//base:gba_video_base_test` — PASSED: exact scalar models `conv5to8_base`, `rgb555_to_argb_base`, `blend_pixels_base`, `apply_filter_raw_base`, `apply_filter_blend_raw_base`, `apply_filter_lut_base`, `apply_filter_blend_lut_base`.
  - `//opt:gba_video_opt_test` — PASSED:
    - Standalone algebraic theorems (`BlendTheorems.antt`): `conv5to8_or_eq_add`, `blend_pixels_comm`, `blend_pixels_idempotent`, `blend_pixels_no_overflow`.
    - AVX2 8-lane SIMD kernels: `rgb555_to_argb_u32x8` (`u16x8::cast::<u32>()` -> `vpmovzxwd` + AVX2 bit-expand) and `blend_pixels_u32x8`, each proved lane-for-lane bit-exact (`0 LSB`) to `base` specs.
    - Frame kernels: `apply_filter_raw_opt`, `apply_filter_blend_raw_opt`, `apply_filter_lut_opt` (4× unrolled), and `apply_filter_blend_lut_cached_opt` (cached `prev_argb` + AVX2 blend + fused `prev_raw`/`prev_argb` update with inductive cache-invariant preservation).
  - `//:gba_video_bridge` & `//:libgba_video_rattle.so` — BUILT cleanly (`rattle_join(o3 = True, whole_program = True)`).
- **Duplicate scan (`dup_scan.py --min 2 --extra rattle_opt`):** `0` duplicates of `dsp_core`.
- **Disassembly audit (`objdump -d build/libgba_video_rattle.so`):**
  - `0` `ud2` instructions inside any exported/proved kernel (`ud2` appears only in unreachable runtime stubs `_overflow` and `_panic`).
  - Confirmed AVX2 codegen in `apply_filter_raw_opt`: `vmovups (%rdi,%r9,2),%xmm0` + `vpmovzxwd %xmm0,%ymm0` + `vandps`/`vpsrld`/`vpslld`/`vorps`.
- **Rattle planted-bug checks:**
  1. Corrupted `blend_pixels_u32x8` mask `0xFFFE_FEFE_u32` → `0xFFFE_FEFC_u32`: **REFUSED** by `bazel test //opt:gba_video_opt_test`.
  2. Corrupted `rgb555_to_argb_u32x8` red shift `r5 >> 2` → `r5 >> 3`: **REFUSED** by `bazel test //opt:gba_video_opt_test`.
  3. Restored clean body: `//opt:gba_video_opt_test` PASSED.
- **Direct C++ FFI parity (`test_rattle_ffi_upstream`):** `0/38400` differing pixels across all 4 modes × 3 frames + 13 boundary/tail lengths (`0, 1, 2, 3, 4, 7, 8, 9, 15, 16, 17, 240, 38400`).

### Step 3 Pinned CPU-0 FFI Ceiling (`upstream-gcc` vs `rattle-base` vs `rattle-opt`, 30 rounds × 200 frames, Ryzen 9 7900X3D)

| Mode | Workload | `upstream-gcc` | `rattle-base` FFI | `rattle-opt` FFI | `rattle-opt` Speedup |
|---|---|---:|---:|---:|---:|
| `default_blend_adjust` (DEFAULT) | random | 36.076 µs | 32.525 µs | **18.958 µs** | **1.90×** |
| `default_blend_adjust` (DEFAULT) | coherent80 | 31.542 µs | 32.428 µs | **19.696 µs** | **1.60×** |
| `noblend_adjust` | random | 13.315 µs | 12.409 µs | **12.527 µs** | **1.06×** |
| `noblend_adjust` | coherent80 | 14.353 µs | 14.067 µs | **13.925 µs** | **1.03×** |
| `blend_raw555` | random | 31.240 µs | 15.852 µs | **14.725 µs** | **2.12×** |
| `blend_raw555` | coherent80 | 31.042 µs | 15.608 µs | **14.509 µs** | **2.14×** |
| `noblend_raw555` | random | 13.335 µs | 7.288 µs | **6.720 µs** | **1.98×** |
| `noblend_raw555` | coherent80 | 14.241 µs | 7.324 µs | **6.709 µs** | **2.12×** |

### Optimization Triage (Step 4 Backport Plan)

- **Bucket A (portable C++17 backport into `Core/GBA/GbaDefaultVideoFilter.{h,cpp}`):**
  1. Cached `_prevArgb` (`uint32_t[38400]`) cutting random 128 KB LUT gathers by 50% in `BlendFrames=true` LUT mode + single-pass fused `_prevFrame`/`_prevArgb` update (rebuilt from `_prevFrame` on `InitLookupTable()` for 100% mid-stream config parity).
  2. Direct bit-expansion fast path (`_useDirectRgb555`: `(c << 3) | (c >> 2)`) bypassing the 128 KB LUT completely when `!_gbaAdjustColors` and color options are zero (both blended and non-blended, auto-vectorizable on AVX2/NEON/WASM).
  3. Hoisted flat 1D pixel loops (`uint32_t i = 0; i < PixelCount; i++`) with local non-aliasing pointers.
  4. `InitLookupTable()` optimization: initialize `_gbaAdjustColors` in constructor (eliminating wasted double table build on frame 1), skip palette fill in direct RGB555 mode, and precompute `linear[32]` + `adjR[32][32]` (cutting `std::pow` calls 3× with 0 ULP change).
- **Bucket B (Rattle-only):** Proof-discharged bounds checks and machine-checked `u32x8` refinement theorems in `rattle_opt/`.
