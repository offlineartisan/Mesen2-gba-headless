// SPDX-License-Identifier: GPL-3.0-only
// Pinned CPU-0 floor benchmark for real Core/GBA/GbaDefaultVideoFilter.cpp
// Measures all 5 modes across rand (f0<->f1), coh80 (f1<->f2, scattered 20%),
// tile90 (realistic 90% static 16px spans), plus startup+frame0 & InitLookupTable.
#include "pch.h"
#include "mesen_stubs.h"
#include "GBA/GbaDefaultVideoFilter.h"
#include "GBA/GbaTypes.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

static inline uint64_t now_ns() {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static double median(std::vector<double>& v) {
	std::sort(v.begin(), v.end());
	return v[v.size() / 2];
}

int main(int argc, char** argv) {
	const char* label = (argc > 1) ? argv[1] : "arm";
	constexpr size_t N = GbaConstants::PixelCount;
	std::vector<uint16_t> f0(N), f1(N), f2(N), f_tile90(N);

	for(size_t i = 0; i < N; i++) {
		f0[i] = (i < 32768) ? (uint16_t)(i | ((i & 1) ? 0x8000u : 0u))
		                    : (uint16_t)(((uint32_t)i * 2654435761u) >> 16);
	}
	uint64_t s = 0x9e3779b97f4a7c15ull;
	auto rng = [&]() -> uint64_t { s ^= s >> 12; s ^= s << 25; s ^= s >> 27; return s * 2685821657736338717ull; };
	for(size_t i = 0; i < N; i++) f1[i] = (uint16_t)(rng() >> 48);
	f2 = f1;
	for(size_t i = 0; i < N; i++) if((i % 5) == 0) f2[i] = (uint16_t)(rng() >> 48);
	f_tile90 = f1;
	for(size_t i = 0; i < N; i += 160) {
		for(size_t k = 0; k < 16 && i + k < N; k++) f_tile90[i + k] = (uint16_t)(rng() >> 48);
	}

	Emulator* emu = CreateStubEmulator();
	FrameInfo baseInfo { GbaConstants::ScreenWidth, GbaConstants::ScreenHeight };
	constexpr int WARMUP = 100, ROUNDS = 30, F_PER_R = 200;

	struct Mode { const char* name; bool blend; bool adjust; };
	const Mode modes[4] = {
		{ "default_blend_adjust", true, true },
		{ "noblend_adjust", false, true },
		{ "blend_raw555", true, false },
		{ "noblend_raw555", false, false },
	};

	volatile uint32_t sink = 0;
	printf("=== ARM: %s ===\n", label);
	for(const auto& m : modes) {
		auto& st = GetStubHostState();
		st.gbaCfg = GbaConfig {};
		st.videoCfg = VideoConfig {};
		st.gbaCfg.BlendFrames = m.blend;
		st.gbaCfg.GbaAdjustColors = m.adjust;

		GbaDefaultVideoFilter filter(emu);
		filter.SetBaseFrameInfo(baseInfo);
		filter.SendFrame(f0.data(), 0, 0, nullptr, false);

		auto run_pair = [&](std::vector<uint16_t>& a, std::vector<uint16_t>& b) -> double {
			for(int w = 0; w < WARMUP; w++) {
				filter.ApplyFilter((w & 1) ? b.data() : a.data());
				sink ^= filter.GetOutputBuffer()[w & 0xFF];
			}
			std::vector<double> ts; ts.reserve(ROUNDS);
			for(int r = 0; r < ROUNDS; r++) {
				uint64_t t0 = now_ns();
				for(int f = 0; f < F_PER_R; f++) {
					filter.ApplyFilter((f & 1) ? b.data() : a.data());
					sink ^= filter.GetOutputBuffer()[f & 0xFF];
				}
				uint64_t t1 = now_ns();
				ts.push_back((double)(t1 - t0) / (1000.0 * F_PER_R));
			}
			return median(ts);
		};

		double tRand = run_pair(f0, f1);
		double tCoh  = run_pair(f1, f2);
		double tTile = run_pair(f1, f_tile90);
		printf("  %-22s | rand=%7.3f | coh80=%7.3f | tile90=%7.3f us/frame\n", m.name, tRand, tCoh, tTile);
	}

	// Startup + frame 0 (GbaAdjustColors=true, BlendFrames=true)
	{
		auto& st = GetStubHostState();
		st.gbaCfg = GbaConfig {};
		st.videoCfg = VideoConfig {};
		st.gbaCfg.BlendFrames = true;
		st.gbaCfg.GbaAdjustColors = true;
		std::vector<double> ts;
		for(int r = 0; r < 30; r++) {
			uint64_t t0 = now_ns();
			GbaDefaultVideoFilter filter(emu);
			filter.SetBaseFrameInfo(baseInfo);
			filter.SendFrame(f0.data(), 0, 0, nullptr, false);
			uint64_t t1 = now_ns();
			sink ^= filter.GetOutputBuffer()[12345];
			ts.push_back((double)(t1 - t0) / 1000.0);
		}
		printf("  %-22s | startup+frame0=%8.2f us\n", "init_plus_frame0_adj", median(ts));
	}

	if(sink == 0x12345678u) printf(" ");
	DestroyStubEmulator(emu);
	return 0;
}
