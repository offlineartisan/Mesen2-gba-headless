# Hardware Performance Floor Analysis: `mechanize-work/Mesen2-gba-headless` (`GbaDefaultVideoFilter`)

<!-- SPDX-License-Identifier: GPL-3.0-only -->

> **Scope & Boundary Notice:**
> - Formal Rattle proofs (`#![total]`, `proved = True`, `0` axioms) cover **only** the x86-64 Linux Rattle kernels in `rattle_opt/` (`//base`, `//opt`, `//avx512`, `//avx512_bench`). They do **not** cover the native C++17 code on `perf/gba-video-filter-fast-path-floor`.
> - ARM64 verification (`zig c++ -target aarch64-linux-musl` + `qemu-aarch64-static`) is **correctness-only** (no ARM timing claims from QEMU). WASM32-WASI is **compiled-only** (`-Wall -Werror`).
> - Live PR #1 branch `perf/gba-video-filter-fast-path` remains untouched at `0162459a`. All native floor-pushing C++17 code lives on local branch `perf/gba-video-filter-fast-path-floor` (`13d5f6ad`), with zero `rattle_opt/` files and zero global compiler-flag changes.

---

## 1. Host Platform & Measured Zen 4 Hardware Roofline

All timings were collected pinned to logical CPU 0 (`taskset -c 0`) via `clock_gettime(CLOCK_MONOTONIC_RAW)` and `rdtscp`, using a 1-cycle dependent integer `addq` chain to measure true boosted core frequency.

- **CPU:** AMD Ryzen 9 7900X3D (Zen 4 + 3D V-Cache, 12 cores / 24 threads; AVX2, FMA, AVX-512 F/BW/VL/DQ/VBMI/VNNI)
- **CPU 0 Cache Hierarchy:** L1d `32 KiB` (8-way), L1i `32 KiB`, L2 `1024 KiB` (private, `32 B/cycle` L2→L1d fill bus), L3 `98,304 KiB` (96 MiB 3D V-Cache on CCD0)
- **Clock / Governor:** `performance` governor; TSC nominal `4.392 GHz`; measured boosted core `4.96–5.12 GHz` (GCC run) / `4.72 GHz` (Clang run)
- **Compilers:** GCC `16.2.1` (`g++`), Clang `23.1.5` (`clang++`), Zig `0.17.1` (`zig c++`), Bazel `9.4.0`
- **Frame Geometry:** `240 × 160 = 38,400` pixels/frame (`2,400` 16-wide ZMM vectors, `4,800` 8-wide YMM vectors). Total active working set for `default_blend_adjust` is `128 KiB` (`_calculatedPalette`) + `75 KiB` (`_prevFrame`) + `150 KiB` (`_prevArgb`) + `150 KiB` (`out`) + `75 KiB` (`in`) = `578 KiB`, fitting entirely inside CPU 0's private `1024 KiB` L2 cache.

### 1.1 Measured Memory Hierarchy Bandwidth (AVX-512 4×64 B Unrolled)

Source: `rattle_opt/bench_roofline/roofline_bench.cpp` (`check_floor.sh --bench`, GCC 16.2.1 `-O3 -march=native`; Clang 23.1.5 in parentheses where measured).

| Cache / Memory Level | Working Set | Sequential Read | Sequential Write | Sequential Copy (R+W) |
|---|---:|---:|---:|---:|
| **L1d** | `16 KiB` | `264.98 GB/s` (`298.31`) | `159.19 GB/s` | `317.35 GB/s` |
| **L2 (private)** | `512 KiB` | `150.02 GB/s` (`155.99`) | `144.73 GB/s` | **`152.71 GB/s`** (`154.85`) |
| **L3 (3D V-Cache)** | `32 MiB` | `111.18 GB/s` | `121.72 GB/s` | `115.32 GB/s` |
| **DRAM** | `256 MiB` | `44.01 GB/s` | `32.10 GB/s` | `31.22 GB/s` |

### 1.2 Measured 128 KiB Table Gather & AVX-512 Compute/Stream Ceilings (38,400 px)

