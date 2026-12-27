# Target Sheet: `mechanize-work/Mesen2-gba-headless` (`GbaDefaultVideoFilter`)

<!-- SPDX-License-Identifier: GPL-3.0-only -->

## 1. Repository & Upstream Policy

- **Upstream repository:** `https://github.com/mechanize-work/Mesen2-gba-headless` (fork of `https://github.com/NovaSquirrel/Mesen2`, commit `bcfdd2543d27da60145bff01ebfbafa0a97a94fc`)
- **Direct fork:** `https://github.com/offlineartisan/Mesen2-gba-headless`
- **PR base branch:** `main` (`upstream/main`)
- **Topic branch naming:** `perf/gba-video-filter-fast-path` (clean native C++ backport, zero `rattle_opt/` files); `rattle-opt` (strictly local private proof/harness branch)
- **Language standard & build flags:** C++17 (`--std=c++17`), `-O3 -fPIC -Wall`, headless builds add `-DMESEN_HEADLESS -fno-rtti`; desktop `makefile` uses `clang++` by default (`USE_GCC=true` for `g++`), optional `-flto=thin` / `-flto=auto` (`-DHAVE_LTO`), optional `-fsanitize=address`.
- **Formatter / style:** `.editorconfig` present (tabs for indentation, Allman braces for classes/functions, K&R braces for control statements, `uint8_t`/`uint16_t`/`uint32_t` fixed-width types, `_camelCase` private members, `PascalCase` methods). No CI formatter gate.
- **CI workflows:** `.github/workflows/build.yml` (upstream desktop Mesen2 matrix: Windows MSVC, Linux x64/arm64 GCC & Clang, macOS x64/arm64 Clang; headless Emscripten WASM build is external in `gba-eval/reference/build-mesen.sh`).
- **Work in flight:** `gh pr list --repo mechanize-work/Mesen2-gba-headless --state all` returned `[]` (no open or recently merged PRs touching `Core/GBA/GbaDefaultVideoFilter.*`).

### License & Copyleft Boundary

- **Root license:** `GPL-3.0-only` (`LICENSE`, `MODIFICATIONS.md` line 3: "redistributed under GPL-3.0-only").
- **Per-file header audit of touched/inspected files:**
  - `Core/GBA/GbaDefaultVideoFilter.h`: no separate header; inherits repo `GPL-3.0-only`.
  - `Core/GBA/GbaDefaultVideoFilter.cpp`: no separate license header; line 40 notes `//Adjust colors to simulate LCD screen (uses the same formula as Ares)` (mathematical gamma formula); inherits repo `GPL-3.0-only`.
  - `Core/Shared/ColorUtilities.h`: no separate header; inherits repo `GPL-3.0-only`.
  - `Core/Shared/Video/BaseVideoFilter.{h,cpp}`: no separate header; inherits repo `GPL-3.0-only`.
  - Excluded non-GBA/dead/mixed files: `Utilities/Audio/blip_buf.{h,cpp}` (LGPL-2.1+, dead code with 0 callers in `Core/`), `Utilities/Audio/HermiteResampler.{h,cpp}` (Paul Bourke attribution, bypassed under `-DMESEN_HEADLESS`).
- **Effective `rattle_opt/` license:** `GPL-3.0-only` (consuming MIT `@rattle_dsp_proofs//dsp_core` and Apache-2.0 `@rattle` one-way only; `rattle_opt/LICENSE`, `rattle_opt/NOTICE`, and SPDX headers on every file inside `rattle_opt/`).
- **Distribution policy:** Branch `rattle-opt` is kept **strictly local and private** (never pushed to GitHub).
- **Copyleft isolation invariant:** No code, specs, constants, or test vectors from this fork may be copied into `$RATTLE_DSP/proofs/dsp_core/`. `$RATTLE_DSP` is never edited in this session.

---

## 2. Intended Execution Environments & Build Matrix

