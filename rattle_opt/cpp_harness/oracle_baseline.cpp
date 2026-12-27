// SPDX-License-Identifier: GPL-3.0-only
// Step 1 Oracle Freezer + Independent Reference Checker + Pinned Baseline Benchmark
// Links directly against real Core/GBA/GbaDefaultVideoFilter.cpp + BaseVideoFilter.cpp.
#include "pch.h"
#include "mesen_stubs.h"
#include "GBA/GbaDefaultVideoFilter.h"
#include "GBA/GbaTypes.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <vector>

struct Sha256 {
	uint32_t h[8] = {
		0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
		0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
	};
	uint8_t buf[64] = {};
	size_t bufLen = 0;
	uint64_t totalBits = 0;

	static uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

	void compress(const uint8_t b[64]) {
		static constexpr uint32_t k[64] = {
			0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
			0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
			0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
			0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
			0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
			0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
			0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
			0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
		};
		uint32_t w[64];
		for(int i = 0; i < 16; i++) {
			w[i] = ((uint32_t)b[i*4] << 24) | ((uint32_t)b[i*4+1] << 16) | ((uint32_t)b[i*4+2] << 8) | b[i*4+3];
		}
		for(int i = 16; i < 64; i++) {
			uint32_t s0 = rotr(w[i-15], 7) ^ rotr(w[i-15], 18) ^ (w[i-15] >> 3);
			uint32_t s1 = rotr(w[i-2], 17) ^ rotr(w[i-2], 19) ^ (w[i-2] >> 10);
			w[i] = w[i-16] + s0 + w[i-7] + s1;
		}
		uint32_t a=h[0],bb=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
		for(int i = 0; i < 64; i++) {
			uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
			uint32_t ch = (e & f) ^ ((~e) & g);
			uint32_t t1 = hh + S1 + ch + k[i] + w[i];
			uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
			uint32_t maj = (a & bb) ^ (a & c) ^ (bb & c);
			uint32_t t2 = S0 + maj;
			hh=g; g=f; f=e; e=d+t1; d=c; c=bb; bb=a; a=t1+t2;
		}
		h[0]+=a; h[1]+=bb; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
	}

	void update(const void* data, size_t len) {
		const uint8_t* p = (const uint8_t*)data;
		totalBits += (uint64_t)len * 8;
		while(len > 0) {
			size_t take = std::min(len, 64 - bufLen);
			memcpy(buf + bufLen, p, take);
			bufLen += take; p += take; len -= take;
			if(bufLen == 64) { compress(buf); bufLen = 0; }
		}
	}

	void finish(char outHex[65]) {
		buf[bufLen++] = 0x80;
		if(bufLen > 56) {
			memset(buf + bufLen, 0, 64 - bufLen);
			compress(buf);
			bufLen = 0;
		}
		memset(buf + bufLen, 0, 56 - bufLen);
		for(int i = 0; i < 8; i++) buf[56 + i] = (uint8_t)(totalBits >> (56 - 8*i));
		compress(buf);
		for(int i = 0; i < 8; i++) std::snprintf(outHex + i*8, 9, "%08x", h[i]);
		outHex[64] = '\0';
	}
};

// Independent exact mathematical reference (ℤ arithmetic)
static uint32_t ref_rgb555_to_argb(uint16_t raw) {
	uint32_t p = raw & 0x7FFFu;
	uint32_t r5 = p & 0x1Fu;
	uint32_t g5 = (p >> 5) & 0x1Fu;
	uint32_t b5 = (p >> 10) & 0x1Fu;
	uint32_t r8 = (r5 * 8u) + (r5 / 4u);
	uint32_t g8 = (g5 * 8u) + (g5 / 4u);
	uint32_t b8 = (b5 * 8u) + (b5 / 4u);
	return 0xFF000000u | (r8 << 16) | (g8 << 8) | b8;
}