| Microbenchmark Kernel | `rand` (`µs/frame`, `cyc/px`, `ns/px`) | `coh80` (`µs/frame`, `cyc/px`, `ns/px`) | Notes |
|---|---:|---:|---|
| `pure_gather_8x (no store)` | `10.235 µs` (`1.32 cyc/px`, `0.267 ns/px`) | `12.558 µs` (`1.62 cyc/px`, `0.327 ns/px`) | Pure 128 KiB L2→L1d gather ceiling |
| `gather_scalar_16x + store` | `13.075 µs` (`1.69 cyc/px`) — Clang `12.357 µs` | `14.104 µs` (`1.82 cyc/px`) | Scalar gather + 150 KiB output store |
| `gather_avx512_2x_vpgather` | `13.113 µs` (`1.69 cyc/px`) — Clang `12.389 µs` | `13.970 µs` (`1.81 cyc/px`) | Hardware `_mm512_i32gather_epi32` |
| `inreg_compute_raw555 (0 mem)` | `2.777 µs` (`0.359 cyc/px`) | — | 32-bit ZMM bit-expand (16 px/vec); 16-bit lane path cuts shift uops 2× |
| `inreg_compute_blend_raw555 (0 mem)` | `6.505 µs` (`0.841 cyc/px`) | — | 32-bit ZMM raw+blend without `_prevArgb` caching |
| `blend_lut_stream_only (+prevRaw, 600 KiB)` | `3.238 µs` (`0.418 cyc/px`, `189.73 GB/s`) | — | Pure L2 streaming ceiling incl. `_prevFrame` write |
| `blend_lut_stream_only (no prevRaw, 525 KiB)` | `2.727 µs` (`0.352 cyc/px`, `197.14 GB/s`) | — | Pure L2 streaming ceiling without `_prevFrame` write |
| `~vpavgb(~a, ~b)` exactness probe | `0 / 65,536` diffs | — | Exact byte-wise `floor((a+b)/2)` across all `(a, b) ∈ [0..255]²` |

> **Why `rand` (`f0 ↔ f1`) beats `coh80` (`f1 ↔ f2`) for unmasked gathers:** In the oracle harness, `f0` contains sequential indices `0..32767` (15/16 L1d cache-line hits), whereas both `f1` and `f2` contain spatially uniform random RGB555 values (80% *temporally* identical across frames, not spatially identical).

---

## 2. Exact Theoretical Hardware Floor Derivation (All 5 Modes)

### Mode 1: `default_blend_adjust` (`BlendFrames=true, GbaAdjustColors=true`, 128 KiB LUT)
- **Why 128 KiB random gathers hit a silicon wall:** The 32,768-entry `_calculatedPalette` (`128 KiB`) is **4× larger than Zen 4's `32 KiB` L1d**. On spatially uniform random pixels, `75%` of lookups miss L1d (`28,800` misses/frame), forcing `28,800 × 64 B = 1.843 MB` of L2→L1d cache-line fills. Zen 4's L2→L1d fill bus delivers `32 B/cycle` (`~155 GB/s`), imposing an irreducible **pure fill floor of `1.50 cycles/pixel` (`~11.8–12.2 µs/frame` at `4.96 GHz`)**.
- **Adding mandatory frame streaming:** Reading `in` (`75 KiB`) + `prevRaw` (`75 KiB`) + `prevArgb` (`150 KiB`) and writing `prevRaw` (`75 KiB`) + `prevArgb` (`150 KiB`) + `out` (`150 KiB`) = `600 KiB` logical (`3.24 µs` stream-only). Overlapped with L2→L1d fills on the shared L2 port, the **full-gather worst-case floor is `~13.1 µs` (`rand`) / `~14.0 µs` (`coh80` unmasked)**.
- **Proof that LUT-free arithmetic cannot beat the 128 KiB LUT under Regime A:** We benchmarked an AVX-512 register-only `float` degree-5 polynomial evaluating the Ares LCD gamma formula per pixel with zero LUT reads. It took **`20.98–22.37 µs`** (`noblend`) and **`22.52–24.68 µs`** (`blend`) — **1.6× slower** than the 128 KiB L2 gather — *and* produced **`4/32,768` byte diffs** because `float` precision is insufficient near the `7.007e-6` rounding boundary (exact `double` costs `~40 µs`). Therefore, the 128 KiB L2 gather rate **is** the true Regime A worst-case floor.
- **Breaking the floor on temporally coherent frames (`coh80` / `tile90`):** When `in[i] == prevRaw[i]` (masked to 15 bits), `curArgb == prevArgb`, so `BlendPixels(curArgb, prevArgb) == prevArgb` (idempotence theorem `blend_pixels_idempotent` proved in `BlendTheorems.antt`). Using AVX-512 `_mm512_mask_i32gather_epi32` + a `diff == 0` chunk skip eliminates L2 gathers for unchanged pixels:
  - On `coh80` (20% scattered diffs): `~20%` of lookups gather, lowering the floor to **`~11.0–12.6 µs`** (still paying partial cache-line fill overhead for scattered lanes).
  - On `tile90` (90% temporally coherent GBA gameplay tiles, 10% changed chunks): 90% of 16-pixel chunks hit the `diff == 0` fast path (`out = prevArgb`, zero gathers, zero `_prevFrame` writes), dropping the floor to **`~3.5–4.5 µs`**.

