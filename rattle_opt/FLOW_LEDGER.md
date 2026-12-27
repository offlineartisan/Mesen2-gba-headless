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

## Step 4 & Step 5: Native C++17 Backport (`perf/gba-video-filter-fast-path`) & Multi-Target Verification

- **Topic branch:** `perf/gba-video-filter-fast-path` (commit `0162459a`, off `upstream/main` `bcfdd2543d27da60145bff01ebfbafa0a97a94fc`).
- **Touched files:** `Core/GBA/GbaDefaultVideoFilter.h`, `Core/GBA/GbaDefaultVideoFilter.cpp` (`+160 / -47` lines; `0` `rattle_opt/` files, `0` Rattle dependencies).
- **Additional standalone Rattle theorem (`BlendTheorems.antt`):** `rgb555_fused_eq_spec` proves bit-exactness of the fused 10-op formula `0xFF000000 | hi | ((hi >> 5) & 0x00070707)` for all `p < 65536` (`0` axioms).
- **Note:** Rattle proofs cover only the x86-64 Linux Rattle kernels in `rattle_opt/`, never the native C++ backport.

### Two-Reference Parity & Multi-Target Verification Matrix

| Gate / Target | Status | Method & Result |
|---|---|---|
| x86-64 Linux GCC 16.2.1 (`-std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall`) | **Run — PASS** | `0/38400` diffs vs upstream & `libgba_video_rattle.so` (`base` & `opt`) across all 4 modes × 3 frames + 13 tail lengths; `0` diffs vs independent `ℤ` reference; `0` differing SHA-256 digests across all 7 oracle suites (incl. YIQ color options & mid-stream blend toggle). |
| x86-64 Linux Clang 23.1.5 (`-std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall`) | **Run — PASS** | `0/38400` diffs vs upstream & `libgba_video_rattle.so`; `0` differing SHA-256 digests across all 7 oracle suites. |
| ASan + UBSan + LSan (`g++` & `clang++`, `-fsanitize=address,undefined`) | **Run — PASS** | `0` memory errors, `0` UB, `0` leaks on both compilers. |
| Native planted-bug suite (4 mutations in `GbaDefaultVideoFilter.cpp`) | **Run — PASS (4/4 caught)** | (1) `0x00070707u → 0x00070703u`, (2) `0xFFFEFEFEu → 0xFFFEFEFCu`, (3) removing `_prevArgb` mid-stream rebuild, (4) `adjR` coeff `240 → 239` — all 4 broke oracle parity immediately. |
| ARM64 Linux (`zig c++ -target aarch64-linux-musl -O3`, `qemu-aarch64-static`) | **Run (emulated, correctness only) — PASS** | `0` differing SHA-256 digests vs upstream under both default FP contraction and `-ffp-contract=off`; `0` diffs between default and `-ffp-contract=off`. No ARM speed claims from QEMU. |
| WebAssembly (`zig c++ -target wasm32-wasi -O3 -fno-rtti -DMESEN_HEADLESS`) | **Compiled only — PASS** | `Core/GBA/GbaDefaultVideoFilter.cpp` compiles cleanly (`0` errors, `0` warnings; WASI `<thread>` stub supplied for upstream `Core/pch.h`). |
| Real Apple Silicon / ARM hardware | **Not tested** | Verified ARM64 correctness via `zig c++` + `qemu-aarch64-static` only; no ARM timing claims. |

### Final Quiet Pinned CPU-0 Multi-Arm Benchmark Table

- **CPU:** AMD Ryzen 9 7900X3D 12-Core Processor (pinned `taskset -c 0`, 30 rounds × 200 frames after 100-frame warmup).
- **Flags:** `-std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall` (baseline x86-64 SSE2 auto-vec for C++; AVX2 `u32x8` for `rattle-opt` FFI).