static uint32_t ref_blend_exact(uint32_t a, uint32_t b) {
	uint32_t aA = (a >> 24) & 0xFFu, bA = (b >> 24) & 0xFFu;
	uint32_t aR = (a >> 16) & 0xFFu, bR = (b >> 16) & 0xFFu;
	uint32_t aG = (a >>  8) & 0xFFu, bG = (b >>  8) & 0xFFu;
	uint32_t aB = (a      ) & 0xFFu, bB = (b      ) & 0xFFu;
	return (((aA + bA) / 2u) << 24) | (((aR + bR) / 2u) << 16) |
	       (((aG + bG) / 2u) <<  8) |  ((aB + bB) / 2u);
}

static void fill_deterministic_frames(std::vector<uint16_t>& f0, std::vector<uint16_t>& f1, std::vector<uint16_t>& f2_coherent) {
	constexpr size_t N = GbaConstants::PixelCount;
	f0.resize(N); f1.resize(N); f2_coherent.resize(N);
	// Frame 0: covers ALL 32,768 RGB555 values + bit-15 set values + extremes
	for(size_t i = 0; i < N; i++) {
		if(i < 32768) {
			f0[i] = (uint16_t)(i | ((i & 1) ? 0x8000u : 0u));
		} else {
			uint32_t x = (uint32_t)i * 2654435761u;
			f0[i] = (uint16_t)(x >> 16);
		}
	}
	// Frame 1: pseudo-random full-screen change (0% temporal coherence)
	uint64_t s = 0x9e3779b97f4a7c15ull;
	for(size_t i = 0; i < N; i++) {
		s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
		f1[i] = (uint16_t)((s * 2685821657736338717ull) >> 48);
	}
	// Frame 2: realistic GBA gameplay frame (~80% unchanged from Frame 1)
	f2_coherent = f1;
	for(size_t i = 0; i < N; i++) {
		if((i % 5) == 0) {
			s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
			f2_coherent[i] = (uint16_t)((s * 2685821657736338717ull) >> 48);
		}
	}
}

static void hash_u32_buf(const uint32_t* buf, size_t n, char outHex[65]) {
	Sha256 sha;
	// Little-endian canonical bytes
	std::vector<uint8_t> bytes(n * 4);
	for(size_t i = 0; i < n; i++) {
		uint32_t v = buf[i];
		bytes[i*4 + 0] = (uint8_t)(v & 0xFF);
		bytes[i*4 + 1] = (uint8_t)((v >> 8) & 0xFF);
		bytes[i*4 + 2] = (uint8_t)((v >> 16) & 0xFF);
		bytes[i*4 + 3] = (uint8_t)((v >> 24) & 0xFF);
	}
	sha.update(bytes.data(), bytes.size());
	sha.finish(outHex);
}

static double median_us(std::vector<double>& v) {
	std::sort(v.begin(), v.end());
	return v[v.size() / 2];
}

struct CaseSpec {
	const char* name;
	bool blendFrames;
	bool adjustColors;
	double hue;
	double saturation;
	double brightness;
	double contrast;
};