### Mode 2: `noblend_adjust` (`BlendFrames=false, GbaAdjustColors=true`, 128 KiB LUT)
- **Binding bottleneck:** Identical `128 KiB` L2→L1d fill bus (`1.50 cyc/px`), plus `225 KiB` streaming (`75 KiB` read + `150 KiB` write).
- **Measured hardware floor:** **`11.5–12.4 µs`** (`rand`, with sequential `f0` hits) / **`13.9–14.1 µs`** (`coh80` / `tile90`, spatially uniform).

### Mode 3: `blend_raw555` (`BlendFrames=true, GbaAdjustColors=false`, direct RGB555)
- **Eliminating redundant conversion & `_prevFrame` traffic:** Caching `_prevArgb` (`150 KiB`) halves RGB555→ARGB8888 conversions and eliminates writing `_prevFrame` (`75 KiB`) on every blended direct frame. Because `Conv5To8` preserves the original 5-bit channel values in bits `[7:3]` of each byte, `InitLookupTable()` losslessly reconstructs `_prevFrame` via `ReconstructPrevFrameFromDirectArgb()` if the user toggles back to LUT mode mid-stream (`0` diffs across all 7 oracle suites including mid-stream toggle).
- **Data movement:** `75 KiB` (`in` R) + `150 KiB` (`prevArgb` R) + `150 KiB` (`prevArgb` W) + `150 KiB` (`out` W) = **`525 KiB` (`537,600 B`)** logical (`675 KiB` incl. L2 write-allocate RFO on `out`).
- **Hardware floor:** `537,600 B / 152.71 GB/s` (measured L2 Copy BW) = **`3.52 µs`** (`0.45 cyc/px`, `152.7 GB/s`). Using `~vpavgb(~a, ~b)` (`vpavgb` + `vpternlogd`) executes 16 exact floor-averages in 2 vector instructions.

### Mode 4: `noblend_raw555` (`BlendFrames=false, GbaAdjustColors=false`, direct RGB555)
- **Data movement:** `75 KiB` (`in` R) + `150 KiB` (`out` W) = **`225 KiB` (`230,400 B`)** logical (`375 KiB` / `384,000 B` incl. L2 write-allocate RFO on `out`).
- **16-bit lane vectorization:** Processing 32 pixels per ZMM in 16-bit lanes (`vpermt2w` + `vpternlogd`, 2× unrolled = 64 px/iter) halves shift/mask uops compared to 32-bit widening (`vpmovzxwd`).
- **Hardware floor:** `230,400 B / 152.71 GB/s` = **`1.51 µs`** pure logical BW; accounting for L2 write-allocate RFO (`384,000 B / 190 GB/s`) + 16-bit permute/shift port pressure gives **`~2.0–2.1 µs`** (`0.26 cyc/px`, `~110 GB/s` logical / `~183 GB/s` effective).