| Mode & Workload | `upstream-gcc` | `backport-gcc` | Speedup (GCC) | `upstream-clang` | `backport-clang` | Speedup (Clang) | `rattle-base` FFI | `rattle-opt` FFI (AVX2) | Backport Capture vs `rattle-opt` (GCC / Clang) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `default_blend_adjust` (DEFAULT) `[rand]` | 32.503 µs | **15.591 µs** | **2.08×** | 31.629 µs | **22.071 µs** | **1.43×** | 32.507 µs | 19.039 µs | **122% / 86%** |
| `default_blend_adjust` (DEFAULT) `[coh80]` | 31.618 µs | **16.747 µs** | **1.89×** | 31.874 µs | **21.866 µs** | **1.46×** | 32.517 µs | 19.672 µs | **117% / 90%** |
| `noblend_adjust` `[rand]` | 13.463 µs | **11.731 µs** | **1.15×** | 12.796 µs | **12.745 µs** | **1.00×** | 12.618 µs | 12.657 µs | **108% / 99%** |
| `noblend_adjust` `[coh80]` | 14.449 µs | **14.067 µs** | **1.03×** | 14.268 µs | **14.111 µs** | **1.01×** | 14.149 µs | 14.029 µs | **100% / 99%** |
| `blend_raw555` `[rand]` | 32.209 µs | **17.890 µs** | **1.80×** | 32.251 µs | **19.701 µs** | **1.64×** | 15.678 µs | 14.678 µs | **82% / 75%** |
| `blend_raw555` `[coh80]` | 32.006 µs | **17.753 µs** | **1.80×** | 32.129 µs | **19.375 µs** | **1.66×** | 15.736 µs | 14.703 µs | **83% / 76%** |
| `noblend_raw555` `[rand]` | 13.554 µs | **7.796 µs** | **1.74×** | 12.862 µs | **7.790 µs** | **1.65×** | 7.344 µs | 6.763 µs | **87% / 87%** |
| `noblend_raw555` `[coh80]` | 14.381 µs | **7.542 µs** | **1.91×** | 14.158 µs | **8.264 µs** | **1.71×** | 7.362 µs | 6.751 µs | **90% / 82%** |
| `init_plus_frame0_adj` (startup + frame 0) | 2372.2 µs | **757.9 µs** | **3.13×** | 2326.0 µs | **644.4 µs** | **3.61×** | — | — | — |