int main(int argc, char** argv) {
	bool runBench = true;
	for(int i = 1; i < argc; i++) {
		if(strcmp(argv[i], "--no-bench") == 0) runBench = false;
	}

	std::vector<uint16_t> f0, f1, f2_coherent;
	fill_deterministic_frames(f0, f1, f2_coherent);
	constexpr size_t N = GbaConstants::PixelCount;
	FrameInfo baseInfo { GbaConstants::ScreenWidth, GbaConstants::ScreenHeight };

	Emulator* emu = CreateStubEmulator();

	const CaseSpec cases[] = {
		{ "default_blend_adjust",     true,  true,  0.0,  0.0,  0.0,  0.0 },
		{ "noblend_adjust",           false, true,  0.0,  0.0,  0.0,  0.0 },
		{ "blend_raw555",             true,  false, 0.0,  0.0,  0.0,  0.0 },
		{ "noblend_raw555",           false, false, 0.0,  0.0,  0.0,  0.0 },
		{ "blend_adjust_coloropts",   true,  true,  0.15, 0.25, 0.10, 0.20 },
		{ "noblend_raw555_coloropts", false, false, 0.10, -0.2, 0.05, 0.15 },
	};

	printf("=== ORACLE DIGESTS (3-frame sequence: f0_all32k, f1_random, f2_coherent80) ===\n");
	for(const auto& c : cases) {
		auto& st = GetStubHostState();
		st.gbaCfg = GbaConfig {};
		st.videoCfg = VideoConfig {};
		st.gbaCfg.BlendFrames = c.blendFrames;
		st.gbaCfg.GbaAdjustColors = c.adjustColors;
		st.videoCfg.Hue = c.hue;
		st.videoCfg.Saturation = c.saturation;
		st.videoCfg.Brightness = c.brightness;
		st.videoCfg.Contrast = c.contrast;

		GbaDefaultVideoFilter filter(emu);
		filter.SetBaseFrameInfo(baseInfo);

		filter.SendFrame(f0.data(), 0, 0, nullptr, false);
		char h0[65], h1[65], h2[65];
		hash_u32_buf(filter.GetOutputBuffer(), N, h0);

		// Verify independent ℤ reference on raw RGB555 modes
		if(!c.adjustColors && c.hue == 0 && c.saturation == 0 && c.brightness == 0 && c.contrast == 0) {
			const uint32_t* out0 = filter.GetOutputBuffer();
			size_t diffs = 0;
			for(size_t i = 0; i < N; i++) {
				uint32_t cur = ref_rgb555_to_argb(f0[i]);
				uint32_t exp = c.blendFrames ? ref_blend_exact(0xFF000000u, cur) : cur;
				if(out0[i] != exp) diffs++;
			}
			if(diffs != 0) {
				fprintf(stderr, "FAIL: independent ref mismatch on %s f0: %zu diffs\n", c.name, diffs);
				return 1;
			}
		}

		filter.SendFrame(f1.data(), 1, 0, nullptr, false);
		hash_u32_buf(filter.GetOutputBuffer(), N, h1);
		if(!c.adjustColors && c.hue == 0 && c.saturation == 0 && c.brightness == 0 && c.contrast == 0) {
			const uint32_t* out1 = filter.GetOutputBuffer();
			size_t diffs = 0;
			for(size_t i = 0; i < N; i++) {
				uint32_t prev = ref_rgb555_to_argb(f0[i]);
				uint32_t cur = ref_rgb555_to_argb(f1[i]);
				uint32_t exp = c.blendFrames ? ref_blend_exact(prev, cur) : cur;
				if(out1[i] != exp) diffs++;
			}
			if(diffs != 0) {
				fprintf(stderr, "FAIL: independent ref mismatch on %s f1: %zu diffs\n", c.name, diffs);
				return 1;
			}
		}

		filter.SendFrame(f2_coherent.data(), 2, 0, nullptr, false);
		hash_u32_buf(filter.GetOutputBuffer(), N, h2);

		printf("  %-26s f0=%s f1=%s f2=%s\n", c.name, h0, h1, h2);
	}

	// Edge case: mid-stream setting change while BlendFrames remains true!
	{
		auto& st = GetStubHostState();
		st.gbaCfg = GbaConfig {};
		st.videoCfg = VideoConfig {};
		st.gbaCfg.BlendFrames = true;
		st.gbaCfg.GbaAdjustColors = false;
		GbaDefaultVideoFilter filter(emu);
		filter.SetBaseFrameInfo(baseInfo);
		filter.SendFrame(f0.data(), 0, 0, nullptr, false);
		// Now enable GbaAdjustColors mid-stream while keeping BlendFrames = true
		st.gbaCfg.GbaAdjustColors = true;
		filter.SendFrame(f1.data(), 1, 0, nullptr, false);
		char hm1[65], hm2[65];
		hash_u32_buf(filter.GetOutputBuffer(), N, hm1);
		// Now switch back to raw555 mid-stream while keeping BlendFrames = true
		st.gbaCfg.GbaAdjustColors = false;
		filter.SendFrame(f2_coherent.data(), 2, 0, nullptr, false);
		hash_u32_buf(filter.GetOutputBuffer(), N, hm2);
		printf("  %-26s m1=%s m2=%s\n", "midstream_toggle_blend", hm1, hm2);
	}

	if(!runBench) {
		DestroyStubEmulator(emu);
		return 0;
	}

	printf("\n=== PINNED BENCHMARK (median us/frame over 30 rounds x 200 frames, after warmup) ===\n");
	constexpr int WARMUP_FRAMES = 100;
	constexpr int ROUNDS = 30;
	constexpr int FRAMES_PER_ROUND = 200;

	// Benchmark 4 primary modes on both random (0% coherent) and coherent (80% static) pairs
	for(int ci = 0; ci < 4; ci++) {
		const auto& c = cases[ci];
		auto& st = GetStubHostState();
		st.gbaCfg = GbaConfig {};
		st.videoCfg = VideoConfig {};
		st.gbaCfg.BlendFrames = c.blendFrames;
		st.gbaCfg.GbaAdjustColors = c.adjustColors;

		GbaDefaultVideoFilter filter(emu);
		filter.SetBaseFrameInfo(baseInfo);
		// Ensure output buffer allocated & OnBeforeApplyFilter settled
		filter.SendFrame(f0.data(), 0, 0, nullptr, false);

		uint32_t sink = 0;
		// Random pair (f0 <-> f1)
		for(int w = 0; w < WARMUP_FRAMES; w++) {
			filter.ApplyFilter((w & 1) ? f1.data() : f0.data());
			sink ^= filter.GetOutputBuffer()[w & 0xFF];
		}
		std::vector<double> timesRand;
		timesRand.reserve(ROUNDS);
		for(int r = 0; r < ROUNDS; r++) {
			auto t0 = std::chrono::steady_clock::now();
			for(int f = 0; f < FRAMES_PER_ROUND; f++) {
				filter.ApplyFilter((f & 1) ? f1.data() : f0.data());
				sink ^= filter.GetOutputBuffer()[f & 0xFF];
			}
			auto t1 = std::chrono::steady_clock::now();
			double us = std::chrono::duration<double, std::micro>(t1 - t0).count() / FRAMES_PER_ROUND;
			timesRand.push_back(us);
		}

		// Coherent pair (f1 <-> f2_coherent, ~80% static pixels)
		for(int w = 0; w < WARMUP_FRAMES; w++) {
			filter.ApplyFilter((w & 1) ? f2_coherent.data() : f1.data());
			sink ^= filter.GetOutputBuffer()[w & 0xFF];
		}
		std::vector<double> timesCoh;
		timesCoh.reserve(ROUNDS);
		for(int r = 0; r < ROUNDS; r++) {
			auto t0 = std::chrono::steady_clock::now();
			for(int f = 0; f < FRAMES_PER_ROUND; f++) {
				filter.ApplyFilter((f & 1) ? f2_coherent.data() : f1.data());
				sink ^= filter.GetOutputBuffer()[f & 0xFF];
			}
			auto t1 = std::chrono::steady_clock::now();
			double us = std::chrono::duration<double, std::micro>(t1 - t0).count() / FRAMES_PER_ROUND;
			timesCoh.push_back(us);
		}

		printf("  %-24s random=%8.3f us/frame   coherent80=%8.3f us/frame  (sink=0x%08x)\n",
			c.name, median_us(timesRand), median_us(timesCoh), sink);
	}

	// Benchmark InitLookupTable (construction + first OnBeforeApplyFilter with GbaAdjustColors=true)
	{
		auto& st = GetStubHostState();
		st.gbaCfg = GbaConfig {};
		st.videoCfg = VideoConfig {};
		st.gbaCfg.BlendFrames = true;
		st.gbaCfg.GbaAdjustColors = true;

		std::vector<double> timesInit;
		uint32_t sink = 0;
		for(int r = 0; r < 25; r++) {
			auto t0 = std::chrono::steady_clock::now();
			GbaDefaultVideoFilter filter(emu);
			filter.SetBaseFrameInfo(baseInfo);
			filter.SendFrame(f0.data(), 0, 0, nullptr, false);
			auto t1 = std::chrono::steady_clock::now();
			sink ^= filter.GetOutputBuffer()[12345];
			timesInit.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
		}
		printf("  %-24s startup_first_frame=%8.1f us  (sink=0x%08x)\n",
			"init_plus_frame0_adj", median_us(timesInit), sink);
	}

	DestroyStubEmulator(emu);
	return 0;
}