### Mode 5: `InitLookupTable` (Startup + Frame 0, 32,768-Entry Ares LCD Gamma LUT)
- **Why upstream / PR #1 were slow (`2,310–2,426 µs` upstream, `644–783 µs` PR #1):** Calling scalar `std::pow(x, 1.0/2.2)` `98,304` times (upstream) or `65,536` times (PR #1) dominates completely (~10 ns/call).
- **Exactness analysis over all `32,768 × 3 = 98,304` discrete RGB555 inputs:**
  - Across all `98,304` exact Ares LCD evaluations `255.0 * pow((c_r * lr + c_g * lg + c_b * lb) / 255.0, 1.0 / 2.2)` with `0 < v < 255`, the **minimum distance to an integer truncation boundary** is **`7.007 × 10⁻⁶`** (`rgb = 0x3ba0`, blue channel `67.9999929933`).
  - Range reduction `x = 2^e · m` (`m ∈ [1, 2]`) with a compile-time `kGbaPow2Scale[32]` (`255.0 · 2^(e/2.2)`) table + **degree-9 Chebyshev `double` Estrin polynomial** on `m ∈ [1, 2]` achieves a maximum absolute error of `7.099 × 10⁻¹⁰` (scaled `1.81 × 10⁻⁷`), giving a **39× safety margin** below the closest integer boundary and **EXHAUSTIVE `0 / 32,768` bit-exact parity** across GCC, Clang, ARM64 (default & `-ffp-contract=off`), and WASM32.
- **Hardware floor:** `32,768` entries × 2 channels (`65,536` `double` evals = `8,192` 8-wide ZMM evals via register-only `vpermt2pd` with `0` gathers) + `128 KiB` store (`0.89 µs`) = **`~31–32 µs`** standalone `InitLookupTable` (`~0.98 ns/entry`), plus `~23 µs` for frame-0 filter execution and object setup = **`~54–55 µs`** for `init_plus_frame0_adj`.

---

## 3. Complete Hardware Floor Comparison Tables (All 5 Modes)

All C++ numbers below are from the reproducible pinned CPU-0 run (`rattle_opt/scripts/check_floor.sh --bench`, `taskset -c 0`, 30 rounds × 200 frames after 100-frame warmup, flags `-std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -Wall`, **zero** global `-march`/`-mavx*` flags).

### 3.1 GCC 16.2.1 (`g++`) + Proved Rattle Kernels (`µs/frame`, lower is better)

