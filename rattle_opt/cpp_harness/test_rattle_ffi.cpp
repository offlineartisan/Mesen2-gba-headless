// SPDX-License-Identifier: GPL-3.0-only
// Direct C++ FFI parity & pinned benchmark harness:
// Compares real Core/GBA/GbaDefaultVideoFilter.cpp (upstream or backport)
// against proved Rattle base & opt kernels in libgba_video_rattle.so.
#include "pch.h"
#include "mesen_stubs.h"
#include "GBA/GbaDefaultVideoFilter.h"
#include "GBA/GbaTypes.h"
#include "gba_video_rattle.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <vector>

static void build_adjusted_palette(std::vector<uint32_t>& pal) {
	pal.resize(0x8000);
	constexpr double lcdGamma = 4.0;
	constexpr double outGamma = 2.2;
	for(int rgb555 = 0; rgb555 < 0x8000; rgb555++) {
		uint8_t r = rgb555 & 0x1F;
		uint8_t g = (rgb555 >> 5) & 0x1F;
		uint8_t b = (rgb555 >> 10) & 0x1F;
		double lr = std::pow(r / 31.0, lcdGamma);
		double lg = std::pow(g / 31.0, lcdGamma);
		double lb = std::pow(b / 31.0, lcdGamma);
		r = (uint8_t)std::min<double>(std::pow((0 * lb + 50 * lg + 240 * lr) / 255, 1 / outGamma) * 0xFFFF / 280, 255);
		g = (uint8_t)std::min<double>(std::pow((30 * lb + 230 * lg + 10 * lr) / 255, 1 / outGamma) * 0xFFFF / 280, 255);
		b = (uint8_t)std::min<double>(std::pow((220 * lb + 10 * lg + 50 * lr) / 255, 1 / outGamma) * 0xFFFF / 280, 255);
		pal[rgb555] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
	}
}

static void fill_deterministic_frames(std::vector<uint16_t>& f0, std::vector<uint16_t>& f1, std::vector<uint16_t>& f2_coh) {
	constexpr size_t N = GbaConstants::PixelCount;
	f0.resize(N); f1.resize(N); f2_coh.resize(N);
	for(size_t i = 0; i < N; i++) {
		if(i < 32768) f0[i] = (uint16_t)(i | ((i & 1) ? 0x8000u : 0u));
		else f0[i] = (uint16_t)(((uint32_t)i * 2654435761u) >> 16);
	}
	uint64_t s = 0x9e3779b97f4a7c15ull;
	for(size_t i = 0; i < N; i++) {
		s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
		f1[i] = (uint16_t)((s * 2685821657736338717ull) >> 48);
	}
	f2_coh = f1;
	for(size_t i = 0; i < N; i++) {
		if((i % 5) == 0) {
			s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
			f2_coh[i] = (uint16_t)((s * 2685821657736338717ull) >> 48);
		}
	}
}

static double median_us(std::vector<double>& v) {
	std::sort(v.begin(), v.end());
	return v[v.size() / 2];
}

static size_t count_diffs(const uint32_t* a, const uint32_t* b, size_t n, const char* label) {
	size_t diffs = 0;
	for(size_t i = 0; i < n; i++) {
		if(a[i] != b[i]) {
			if(diffs < 3) {
				fprintf(stderr, "MISMATCH [%s] idx=%zu: got=0x%08x exp=0x%08x\n", label, i, a[i], b[i]);
			}
			diffs++;
		}
	}
	return diffs;
}