| Target / Preset | Hot-Path Backend | Compiler / Arch | Default FP Contraction | Stack Constraints | Verification Method |
|---|---|---|---|---|---|
| Linux x86-64 Headless (`-DMESEN_HEADLESS -O3 -fno-rtti`) | `GbaDefaultVideoFilter::ApplyFilter` (scalar/auto-vec C++) | GCC 16.2.1 & Clang 23.1.5 / x86-64 (Ryzen 9 7900X3D, AVX2/AVX-512) | GCC `-ffp-contract=fast` (C++), Clang `-ffp-contract=on` (no FP in pixel loop; FP only in `InitLookupTable`) | Standard Linux thread stack; keep frames ≤ 4 KB | **Run (native)** + ASan/UBSan + pinned CPU-0 bench |
| Linux ARM64 (`aarch64-linux-musl`) | `GbaDefaultVideoFilter::ApplyFilter` (scalar/NEON auto-vec) | Zig C++ 0.17.1 (Clang/LLVM) / aarch64 | Default ON (`fmadd` in `InitLookupTable`) & `-ffp-contract=off` audited separately | Standard Linux thread stack | **Run (emulated via `qemu-aarch64-static`, correctness only)** |
| macOS Apple Silicon (ARM64) | `GbaDefaultVideoFilter::ApplyFilter` | Apple Clang / arm64 | Default ON (`-ffp-contract=on`) | Standard macOS stack | **Linked hardware (optional)** or emulated ARM64 |
| WebAssembly (`wasm32` / Emscripten in `gba-eval`) | `GbaDefaultVideoFilter::ApplyFilter` (compiled to WASM) | Emscripten (`em++`, Clang/LLVM wasm32); locally compile-checked with `zig c++ -target wasm32-wasi -O3` | Clang default | Tight WASM linear stack (typically 64 KB) — zero large stack arrays! | **Compiled only (`zig c++ -target wasm32-wasi -O3` on pure kernel + WASI stub)** |

---

## 3. Configuration Options

| Option | Default (`SettingTypes.h`) | Effect on output | Effect on speed or memory | Upstream tests |
|---|---|---|---|---|
| `GbaConfig::BlendFrames` | `true` | Blends current frame ARGB with previous frame ARGB (`BlendPixels`) | Upstream does 2× 128 KB LUT lookups/pixel + 76.8 KB `std::copy` | None in repo (verified by our harness) |
| `GbaConfig::GbaAdjustColors` | `true` | Applies Ares-style LCD gamma 4.0→2.2 color matrix via 32,768-entry `_calculatedPalette` | `InitLookupTable` runs 196,608 `std::pow` calls; `ApplyFilter` reads 128 KB LUT | None in repo (verified by our harness) |
| `VideoConfig::Hue/Saturation/Brightness/Contrast` | `0.0` | Applies YIQ color transform inside `InitLookupTable` when any is non-zero | Disables direct RGB555 bit-expansion fast path; uses `_calculatedPalette` | None in repo (verified by our harness) |
| `-DMESEN_HEADLESS` | On in `gba-eval` headless builds | Bypasses `SoundMixer` resampler/EQ/reverb; **still runs** `GbaPpu::SendFrame` → `VideoDecoder::DecodeFrame` → `GbaDefaultVideoFilter::ApplyFilter` | `ApplyFilter` executes every frame (38,400 pixels/frame) | None in repo |
| `-fno-rtti` | On in headless/WASM builds | Disables C++ RTTI | Must compile cleanly without RTTI | Checked in our build matrix |

**Default configuration (headline):** `BlendFrames = true`, `GbaAdjustColors = true`, `Hue = Saturation = Brightness = Contrast = 0.0`, `-DMESEN_HEADLESS -O3 -fno-rtti`.
**Full matrix tested & benchmarked:** All 4 combinations of `BlendFrames ∈ {true, false}` × `GbaAdjustColors ∈ {true, false}` (with default color options), plus non-zero `Hue/Saturation/Brightness/Contrast` LUT path, mid-stream setting toggles, and `InitLookupTable()`.

---

## 4. Shipped-Build Impact Truth Table