| Mode & Workload | Upstream Shipped | Current PR #1 (`0162459a`) | Floor Portable Scalar | Floor Runtime AVX2 | Floor Runtime AVX-512 | Proved Rattle (`AVX2 FFI` / `AVX-512 Verdict`) | Measured HW Roofline Floor | % of HW Floor (Best Native) | Binding Bottleneck |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| `default_blend_adjust` `[rand]` | 33.397 | 15.657 | 17.093 | **15.032** | 16.484 *(15.413 FFI)* | 19.488 / — | `13.1 µs` | **87%** | 128 KiB L2→L1d fill bus + 600 KiB stream |
| `default_blend_adjust` `[coh80]` | 34.351 | 17.438 | 25.010 | 17.327 | **14.323** *(12.566 FFI)* | 20.131 / — | `12.5 µs` | **87–99%** | Scattered 20% masked L2 gather + 600 KiB stream |
| `default_blend_adjust` `[tile90]` | 34.134 | 18.974 | 23.762 | 4.843 | **4.684** | — | `4.0 µs` | **85%** | L2 stream (`prevRaw`+`prevArgb`+`out`) + 10% tile gather |
| `noblend_adjust` `[rand]` | 13.909 | 11.825 | 15.444 | **11.438** | 12.353 | 12.536 / — | `11.5 µs` | **100%** | 128 KiB L2→L1d fill bus (`32 B/cyc`) |
| `noblend_adjust` `[coh80]` | 14.928 | 14.196 | 14.982 | 15.365 | 16.260 *(14.592 FFI)* | **14.007** / — | `14.0 µs` | **99% (PR#1/Rattle) / 96% (FFI)** | 128 KiB L2→L1d fill bus (75% L1d miss rate) |
| `noblend_adjust` `[tile90]` | 14.762 | **14.127** | 17.261 | 18.067 | 14.701 | — | `14.0 µs` | **95–99%** | 128 KiB L2→L1d fill bus |
| `blend_raw555` `[rand]` | 35.698 | 18.292 | 14.476 | 4.511 | **4.296** | 14.868 / **5.508** | `3.52 µs` | **82%** | L2 Copy BW (`525 KiB @ 152.7 GB/s`) |
| `blend_raw555` `[coh80]` | 43.064 | 18.360 | 13.428 | 4.442 | **3.816** | 14.878 / **5.508** | `3.52 µs` | **92%** | L2 Copy BW (`525 KiB @ 152.7 GB/s`) |
| `blend_raw555` `[tile90]` | 43.238 | 18.449 | 16.735 | 4.475 | **3.882** | — / **5.508** | `3.52 µs` | **91%** | L2 Copy BW (`525 KiB @ 152.7 GB/s`) |
| `noblend_raw555` `[rand]` | 16.301 | 8.150 | 8.348 | 2.755 | **2.215** | 6.901 / **3.316** | `2.05 µs` | **93%** | L2 Copy BW + RFO (`225 KiB` log / `375 KiB` eff) |
| `noblend_raw555` `[coh80]` | 21.393 | 8.346 | 8.248 | 2.752 | **2.234** | 6.919 / **3.316** | `2.05 µs` | **92%** | L2 Copy BW + RFO (`225 KiB` log / `375 KiB` eff) |
| `noblend_raw555` `[tile90]` | 22.592 | 8.172 | 13.440 | 2.763 | **2.300** | — / **3.316** | `2.05 µs` | **89%** | L2 Copy BW + RFO (`225 KiB` log / `375 KiB` eff) |
| `init_plus_frame0_adj` | 2426.17 | 782.98 | 314.78 | 68.82 | **57.33** *(32.0 standalone)* | — | `54.0 µs` *(31.5 standalone)* | **94–98%** | Deg-9 Chebyshev FMA throughput (`65,536` `f64` evals) |

### 3.2 Clang 23.1.5 (`clang++`) (`µs/frame`, lower is better)

| Mode & Workload | Upstream Shipped | Current PR #1 (`0162459a`) | Floor Portable Scalar | Floor Runtime AVX2 | Floor Runtime AVX-512 | Measured HW Roofline Floor | % of HW Floor (Best Native) | Speedup vs Upstream | Speedup vs PR #1 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `default_blend_adjust` `[rand]` | 34.143 | 24.289 | 22.793 | **15.043** | 17.295 | `13.1 µs` | **87%** | **2.27×** | **1.61×** |
| `default_blend_adjust` `[coh80]` | 32.461 | 25.731 | 24.321 | 16.523 | **13.820** | `12.5 µs` | **90%** | **2.35×** | **1.86×** |
| `default_blend_adjust` `[tile90]` | 31.772 | 22.654 | 23.131 | **4.664** | 4.732 | `4.0 µs` | **86%** | **6.81×** | **4.86×** |
| `noblend_adjust` `[rand]` | 12.549 | 12.882 | 12.661 | **11.379** | 12.997 | `11.5 µs` | **100%** | **1.10×** | **1.13×** |
| `noblend_adjust` `[coh80]` | 14.164 | 14.184 | 14.006 | **14.004** | 14.042 | `14.0 µs` | **100%** | **1.01×** | **1.01×** |
| `noblend_adjust` `[tile90]` | 14.099 | 14.227 | 14.012 | **13.956** | 14.100 | `14.0 µs` | **100%** | **1.01×** | **1.02×** |
| `blend_raw555` `[rand]` | 32.390 | 19.936 | 11.337 | 5.169 | **3.848** | `3.52 µs` | **91%** | **8.42×** | **5.18×** |
| `blend_raw555` `[coh80]` | 32.587 | 20.762 | 11.347 | 4.389 | **3.519** | `3.52 µs` | **100%** | **9.26×** | **5.90×** |
| `blend_raw555` `[tile90]` | 33.012 | 19.797 | 11.372 | 4.391 | **3.546** | `3.52 µs` | **99%** | **9.31×** | **5.58×** |
| `noblend_raw555` `[rand]` | 12.630 | 8.395 | 7.594 | 2.638 | **2.188** | `2.05 µs` | **94%** | **5.77×** | **3.84×** |
| `noblend_raw555` `[coh80]` | 14.219 | 10.287 | 7.585 | 2.619 | **2.210** | `2.05 µs` | **93%** | **6.43×** | **4.65×** |
| `noblend_raw555` `[tile90]` | 14.145 | 8.451 | 7.593 | 2.637 | **2.222** | `2.05 µs` | **92%** | **6.37×** | **3.80×** |
| `init_plus_frame0_adj` | 2310.08 | 653.72 | 198.09 | 73.10 | **55.44** | `54.0 µs` | **97%** | **41.67×** | **11.79×** |

### 3.3 Why Native C++ AVX-512 (`2.19–3.85 µs`) Beats Proved Rattle AVX-512 (`3.32–5.51 µs`) by ~1.5×
The proved Rattle `asm fn` kernels in `rattle_opt/avx512/` use 32-bit lane widening (`vpmovzxwd`: 16 pixels/ZMM, 2× unrolled = 32 px/iter) plus integer-domain `vpternlogd` (`0xEA`, `0x28`, `0xC0`), which is already **2.1×–2.7× faster** than proved Rattle AVX2 (`6.90 µs` / `14.87 µs`). The native C++ AVX-512 kernels push the final ~1.5× down to the L2 bandwidth ceiling by:
1. Processing 32 pixels/ZMM directly in **16-bit lanes** (`vpermt2w` + `vpternlogd`) for `noblend_raw555` and `blend_raw555` (halving vector shift uops).
2. Using `~vpavgb(~a, ~b)` (`vpavgb` + `vpternlogd`) instead of 32-bit SWAR `(a^b)&0xFFFEFEFE >> 1 + (a&b)`.

---

## 4. Proved Rattle AVX-512 `asm fn` Ceiling (`rattle_opt/avx512/`)

- **Targets:** `//avx512:gba_video_avx512`, `//avx512:gba_video_avx512_test`, `//avx512_bench:gba_avx512_bench`
- **Target ISA:** `processor = "x86-64-v4+vbmi2+vnni+vpopcntdq"`, `#![total]`, `proved = True`, **`0` axioms**, **`0` duplicates of `dsp_core`**, `SPDX-License-Identifier: GPL-3.0-only`.
- **Proved `asm fn` kernels** (all 2× unrolled = 32 px/iter, integer-domain `vpternlogd` avoiding FP domain crossings, clean `vzeroupper` epilogue):
  1. `apply_filter_raw_avx512`: **`3.316 µs/frame`** (vs `13.55–16.30 µs` upstream, `6.90 µs` Rattle AVX2) — `RawAvx512.antt`
  2. `apply_filter_blend_raw_cached_avx512`: **`5.508 µs/frame`** (vs `32.2–35.7 µs` upstream, `14.87 µs` Rattle AVX2) — `BlendRawAvx512.antt`
  3. `blend_pixels_slice_avx512`: **`3.875 µs/frame`** (quiet runs `3.216–3.460 µs/frame`) — `BlendSliceAvx512.antt`
- **Core bit-exactness lemmas (`BitLemmas.antt`):** Structural 32-bit induction proofs `ternlog_ea` (`(A & B) | C`), `ternlog_28` (`(A ^ B) & C`), `ternlog_c0` (`A & B`), packaged into `rgb555_ternlog_step` and `blend_ternlog_step`.
- **Verdict & Disassembly Audit:**
  - `bazel test --nocache_test_results //avx512:gba_video_avx512_test` → **PASSED** (`0` axioms).
  - `taskset -c 0 bazel-bin/avx512_bench/gba_avx512_bench` → **`PROVED_AVX512_PARITY diffs=0`**.
  - `objdump -d` → **`0` `ud2` instructions** in any proved kernel; confirmed `vpmovzxwd %ymm*, %zmm*` and `vpternlogd $0xea/$0x28/$0xc0`.
- **Rattle AVX-512 Planted-Bug Checks (2/2 REFUSED):**
  1. Mutating `vpternlogd` immediate `0xEA → 0xEB` in `apply_filter_raw_avx512`: **REFUSED** by `bazel test //avx512:gba_video_avx512_test`.
  2. Mutating SWAR mask `0xFFFEFEFE → 0xFFFEFEFC` in `apply_filter_blend_raw_cached_avx512`: **REFUSED** by `bazel test //avx512:gba_video_avx512_test`.

---

## 5. Verification, Cost & Safety Audit (`rattle_opt/scripts/check_floor.sh`)

Reproducible 10-gate verification command:
```bash
/home/offlineartisan/code/rattle-scratchpad/Mesen2-gba-headless/rattle_opt/scripts/check_floor.sh          # full verification (exit 0)
/home/offlineartisan/code/rattle-scratchpad/Mesen2-gba-headless/rattle_opt/scripts/check_floor.sh --bench  # + pinned CPU-0 roofline & multi-arm benchmark
```

| Gate | Status | Result |
|---|---|---|
| License, SPDX, Copyleft & Branch Isolation | **PASS** | `GPL-3.0-only` SPDX on every file in `rattle_opt/`; `/home/offlineartisan/rattle/proofs/` clean; PR #1 `perf/gba-video-filter-fast-path` untouched @ `0162459a`; `perf/gba-video-filter-fast-path-floor` (`13d5f6ad`) touches only `Core/GBA/GbaDefaultVideoFilter.{h,cpp}` (`+741/-48` vs `upstream/main`, `+630/-50` vs PR #1; `0` `rattle_opt/` files). |
| Zero-Axiom & `dup_scan.py` | **PASS** | `0` `axiom`/`unproved`/`proved=False`; `0` duplicates of `dsp_core`. |
| Bazel Proofs (`dsp_core`, `base`, `opt`, `avx512`) | **PASS** | All 4 test targets PASSED; `libgba_video_rattle.so` and `gba_avx512_bench` built; `0` `ud2` in kernels. |
| 7-Suite Oracle Parity & Direct FFI Parity (GCC & Clang × 3 tiers) | **PASS** | `0` differing SHA-256 digests across all 7 oracle suites on `scalar`, `avx2`, and `avx512` tiers for both GCC 16.2.1 & Clang 23.1.5; `0/38,400` pixel diffs and `0/32,768` palette diffs; `0` diffs across 13 boundary tail lengths (`0..38400`) vs `libgba_video_rattle.so`. |
| ASan + UBSan + LSan (`g++` & `clang++`) | **PASS** | `0` memory errors, `0` UB, `0` leaks. |
| Native Planted-Bug Suite (6/6 caught) | **PASS** | (1) AVX-512 `0x0707→0x0703`, (2) AVX2 `0x0707→0x0703`, (3) AVX-512 `vpavgb` inversion removed, (4) `ReconstructPrevFrameFromDirectArgb` removed on mid-stream switch, (5) Chebyshev `kCheb9C0` perturbed `+1e-4`, (6) AVX-512 masked gather lane 0 dropped — all 6 failed parity immediately. |
| Stack Frames (`g++ -fstack-usage`) | **PASS** | `ApplyFilter` `80 B`, `ApplyDirectRawAvx512` `8 B`, `ApplyDirectBlendCachedAvx512` `8 B`, `ApplyLutBlendCachedAvx512` `8 B`, `ApplyLutAvx512` `64 B`, `InitLookupTable` `1,696 B`, `InitGbaAdjustedPaletteAvx2` `1,408 B`, `InitGbaAdjustedPaletteAvx512` `2,048 B` (max `2,048 B` ≪ `32,768 B` limit). |
| Linked Code Size (`size`) | **PASS** | `oracle_up_g++` `.text = 72,636 B` → `oracle_fl_avx512_g++` `.text = 94,135 B` (`+21,499 B`), `.data` `+16 B`, `.bss` `+48 B`. Zero global `-march`/`-mavx*` flags; dispatch uses `__builtin_cpu_supports` + `__attribute__((__target__(...)))`. |
| ARM64 Linux (`zig c++` + `qemu-aarch64-static`) | **PASS (correctness only)** | `0` differing digests vs upstream under both default FP contraction and `-ffp-contract=off`; `0` diffs between default and `-ffp-contract=off`; `0` warnings. |
| WebAssembly (`zig c++ -target wasm32-wasi -Wall -Werror`) | **PASS (compiled only)** | Compiled cleanly with `0` warnings (`81,715 B` object). |