*Gap attribution:* On `blend_raw555` and `noblend_raw555`, the remaining 13–25% gap vs `rattle-opt` is purely ISA width (upstream C++ default `-O3` targets baseline x86-64 SSE2 128-bit vs Rattle's AVX2 256-bit `ymm`). On `default_blend_adjust`, GCC `backport-gcc` exceeds `rattle-opt` (122% capture) because `memcpy(_prevFrame, ...)` avoids per-chunk scalar `prev_raw` stores in the gather loop.

### Complete Cost Audit (`g++ 16.2.1 -O3 -fno-rtti -DMESEN_HEADLESS`)

- **Linked code size (`size` on minimal linked oracle binary):**
  - Baseline: `.text = 72,508 B`, `.data = 3,432 B`, `.bss = 64 B`, total `76,004 B`.
  - Backport: `.text = 74,368 B` (`+1,860 B`), `.data = 3,432 B` (`+0 B`), `.bss = 64 B` (`+0 B`), total `77,864 B`.
- **Runtime helpers (`nm -u` diff):** `0` new external runtime symbols.
- **Stack frames (`-fstack-usage`):**
  - `ApplyFilter`: `32 B → 48 B` (`+16 B`, WASM-safe).
  - `InitLookupTable`: `304 B → 1,712 B` (`+1,408 B`, well under 2 KB target / 8 KB warn / 32 KB fail).
  - `OnBeforeApplyFilter`: `240 B → 240 B` (`+0 B`).
  - `GbaDefaultVideoFilter` ctor: `32 B → 32 B`; dtor: `32 B → 16 B`.
- **Heap memory:** `+153,600 B` (`_prevArgb[38400]`, 150 KiB) per `GbaDefaultVideoFilter` instance.
- **Maintenance:** `+160 / -47` lines across 2 files (`GbaDefaultVideoFilter.{h,cpp}`), 0 new build options, 0 arch-specific intrinsics.

## Cleanroom `dsp_core` Candidates

*(Math-only specification notes; zero copyleft code, identifiers, constants, or file references. Must be authored from scratch in a separate clean session.)*

- **SWAR floor-average of packed unsigned 8-bit lanes in `u32`:** For any `a, b < 2^32`, `(((a ^ b) & 0xFEFEFEFE) >> 1) + (a & b)` equals per-byte `floor((a_k + b_k) / 2)`, never overflows `2^32`, is commutative, and is idempotent (`f(c, c) = c`). Standard textbook Hacker's Delight §2-5 SWAR average identity.

---

## Step 6: Hardware Performance Floor Study (Zen 4 Roofline, Proved AVX-512 `asm fn`, Runtime-Dispatched Floor Branch)

Full derivations, roofline tables, and per-compiler breakdown are recorded in [`PERF_FLOOR.md`](PERF_FLOOR.md) and reproduced by [`scripts/check_floor.sh`](scripts/check_floor.sh).

### Zen 4 Roofline Highlights (`taskset -c 0`, Ryzen 9 7900X3D)

- **L2 (`512 KiB`, private `1024 KiB` cache):** Read `150.02 GB/s` (`155.99` Clang), Write `144.73 GB/s`, Copy **`152.71 GB/s`** (`154.85` Clang).
- **128 KiB random 32-bit gather (38,400 px):** Pure 8× gather `10.235 µs` (`1.32 cyc/px`) `rand` / `12.558 µs` (`1.62 cyc/px`) `coh80`; with 150 KiB store `13.075 µs` (Clang `12.357 µs`) `rand` / `13.970–14.104 µs` `coh80`. Because `128 KiB = 4 × 32 KiB L1d`, ~75% of uniform random lookups miss L1d and saturate Zen 4's `32 B/cycle` L2→L1d fill bus (`1.50 cyc/px`).
- **LUT-free arithmetic ruled out for Regime A:** AVX-512 `float` deg-5 per-pixel Ares gamma took `20.98–24.68 µs` *and* had `4/32,768` byte diffs (exact `double` ~`40 µs`), proving the 128 KiB L2 gather bus is the true worst-case Regime A floor and temporal-coherence skip (`_mm512_mask_i32gather_epi32` + `diff == 0`) is the only Regime A way to break below it.

### Proved Rattle AVX-512 `asm fn` Crate (`//avx512:gba_video_avx512`, `//avx512_bench:gba_avx512_bench`)

- **Proof verdict:** `#![total]`, `proved = True`, `processor = "x86-64-v4+vbmi2+vnni+vpopcntdq"`, `0` axioms, `0` duplicates of `dsp_core`, `SPDX-License-Identifier: GPL-3.0-only`.
- **Proved 2× unrolled 32 px/iter kernels (integer-domain `vpternlogd` `0xEA`/`0x28`/`0xC0`, `0` `ud2` in `objdump -d`):**
  - `apply_filter_raw_avx512`: **`3.316 µs/frame`** (vs `13.55–16.30 µs` upstream, `6.90 µs` Rattle AVX2).
  - `apply_filter_blend_raw_cached_avx512`: **`5.508 µs/frame`** (vs `32.2–35.7 µs` upstream, `14.87 µs` Rattle AVX2).
  - `blend_pixels_slice_avx512`: **`3.875 µs/frame`** (quiet runs `3.216–3.460 µs/frame`).
- **Verdict parity & planted bugs:** `gba_avx512_bench` reported `PROVED_AVX512_PARITY diffs=0`; 2/2 AVX-512 planted bugs (`0xEA → 0xEB` in `apply_filter_raw_avx512`, `0xFFFEFEFE → 0xFFFEFEFC` in `apply_filter_blend_raw_cached_avx512`) were **REFUSED** by `bazel test //avx512:gba_video_avx512_test`.

### Clean Native C++17 Floor Branch (`perf/gba-video-filter-fast-path-floor` @ `13d5f6ad`)

- **Branch isolation:** Branched off untouched `perf/gba-video-filter-fast-path` (`0162459a`). Modifies only `Core/GBA/GbaDefaultVideoFilter.cpp` (`+630 / -50` vs PR #1; `Core/GBA/GbaDefaultVideoFilter.h` unchanged vs PR #1; zero `rattle_opt/` files; zero global compiler-flag changes).
- **Optimizations:** Runtime `__builtin_cpu_supports` + `__attribute__((__target__(...)))` 3-tier dispatch (`Scalar` / `AVX2+FMA` / `AVX-512 F+BW+VL`):
  1. 16-bit lane `noblend_raw555` (`vpermt2w` + `vpternlogd`, 64 px/iter AVX-512): **`2.19–2.22 µs`** (**92–94%** of HW floor, **6×–10×** faster than upstream).
  2. Cached `_prevArgb` + `~vpavgb(~a, ~b)` `blend_raw555` (lossless `ReconstructPrevFrameFromDirectArgb` on mid-stream `direct→LUT` switch): **`3.52–3.85 µs`** (**91–100%** of L2 Copy BW floor, **8.4×–11.3×** faster than upstream).
  3. Fused `_prevFrame` + `diff == 0` skip + `_mm512_mask_i32gather_epi32` `default_blend_adjust`: **`15.0 µs`** `rand` (`87%` of floor), **`12.6–13.8 µs`** `coh80` (`90–99%`), **`4.66–4.68 µs`** `tile90` (**6.8×–7.3×** faster than upstream).
  4. Exhaustive bit-exact (`0/32,768` diffs, `39×` margin below `7.007e-6` rounding boundary) degree-9 Chebyshev `double` Estrin `InitLookupTable` with register-only `vpermt2pd`: **`55.4–57.3 µs`** `init_plus_frame0_adj` (`32.0 µs` standalone — **42×** faster than upstream, **12×–13.7×** faster than PR #1).
- **Verification (`scripts/check_floor.sh --bench`, `exit 0`):**
  - 7-suite oracle parity `0` diffs across all 3 SIMD tiers (`scalar`, `avx2`, `avx512`) on GCC 16.2.1 & Clang 23.1.5 + Direct FFI parity `0/38,400`.
  - 6/6 native planted bugs caught; ASan + UBSan + LSan clean (GCC & Clang); max stack `2,048 B` (`ApplyFilter` `80 B`, AVX-512 hot loops `8–64 B`); linked `.text` `+21,499 B` vs upstream; ARM64 QEMU `0` diffs (`default` & `-ffp-contract=off`, correctness only); WASM32-WASI compiled cleanly with `-Wall -Werror`.