| File / Routine | Runs in `-DMESEN_HEADLESS` (native & WASM)? | Runs in desktop GBA build? | Notes |
|---|---|---|---|
| `Core/GBA/GbaDefaultVideoFilter.cpp` (`ApplyFilter`, `InitLookupTable`) | **YES — every single frame** (38,400 pixels/frame via `GbaPpu::SendFrame` → `VideoDecoder::DecodeFrame`) | **YES — every single frame** | **Selected target.** Commit `4bffd806` explicitly exposes `VideoDecoder::GetFilter()` for headless framebuffer readback. |
| `Utilities/Audio/HermiteResampler.cpp` | **NO — bypassed** (`SoundMixer.cpp:103-110` returns early under `#ifdef MESEN_HEADLESS`) | Yes | Excluded: does not execute in shipped headless builds. |
| `Utilities/Audio/blip_buf.cpp` | **NO — dead code** (0 callers in `Core/`) | **NO — dead code** | Excluded: non-GBA cores were stripped; `GbaApu` uses `OnePoleLowPassFilter`. |
| `Core/GBA/APU/GbaApu.cpp` | Yes (~548–1096 samples/frame) | Yes | Out of scope for this PR (keep focused on one cohesive video-filter topic). |

---

## 5. Numerical & Cross-Backend API Contract

- **Pixel pipeline (`ApplyFilter`, `BlendPixels`, raw RGB555→ARGB8888, LUT lookup + frame blend):** **Regime A (Exact integer / bit-exact `0 LSB`)**.
  - Every `uint32_t` output pixel must match the unmodified upstream `GbaDefaultVideoFilter::ApplyFilter` **bit-for-bit (`0` differing pixels, `0` LSB)** across all 4 configurations and all edge cases.
  - Independent reference: exact mathematical specification in `uint64_t` / `ℤ`:
    - `Convert5BitTo8Bit(c) = c * 8 + c / 4` (for `0 ≤ c < 32`), identical to `(c << 3) | (c >> 2)` and `(c << 3) + (c >> 2)`.
    - `BlendPixels(a, b)`: for ARGB channels with alpha=`0xFF`, exact per-channel `floor((ch_a + ch_b) / 2)`; for arbitrary `uint32_t`, exact `(((a ^ b) & 0xFFFEFEFEu) >> 1) + (a & b)`.
- **Palette initialization (`InitLookupTable` with `GbaAdjustColors = true`):** **Regime B (`0 ULP` / `0` differing palette entries under `-ffp-contract=off`, plus separate ARM64 default contraction audit)**.
  - Precomputing `lin[i] = std::pow(i / 31.0, 4.0)` for `i ∈ 0..31` and `adjR[r][g]` (exploiting exact IEEE-754 `0 * lb == 0.0` for finite `lb >= 0`) executes the **exact same IEEE-754 operations** as upstream, guaranteeing 0 differing entries across all 32,768 RGB555 colors.

---

## 6. Stack Frame Budget

Measured baseline with `g++ 16.2.1 -std=c++17 -O3 -fno-rtti -DMESEN_HEADLESS -fstack-usage -c Core/GBA/GbaDefaultVideoFilter.cpp`:

| Function | Baseline Frame (bytes) | Budget Limit |
|---|---|---|
| `GbaDefaultVideoFilter::ApplyFilter(uint16_t*)` | 32 | Hard fail > 32 KB; target ≤ 256 B (WASM-safe!) |
| `GbaDefaultVideoFilter::InitLookupTable()` | 304 | Target ≤ 2 KB (32-entry `double[32]` = 256 B + `uint8_t[32][32]` = 1024 B) |
| `GbaDefaultVideoFilter::OnBeforeApplyFilter()` | 240 | Target ≤ 512 B |
| `GbaDefaultVideoFilter::GbaDefaultVideoFilter(Emulator*)` | 32 | Target ≤ 128 B |

---

## 7. Role of Rattle on Each Target

- **x86-64 Linux (`rattle_opt/`):** Proved `#![total]`, `proved = True`, `0`-axiom Rattle `base` (exact scalar model) and `opt` (AVX2 `u32x8` SIMD + cached-ARGB single-pass) kernels compiled into `libgba_video_rattle.so` and verified via direct C++ FFI against real Mesen2 `GbaDefaultVideoFilter.cpp`.
- **x86-64 / ARM64 / macOS / WASM (clean native topic branch `perf/gba-video-filter-fast-path`):** Ships clean, idiomatic C++17 in `Core/GBA/GbaDefaultVideoFilter.{h,cpp}` with zero Rattle headers, zero Bazel files, and zero architecture-specific intrinsics (auto-vectorizable across x86-64 AVX2, ARM64 NEON, and WASM SIMD128). Rattle proofs cover only the x86-64 Linux Rattle kernels in `rattle_opt/`, never the C++ backport.