int main(int argc, char** argv) {
	bool runBench = true;
	const char* armLabel = "cpp-arm";
	for(int i = 1; i < argc; i++) {
		if(strcmp(argv[i], "--no-bench") == 0) runBench = false;
		else if(strncmp(argv[i], "--label=", 8) == 0) armLabel = argv[i] + 8;
	}

	constexpr size_t N = GbaConstants::PixelCount;
	std::vector<uint16_t> f0, f1, f2_coh;
	fill_deterministic_frames(f0, f1, f2_coh);
	std::vector<uint32_t> pal;
	build_adjusted_palette(pal);

	Emulator* emu = CreateStubEmulator();
	FrameInfo baseInfo { GbaConstants::ScreenWidth, GbaConstants::ScreenHeight };

	// 1. Tail-length boundary parity (0, 1, 2, 3, 4, 7, 8, 9, 15, 16, 17, 240, 38400)
	const size_t lengths[] = { 0, 1, 2, 3, 4, 7, 8, 9, 15, 16, 17, 240, N };
	for(size_t n : lengths) {
		std::vector<uint32_t> ob(n, 0xDEADBEEFu), oo(n, 0xDEADBEEFu);
		std::vector<uint16_t> pb(f0.begin(), f0.begin() + n), po(f0.begin(), f0.begin() + n);
		std::vector<uint32_t> pargb(n);
		for(size_t k = 0; k < n; k++) pargb[k] = pal[po[k] & 0x7FFFu];

		gba_video_apply_raw_base(f1.data(), f1.size(), ob.data(), ob.size(), n);
		gba_video_apply_raw_opt(f1.data(), f1.size(), oo.data(), oo.size(), n);
		if(count_diffs(oo.data(), ob.data(), n, "tail_raw") != 0) return 1;

		gba_video_apply_blend_raw_base(f1.data(), f1.size(), pb.data(), pb.size(), ob.data(), ob.size(), n);
		gba_video_apply_blend_raw_opt(f1.data(), f1.size(), po.data(), po.size(), oo.data(), oo.size(), n);
		if(count_diffs(oo.data(), ob.data(), n, "tail_blend_raw") != 0) return 1;
		if(pb != po) { fprintf(stderr, "MISMATCH tail_blend_raw prev n=%zu\n", n); return 1; }

		gba_video_apply_lut_base(f1.data(), f1.size(), pal.data(), pal.size(), ob.data(), ob.size(), n);
		gba_video_apply_lut_opt(f1.data(), f1.size(), pal.data(), pal.size(), oo.data(), oo.size(), n);
		if(count_diffs(oo.data(), ob.data(), n, "tail_lut") != 0) return 1;

		pb.assign(f0.begin(), f0.begin() + n);
		po.assign(f0.begin(), f0.begin() + n);
		for(size_t k = 0; k < n; k++) pargb[k] = pal[po[k] & 0x7FFFu];
		gba_video_apply_blend_lut_base(f1.data(), f1.size(), pb.data(), pb.size(), pal.data(), pal.size(), ob.data(), ob.size(), n);
		gba_video_apply_blend_lut_cached_opt(f1.data(), f1.size(), po.data(), po.size(), pargb.data(), pargb.size(), pal.data(), pal.size(), oo.data(), oo.size(), n);
		if(count_diffs(oo.data(), ob.data(), n, "tail_blend_lut") != 0) return 1;
		if(pb != po) { fprintf(stderr, "MISMATCH tail_blend_lut prev n=%zu\n", n); return 1; }
		for(size_t k = 0; k < n; k++) {
			if(pargb[k] != pal[po[k] & 0x7FFFu]) { fprintf(stderr, "MISMATCH cache_inv n=%zu k=%zu\n", n, k); return 1; }
		}
	}

	// 2. Full 3-frame parity: Real Mesen2 GbaDefaultVideoFilter vs rattle-base vs rattle-opt
	auto verify_mode = [&](const char* name, bool blend, bool adjust) -> bool {
		auto& st = GetStubHostState();
		st.gbaCfg = GbaConfig {};
		st.videoCfg = VideoConfig {};
		st.gbaCfg.BlendFrames = blend;
		st.gbaCfg.GbaAdjustColors = adjust;

		GbaDefaultVideoFilter filter(emu);
		filter.SetBaseFrameInfo(baseInfo);

		std::vector<uint16_t> prevBase(N, 0), prevOpt(N, 0);
		std::vector<uint32_t> prevArgb(N, pal[0]);
		std::vector<uint32_t> outBase(N), outOpt(N);

		const std::vector<uint16_t>* frames[3] = { &f0, &f1, &f2_coh };
		for(int fi = 0; fi < 3; fi++) {
			const auto& fr = *frames[fi];
			filter.SendFrame(const_cast<uint16_t*>(fr.data()), (uint32_t)fi, 0, nullptr, false);
			const uint32_t* outCpp = filter.GetOutputBuffer();

			if(!blend && !adjust) {
				gba_video_apply_raw_base(fr.data(), N, outBase.data(), N, N);
				gba_video_apply_raw_opt(fr.data(), N, outOpt.data(), N, N);
			} else if(blend && !adjust) {
				gba_video_apply_blend_raw_base(fr.data(), N, prevBase.data(), N, outBase.data(), N, N);
				gba_video_apply_blend_raw_opt(fr.data(), N, prevOpt.data(), N, outOpt.data(), N, N);
			} else if(!blend && adjust) {
				gba_video_apply_lut_base(fr.data(), N, pal.data(), pal.size(), outBase.data(), N, N);
				gba_video_apply_lut_opt(fr.data(), N, pal.data(), pal.size(), outOpt.data(), N, N);
			} else {
				gba_video_apply_blend_lut_base(fr.data(), N, prevBase.data(), N, pal.data(), pal.size(), outBase.data(), N, N);
				gba_video_apply_blend_lut_cached_opt(fr.data(), N, prevOpt.data(), N, prevArgb.data(), N, pal.data(), pal.size(), outOpt.data(), N, N);
			}

			if(count_diffs(outCpp, outBase.data(), N, name) != 0) return false;
			if(count_diffs(outCpp, outOpt.data(), N, name) != 0) return false;
		}
		return true;
	};

	if(!verify_mode("default_blend_adjust", true, true)) return 1;
	if(!verify_mode("noblend_adjust", false, true)) return 1;
	if(!verify_mode("blend_raw555", true, false)) return 1;
	if(!verify_mode("noblend_raw555", false, false)) return 1;

	printf("FFI PARITY PASS [%s]: 0/38400 diffs across all 4 modes x 3 frames + 13 tail lengths (Regime A, 0 LSB)\n", armLabel);

	if(!runBench) {
		DestroyStubEmulator(emu);
		return 0;
	}

	constexpr int WARMUP = 100;
	constexpr int ROUNDS = 30;
	constexpr int F_PER_R = 200;

	printf("\n=== MULTI-ARM PINNED BENCHMARK [%s vs rattle-base vs rattle-opt] (us/frame, 30 rounds x 200 frames) ===\n", armLabel);
	struct ModeCfg { const char* name; bool blend; bool adjust; };
	const ModeCfg modes[4] = {
		{ "default_blend_adjust", true, true },
		{ "noblend_adjust", false, true },
		{ "blend_raw555", true, false },
		{ "noblend_raw555", false, false },
	};

	for(const auto& m : modes) {
		auto& st = GetStubHostState();
		st.gbaCfg = GbaConfig {};
		st.videoCfg = VideoConfig {};
		st.gbaCfg.BlendFrames = m.blend;
		st.gbaCfg.GbaAdjustColors = m.adjust;

		GbaDefaultVideoFilter filter(emu);
		filter.SetBaseFrameInfo(baseInfo);
		filter.SendFrame(f0.data(), 0, 0, nullptr, false);

		std::vector<uint16_t> prevB(N, 0), prevO(N, 0);
		std::vector<uint32_t> prevArgb(N, pal[0]), outB(N), outO(N);

		auto run_cpp = [&](const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) -> double {
			uint32_t sink = 0;
			for(int w = 0; w < WARMUP; w++) {
				filter.ApplyFilter(const_cast<uint16_t*>((w & 1) ? b.data() : a.data()));
				sink ^= filter.GetOutputBuffer()[w & 0xFF];
			}
			std::vector<double> ts; ts.reserve(ROUNDS);
			for(int r = 0; r < ROUNDS; r++) {
				auto t0 = std::chrono::steady_clock::now();
				for(int f = 0; f < F_PER_R; f++) {
					filter.ApplyFilter(const_cast<uint16_t*>((f & 1) ? b.data() : a.data()));
					sink ^= filter.GetOutputBuffer()[f & 0xFF];
				}
				auto t1 = std::chrono::steady_clock::now();
				ts.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count() / F_PER_R);
			}
			if(sink == 0x12345678u) printf(" ");
			return median_us(ts);
		};

		auto run_rattle = [&](bool opt, const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) -> double {
			uint32_t sink = 0;
			auto call = [&](const std::vector<uint16_t>& fr) {
				if(!m.blend && !m.adjust) {
					if(!opt) gba_video_apply_raw_base(fr.data(), N, outB.data(), N, N);
					else     gba_video_apply_raw_opt(fr.data(), N, outO.data(), N, N);
				} else if(m.blend && !m.adjust) {
					if(!opt) gba_video_apply_blend_raw_base(fr.data(), N, prevB.data(), N, outB.data(), N, N);
					else     gba_video_apply_blend_raw_opt(fr.data(), N, prevO.data(), N, outO.data(), N, N);
				} else if(!m.blend && m.adjust) {
					if(!opt) gba_video_apply_lut_base(fr.data(), N, pal.data(), pal.size(), outB.data(), N, N);
					else     gba_video_apply_lut_opt(fr.data(), N, pal.data(), pal.size(), outO.data(), N, N);
				} else {
					if(!opt) gba_video_apply_blend_lut_base(fr.data(), N, prevB.data(), N, pal.data(), pal.size(), outB.data(), N, N);
					else     gba_video_apply_blend_lut_cached_opt(fr.data(), N, prevO.data(), N, prevArgb.data(), N, pal.data(), pal.size(), outO.data(), N, N);
				}
			};
			for(int w = 0; w < WARMUP; w++) {
				call((w & 1) ? b : a);
				sink ^= (opt ? outO : outB)[w & 0xFF];
			}
			std::vector<double> ts; ts.reserve(ROUNDS);
			for(int r = 0; r < ROUNDS; r++) {
				auto t0 = std::chrono::steady_clock::now();
				for(int f = 0; f < F_PER_R; f++) {
					call((f & 1) ? b : a);
					sink ^= (opt ? outO : outB)[f & 0xFF];
				}
				auto t1 = std::chrono::steady_clock::now();
				ts.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count() / F_PER_R);
			}
			if(sink == 0x12345678u) printf(" ");
			return median_us(ts);
		};

		double cRand = run_cpp(f0, f1);
		double rbRand = run_rattle(false, f0, f1);
		double roRand = run_rattle(true, f0, f1);
		double cCoh = run_cpp(f1, f2_coh);
		double rbCoh = run_rattle(false, f1, f2_coh);
		double roCoh = run_rattle(true, f1, f2_coh);

		printf("  %-22s [rand] %s=%7.3f  rattle-base=%7.3f  rattle-opt=%7.3f us\n",
			m.name, armLabel, cRand, rbRand, roRand);
		printf("  %-22s [coh80] %s=%7.3f  rattle-base=%7.3f  rattle-opt=%7.3f us\n",
			"", armLabel, cCoh, rbCoh, roCoh);
	}

	DestroyStubEmulator(emu);
	return 0;
}
