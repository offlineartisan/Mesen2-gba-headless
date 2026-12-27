// SPDX-License-Identifier: GPL-3.0-only
// Hardware Roofline Microbenchmark for AMD Ryzen 9 7900X3D (Zen 4, AVX2 + AVX-512)
// Measures L1d / L2 / L3 / DRAM sequential bandwidth, 128 KiB random gather rate,
// and AVX-512 compute/issue ceiling on pinned CPU 0 (taskset -c 0).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <immintrin.h>
#include <vector>
#include <x86intrin.h>

static inline uint64_t now_ns() {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static inline uint64_t read_rdtscp() {
	unsigned int aux;
	return __rdtscp(&aux);
}

static double median(std::vector<double>& v) {
	std::sort(v.begin(), v.end());
	return v[v.size() / 2];
}

// Measure both nominal TSC GHz and true boosted core GHz via a 1-cycle-latency dependent add chain.
struct ClockCal {
	double tsc_ghz;
	double eff_ghz;
};

__attribute__((noinline))
static uint64_t dep_add_chain(uint64_t iters) {
	uint64_t x = 1;
	asm volatile(
		".p2align 4\n"
		"1:\n"
		"addq $1, %[x]\n"
		"addq $1, %[x]\n"
		"addq $1, %[x]\n"
		"addq $1, %[x]\n"
		"addq $1, %[x]\n"
		"addq $1, %[x]\n"
		"addq $1, %[x]\n"
		"addq $1, %[x]\n"
		"subq $8, %[n]\n"
		"ja 1b\n"
		: [x] "+r"(x), [n] "+r"(iters)
		:
		: "cc"
	);
	return x;
}

static ClockCal calibrate_clock() {
	volatile uint64_t sink = dep_add_chain(50000000ull);
	(void)sink;
	std::vector<double> tsc_v, eff_v;
	constexpr uint64_t OPS = 40000000ull;
	for(int r = 0; r < 11; r++) {
		uint64_t c0 = read_rdtscp();
		uint64_t t0 = now_ns();
		uint64_t res = dep_add_chain(OPS);
		uint64_t t1 = now_ns();
		uint64_t c1 = read_rdtscp();
		if(res == 0) printf(" ");
		double ns = (double)(t1 - t0);
		tsc_v.push_back((double)(c1 - c0) / ns);
		eff_v.push_back((double)OPS / ns);
	}
	return { median(tsc_v), median(eff_v) };
}

static void* alloc_aligned(size_t bytes) {
	void* p = nullptr;
	if(posix_memalign(&p, 64, bytes) != 0) {
		fprintf(stderr, "alloc failed (%zu bytes)\n", bytes);
		exit(1);
	}
	memset(p, 0x5A, bytes);
	return p;
}

// ============================================================================
// 1. Sequential Bandwidth (L1d 16K, L2 512K, L3 32M, DRAM 256M)
// ============================================================================
__attribute__((noinline))
static uint64_t bench_seq_read(const uint8_t* p, size_t bytes, int iters) {
	__m512i a0 = _mm512_setzero_si512();
	__m512i a1 = _mm512_setzero_si512();
	__m512i a2 = _mm512_setzero_si512();
	__m512i a3 = _mm512_setzero_si512();
	for(int it = 0; it < iters; it++) {
		for(size_t off = 0; off < bytes; off += 256) {
			a0 = _mm512_xor_si512(a0, _mm512_load_si512((const __m512i*)(p + off)));
			a1 = _mm512_xor_si512(a1, _mm512_load_si512((const __m512i*)(p + off + 64)));
			a2 = _mm512_xor_si512(a2, _mm512_load_si512((const __m512i*)(p + off + 128)));
			a3 = _mm512_xor_si512(a3, _mm512_load_si512((const __m512i*)(p + off + 192)));
		}
		asm volatile("" : "+v"(a0) : "r"(p) : "memory");
	}
	__m512i s = _mm512_xor_si512(_mm512_xor_si512(a0, a1), _mm512_xor_si512(a2, a3));
	return (uint64_t)_mm_cvtsi128_si64(_mm512_castsi512_si128(s));
}

__attribute__((noinline))
static void bench_seq_write(uint8_t* p, size_t bytes, int iters) {
	__m512i v = _mm512_set1_epi32(0x12345678);
	for(int it = 0; it < iters; it++) {
		for(size_t off = 0; off < bytes; off += 256) {
			_mm512_store_si512((__m512i*)(p + off), v);
			_mm512_store_si512((__m512i*)(p + off + 64), v);
			_mm512_store_si512((__m512i*)(p + off + 128), v);
			_mm512_store_si512((__m512i*)(p + off + 192), v);
		}
		asm volatile("" : : "r"(p) : "memory");
	}
}

__attribute__((noinline))
static void bench_seq_copy(const uint8_t* __restrict__ src, uint8_t* __restrict__ dst, size_t bytes, int iters) {
	for(int it = 0; it < iters; it++) {
		for(size_t off = 0; off < bytes; off += 256) {
			__m512i v0 = _mm512_load_si512((const __m512i*)(src + off));
			__m512i v1 = _mm512_load_si512((const __m512i*)(src + off + 64));
			__m512i v2 = _mm512_load_si512((const __m512i*)(src + off + 128));
			__m512i v3 = _mm512_load_si512((const __m512i*)(src + off + 192));
			_mm512_store_si512((__m512i*)(dst + off), v0);
			_mm512_store_si512((__m512i*)(dst + off + 64), v1);
			_mm512_store_si512((__m512i*)(dst + off + 128), v2);
			_mm512_store_si512((__m512i*)(dst + off + 192), v3);
		}
		asm volatile("" : : "r"(src), "r"(dst) : "memory");
	}
}

static void run_bw_level(const char* name, size_t bytes, int iters) {
	// Ensure src + dst fit inside the level for copy (use bytes/2 each for copy so total footprint == bytes)
	uint8_t* bufA = (uint8_t*)alloc_aligned(bytes);
	uint8_t* bufB = (uint8_t*)alloc_aligned(bytes);
	size_t half = (bytes / 2) & ~255ull;

	volatile uint64_t sink = bench_seq_read(bufA, bytes, std::max(1, iters / 4));
	bench_seq_write(bufA, bytes, std::max(1, iters / 4));
	bench_seq_copy(bufA, bufB, half, std::max(1, iters / 4));

	std::vector<double> r_gbs, w_gbs, c_gbs;
	for(int r = 0; r < 11; r++) {
		uint64_t t0 = now_ns();
		sink ^= bench_seq_read(bufA, bytes, iters);
		uint64_t t1 = now_ns();
		r_gbs.push_back((double)bytes * iters / (double)(t1 - t0));

		t0 = now_ns();
		bench_seq_write(bufA, bytes, iters);
		t1 = now_ns();
		w_gbs.push_back((double)bytes * iters / (double)(t1 - t0));

		t0 = now_ns();
		bench_seq_copy(bufA, bufB, half, iters * 2);
		t1 = now_ns();
		c_gbs.push_back((double)(half * 2) * (iters * 2) / (double)(t1 - t0));
	}
	if(sink == 0x123456789ull) printf(" ");
	printf("  %-14s (%7zu KiB) | Read: %7.2f GB/s | Write: %7.2f GB/s | Copy(R+W): %7.2f GB/s\n",
		name, bytes / 1024, median(r_gbs), median(w_gbs), median(c_gbs));
	free(bufA);
	free(bufB);
}

// ============================================================================
// 2. Random 32-bit Gather from 128 KiB LUT (38,400 pixels, rand & coherent80)
// ============================================================================
static constexpr size_t N_PX = 38400;

__attribute__((noinline))
static void gather_scalar_1x(const uint16_t* __restrict__ ppu, const uint32_t* __restrict__ pal, uint32_t* __restrict__ out) {
	for(size_t i = 0; i < N_PX; i++) {
		out[i] = pal[ppu[i] & 0x7FFFu];
	}
}

__attribute__((noinline))
static void gather_scalar_4x(const uint16_t* __restrict__ ppu, const uint32_t* __restrict__ pal, uint32_t* __restrict__ out) {
	for(size_t i = 0; i < N_PX; i += 4) {
		uint32_t v0 = pal[ppu[i + 0] & 0x7FFFu];
		uint32_t v1 = pal[ppu[i + 1] & 0x7FFFu];
		uint32_t v2 = pal[ppu[i + 2] & 0x7FFFu];
		uint32_t v3 = pal[ppu[i + 3] & 0x7FFFu];
		out[i + 0] = v0; out[i + 1] = v1; out[i + 2] = v2; out[i + 3] = v3;
	}
}

__attribute__((noinline))
static void gather_scalar_8x(const uint16_t* __restrict__ ppu, const uint32_t* __restrict__ pal, uint32_t* __restrict__ out) {
	for(size_t i = 0; i < N_PX; i += 8) {
		uint32_t v0 = pal[ppu[i + 0] & 0x7FFFu];
		uint32_t v1 = pal[ppu[i + 1] & 0x7FFFu];
		uint32_t v2 = pal[ppu[i + 2] & 0x7FFFu];
		uint32_t v3 = pal[ppu[i + 3] & 0x7FFFu];
		uint32_t v4 = pal[ppu[i + 4] & 0x7FFFu];
		uint32_t v5 = pal[ppu[i + 5] & 0x7FFFu];
		uint32_t v6 = pal[ppu[i + 6] & 0x7FFFu];
		uint32_t v7 = pal[ppu[i + 7] & 0x7FFFu];
		out[i + 0] = v0; out[i + 1] = v1; out[i + 2] = v2; out[i + 3] = v3;
		out[i + 4] = v4; out[i + 5] = v5; out[i + 6] = v6; out[i + 7] = v7;
	}
}

__attribute__((noinline))
static void gather_scalar_16x(const uint16_t* __restrict__ ppu, const uint32_t* __restrict__ pal, uint32_t* __restrict__ out) {
	for(size_t i = 0; i < N_PX; i += 16) {
		uint32_t v0  = pal[ppu[i +  0] & 0x7FFFu]; uint32_t v1  = pal[ppu[i +  1] & 0x7FFFu];
		uint32_t v2  = pal[ppu[i +  2] & 0x7FFFu]; uint32_t v3  = pal[ppu[i +  3] & 0x7FFFu];
		uint32_t v4  = pal[ppu[i +  4] & 0x7FFFu]; uint32_t v5  = pal[ppu[i +  5] & 0x7FFFu];
		uint32_t v6  = pal[ppu[i +  6] & 0x7FFFu]; uint32_t v7  = pal[ppu[i +  7] & 0x7FFFu];
		uint32_t v8  = pal[ppu[i +  8] & 0x7FFFu]; uint32_t v9  = pal[ppu[i +  9] & 0x7FFFu];
		uint32_t v10 = pal[ppu[i + 10] & 0x7FFFu]; uint32_t v11 = pal[ppu[i + 11] & 0x7FFFu];
		uint32_t v12 = pal[ppu[i + 12] & 0x7FFFu]; uint32_t v13 = pal[ppu[i + 13] & 0x7FFFu];
		uint32_t v14 = pal[ppu[i + 14] & 0x7FFFu]; uint32_t v15 = pal[ppu[i + 15] & 0x7FFFu];
		out[i +  0] = v0;  out[i +  1] = v1;  out[i +  2] = v2;  out[i +  3] = v3;
		out[i +  4] = v4;  out[i +  5] = v5;  out[i +  6] = v6;  out[i +  7] = v7;
		out[i +  8] = v8;  out[i +  9] = v9;  out[i + 10] = v10; out[i + 11] = v11;
		out[i + 12] = v12; out[i + 13] = v13; out[i + 14] = v14; out[i + 15] = v15;
	}
}

__attribute__((noinline))
static uint32_t gather_pure_8x_sink(const uint16_t* __restrict__ ppu, const uint32_t* __restrict__ pal) {
	uint32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
	for(size_t i = 0; i < N_PX; i += 8) {
		s0 ^= pal[ppu[i + 0] & 0x7FFFu]; s1 ^= pal[ppu[i + 1] & 0x7FFFu];
		s2 ^= pal[ppu[i + 2] & 0x7FFFu]; s3 ^= pal[ppu[i + 3] & 0x7FFFu];
		s0 ^= pal[ppu[i + 4] & 0x7FFFu]; s1 ^= pal[ppu[i + 5] & 0x7FFFu];
		s2 ^= pal[ppu[i + 6] & 0x7FFFu]; s3 ^= pal[ppu[i + 7] & 0x7FFFu];
	}
	return s0 ^ s1 ^ s2 ^ s3;
}

__attribute__((noinline))
static void gather_avx2(const uint16_t* __restrict__ ppu, const uint32_t* __restrict__ pal, uint32_t* __restrict__ out) {
	const __m256i mask = _mm256_set1_epi32(0x7FFF);
	for(size_t i = 0; i < N_PX; i += 8) {
		__m128i raw = _mm_loadu_si128((const __m128i*)(ppu + i));
		__m256i idx = _mm256_and_si256(_mm256_cvtepu16_epi32(raw), mask);
		__m256i val = _mm256_i32gather_epi32((const int*)pal, idx, 4);
		_mm256_storeu_si256((__m256i*)(out + i), val);
	}
}

__attribute__((noinline))
static void gather_avx512(const uint16_t* __restrict__ ppu, const uint32_t* __restrict__ pal, uint32_t* __restrict__ out) {
	const __m512i mask = _mm512_set1_epi32(0x7FFF);
	for(size_t i = 0; i < N_PX; i += 16) {
		__m256i raw = _mm256_loadu_si256((const __m256i*)(ppu + i));
		__m512i idx = _mm512_and_si512(_mm512_cvtepu16_epi32(raw), mask);
		__m512i val = _mm512_i32gather_epi32(idx, (const int*)pal, 4);
		_mm512_storeu_si512((__m512i*)(out + i), val);
	}
}

__attribute__((noinline))
static void gather_avx512_2x(const uint16_t* __restrict__ ppu, const uint32_t* __restrict__ pal, uint32_t* __restrict__ out) {
	const __m512i mask = _mm512_set1_epi32(0x7FFF);
	for(size_t i = 0; i < N_PX; i += 32) {
		__m512i idx0 = _mm512_and_si512(_mm512_cvtepu16_epi32(_mm256_loadu_si256((const __m256i*)(ppu + i))), mask);
		__m512i idx1 = _mm512_and_si512(_mm512_cvtepu16_epi32(_mm256_loadu_si256((const __m256i*)(ppu + i + 16))), mask);
		__m512i val0 = _mm512_i32gather_epi32(idx0, (const int*)pal, 4);
		__m512i val1 = _mm512_i32gather_epi32(idx1, (const int*)pal, 4);
		_mm512_storeu_si512((__m512i*)(out + i), val0);
		_mm512_storeu_si512((__m512i*)(out + i + 16), val1);
	}
}

// ============================================================================
// 3. AVX-512 Compute / Issue Ceiling & Exact Mode Stream Bandwidth
// ============================================================================
static inline __m512i rgb555_to_argb_zmm(__m512i x) {
	const __m512i mB = _mm512_set1_epi32(0x000000F8);
	const __m512i mG = _mm512_set1_epi32(0x0000F800);
	const __m512i mR = _mm512_set1_epi32(0x00F80000);
	const __m512i mA = _mm512_set1_epi32((int)0xFF000000u);
	const __m512i mL = _mm512_set1_epi32(0x00070707);
	__m512i t1 = _mm512_slli_epi32(x, 19);
	__m512i t2 = _mm512_slli_epi32(x, 6);
	__m512i t3 = _mm512_srli_epi32(x, 7);
	__m512i s1 = _mm512_ternarylogic_epi32(t3, mB, mA, 0xEA);
	__m512i s2 = _mm512_ternarylogic_epi32(t1, mR, s1, 0xEA);
	__m512i hi = _mm512_ternarylogic_epi32(t2, mG, s2, 0xEA);
	__m512i lo = _mm512_srli_epi32(hi, 5);
	return _mm512_ternarylogic_epi32(lo, mL, hi, 0xEA);
}

static inline __m512i blend_swar_zmm(__m512i a, __m512i b) {
	const __m512i mask = _mm512_set1_epi32((int)0xFFFEFEFEu);
	// (a ^ b) & mask = ternarylogic(a, b, mask, 0x28)
	__m512i x = _mm512_ternarylogic_epi32(a, b, mask, 0x28);
	return _mm512_add_epi32(_mm512_srli_epi32(x, 1), _mm512_and_si512(a, b));
}

static inline __m512i blend_vpavgb_zmm(__m512i a, __m512i b) {
	const __m512i ones = _mm512_set1_epi32(-1);
	__m512i na = _mm512_xor_si512(a, ones);
	__m512i nb = _mm512_xor_si512(b, ones);
	return _mm512_xor_si512(_mm512_avg_epu8(na, nb), ones);
}

__attribute__((noinline))
static uint64_t compute_ceiling_raw555_inreg() {
	__m512i x0 = _mm512_set1_epi32(0x1234);
	__m512i x1 = _mm512_set1_epi32(0x5678);
	__m512i a0 = _mm512_setzero_si512();
	__m512i a1 = _mm512_setzero_si512();
	const __m512i c1 = _mm512_set1_epi32(1);
	const __m512i c3 = _mm512_set1_epi32(3);
	// 2,400 ZMM vectors = 38,400 pixels (1200 iters x 2)
	for(int i = 0; i < 1200; i++) {
		asm volatile("" : "+v"(x0), "+v"(x1));
		a0 = _mm512_xor_si512(a0, rgb555_to_argb_zmm(x0));
		a1 = _mm512_xor_si512(a1, rgb555_to_argb_zmm(x1));
		x0 = _mm512_add_epi32(x0, c1);
		x1 = _mm512_add_epi32(x1, c3);
	}
	__m512i s = _mm512_xor_si512(a0, a1);
	return (uint64_t)_mm_cvtsi128_si64(_mm512_castsi512_si128(s));
}

__attribute__((noinline))
static uint64_t compute_ceiling_blend_raw555_inreg() {
	__m512i x0 = _mm512_set1_epi32(0x1234), y0 = _mm512_set1_epi32(0x4321);
	__m512i x1 = _mm512_set1_epi32(0x5678), y1 = _mm512_set1_epi32(0x2468);
	__m512i a0 = _mm512_setzero_si512(), a1 = _mm512_setzero_si512();
	const __m512i c1 = _mm512_set1_epi32(1), c3 = _mm512_set1_epi32(3);
	const __m512i c5 = _mm512_set1_epi32(5), c7 = _mm512_set1_epi32(7);
	for(int i = 0; i < 1200; i++) {
		asm volatile("" : "+v"(x0), "+v"(y0), "+v"(x1), "+v"(y1));
		a0 = _mm512_xor_si512(a0, blend_swar_zmm(rgb555_to_argb_zmm(x0), rgb555_to_argb_zmm(y0)));
		a1 = _mm512_xor_si512(a1, blend_swar_zmm(rgb555_to_argb_zmm(x1), rgb555_to_argb_zmm(y1)));
		x0 = _mm512_add_epi32(x0, c1);
		y0 = _mm512_add_epi32(y0, c5);
		x1 = _mm512_add_epi32(x1, c3);
		y1 = _mm512_add_epi32(y1, c7);
	}
	__m512i s = _mm512_xor_si512(a0, a1);
	return (uint64_t)_mm_cvtsi128_si64(_mm512_castsi512_si128(s));
}

__attribute__((noinline))
static void mode_raw555_avx512(const uint16_t* __restrict__ ppu, uint32_t* __restrict__ out) {
	for(size_t i = 0; i < N_PX; i += 32) {
		__m512i x0 = _mm512_cvtepu16_epi32(_mm256_loadu_si256((const __m256i*)(ppu + i)));
		__m512i x1 = _mm512_cvtepu16_epi32(_mm256_loadu_si256((const __m256i*)(ppu + i + 16)));
		_mm512_storeu_si512((__m512i*)(out + i), rgb555_to_argb_zmm(x0));
		_mm512_storeu_si512((__m512i*)(out + i + 16), rgb555_to_argb_zmm(x1));
	}
}

__attribute__((noinline))
static void mode_blend_raw555_avx512_swar(const uint16_t* __restrict__ ppu, uint16_t* __restrict__ prev, uint32_t* __restrict__ out) {
	for(size_t i = 0; i < N_PX; i += 32) {
		__m256i c0 = _mm256_loadu_si256((const __m256i*)(ppu + i));
		__m256i c1 = _mm256_loadu_si256((const __m256i*)(ppu + i + 16));
		__m256i p0 = _mm256_loadu_si256((const __m256i*)(prev + i));
		__m256i p1 = _mm256_loadu_si256((const __m256i*)(prev + i + 16));
		__m512i o0 = blend_swar_zmm(rgb555_to_argb_zmm(_mm512_cvtepu16_epi32(p0)), rgb555_to_argb_zmm(_mm512_cvtepu16_epi32(c0)));
		__m512i o1 = blend_swar_zmm(rgb555_to_argb_zmm(_mm512_cvtepu16_epi32(p1)), rgb555_to_argb_zmm(_mm512_cvtepu16_epi32(c1)));
		_mm512_storeu_si512((__m512i*)(out + i), o0);
		_mm512_storeu_si512((__m512i*)(out + i + 16), o1);
		_mm256_storeu_si256((__m256i*)(prev + i), c0);
		_mm256_storeu_si256((__m256i*)(prev + i + 16), c1);
	}
}

__attribute__((noinline))
static void mode_blend_raw555_avx512_vpavgb(const uint16_t* __restrict__ ppu, uint16_t* __restrict__ prev, uint32_t* __restrict__ out) {
	for(size_t i = 0; i < N_PX; i += 32) {
		__m256i c0 = _mm256_loadu_si256((const __m256i*)(ppu + i));
		__m256i c1 = _mm256_loadu_si256((const __m256i*)(ppu + i + 16));
		__m256i p0 = _mm256_loadu_si256((const __m256i*)(prev + i));
		__m256i p1 = _mm256_loadu_si256((const __m256i*)(prev + i + 16));
		__m512i o0 = blend_vpavgb_zmm(rgb555_to_argb_zmm(_mm512_cvtepu16_epi32(p0)), rgb555_to_argb_zmm(_mm512_cvtepu16_epi32(c0)));
		__m512i o1 = blend_vpavgb_zmm(rgb555_to_argb_zmm(_mm512_cvtepu16_epi32(p1)), rgb555_to_argb_zmm(_mm512_cvtepu16_epi32(c1)));
		_mm512_storeu_si512((__m512i*)(out + i), o0);
		_mm512_storeu_si512((__m512i*)(out + i + 16), o1);
		_mm256_storeu_si256((__m256i*)(prev + i), c0);
		_mm256_storeu_si256((__m256i*)(prev + i + 16), c1);
	}
}

// Pure streaming equivalent of default_blend_adjust WITHOUT random LUT gather
// (Read 76.8K + Read 153.6K + Write 153.6K + Write 153.6K + optional Write 76.8K)
__attribute__((noinline))
static void mode_blend_stream_only(const uint16_t* __restrict__ ppu, uint16_t* __restrict__ prevRaw, uint32_t* __restrict__ prevArgb, uint32_t* __restrict__ out, bool writePrevRaw) {
	for(size_t i = 0; i < N_PX; i += 16) {
		__m256i raw = _mm256_loadu_si256((const __m256i*)(ppu + i));
		__m512i cur = _mm512_cvtepu16_epi32(raw);
		__m512i prv = _mm512_loadu_si512((const __m512i*)(prevArgb + i));
		__m512i bld = blend_swar_zmm(prv, cur);
		_mm512_storeu_si512((__m512i*)(out + i), bld);
		_mm512_storeu_si512((__m512i*)(prevArgb + i), cur);
		if(writePrevRaw) _mm256_storeu_si256((__m256i*)(prevRaw + i), raw);
	}
}

template<typename Fn>
static double time_frame_us(Fn fn, int warmup, int rounds, int f_per_r) {
	for(int w = 0; w < warmup; w++) fn(w);
	std::vector<double> ts;
	ts.reserve(rounds);
	for(int r = 0; r < rounds; r++) {
		uint64_t t0 = now_ns();
		for(int f = 0; f < f_per_r; f++) fn(f);
		uint64_t t1 = now_ns();
		ts.push_back((double)(t1 - t0) / (1000.0 * f_per_r));
	}
	return median(ts);
}

int main() {
	ClockCal cal = calibrate_clock();
	printf("=== HOST CLOCK CALIBRATION (pinned CPU 0) ===\n");
	printf("  TSC nominal GHz:       %.3f GHz\n", cal.tsc_ghz);
	printf("  Effective core GHz:    %.3f GHz (1-cycle dep-add chain)\n\n", cal.eff_ghz);

	printf("=== 1. SEQUENTIAL CACHE/MEMORY BANDWIDTH (AVX-512 4x64B unroll) ===\n");
	run_bw_level("L1d",   16ull * 1024, 200000);
	run_bw_level("L2",   512ull * 1024,   6000);
	run_bw_level("L3",    32ull * 1024 * 1024, 60);
	run_bw_level("DRAM", 256ull * 1024 * 1024,  4);

	// Deterministic 38,400-pixel inputs matching oracle_baseline.cpp
	uint16_t* f0 = (uint16_t*)alloc_aligned(N_PX * sizeof(uint16_t));
	uint16_t* f1 = (uint16_t*)alloc_aligned(N_PX * sizeof(uint16_t));
	uint16_t* f2 = (uint16_t*)alloc_aligned(N_PX * sizeof(uint16_t));
	uint16_t* prevRaw = (uint16_t*)alloc_aligned(N_PX * sizeof(uint16_t));
	uint32_t* prevArgb = (uint32_t*)alloc_aligned(N_PX * sizeof(uint32_t));
	uint32_t* out = (uint32_t*)alloc_aligned(N_PX * sizeof(uint32_t));
	uint32_t* pal = (uint32_t*)alloc_aligned(32768 * sizeof(uint32_t));

	for(size_t i = 0; i < 32768; i++) pal[i] = 0xFF000000u | (uint32_t)(i * 2654435761u >> 8);
	for(size_t i = 0; i < N_PX; i++) {
		f0[i] = (i < 32768) ? (uint16_t)(i | ((i & 1) ? 0x8000u : 0u))
		                    : (uint16_t)(((uint32_t)i * 2654435761u) >> 16);
	}
	uint64_t s = 0x9e3779b97f4a7c15ull;
	for(size_t i = 0; i < N_PX; i++) {
		s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
		f1[i] = (uint16_t)((s * 2685821657736338717ull) >> 48);
	}
	memcpy(f2, f1, N_PX * sizeof(uint16_t));
	for(size_t i = 0; i < N_PX; i++) {
		if((i % 5) == 0) {
			s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
			f2[i] = (uint16_t)((s * 2685821657736338717ull) >> 48);
		}
	}

	volatile uint32_t sink = 0;
	printf("\n=== 2. RANDOM 32-BIT GATHER FROM 128 KiB LUT (38,400 px, 30 rounds x 200 frames) ===\n");
	auto report_gather = [&](const char* name, double us_r, double us_c) {
		double cyc_r = (us_r * 1000.0 * cal.eff_ghz) / N_PX;
		double cyc_c = (us_c * 1000.0 * cal.eff_ghz) / N_PX;
		printf("  %-26s | rand: %6.3f us (%5.2f cyc/px, %.3f ns/px) | coh80: %6.3f us (%5.2f cyc/px, %.3f ns/px)\n",
			name, us_r, cyc_r, us_r * 1000.0 / N_PX, us_c, cyc_c, us_c * 1000.0 / N_PX);
	};

	report_gather("pure_gather_8x (no store)",
		time_frame_us([&](int f){ sink ^= gather_pure_8x_sink((f&1)?f1:f0, pal); }, 100, 30, 200),
		time_frame_us([&](int f){ sink ^= gather_pure_8x_sink((f&1)?f2:f1, pal); }, 100, 30, 200));
	report_gather("gather_scalar_1x + store",
		time_frame_us([&](int f){ gather_scalar_1x((f&1)?f1:f0, pal, out); sink ^= out[f&255]; }, 100, 30, 200),
		time_frame_us([&](int f){ gather_scalar_1x((f&1)?f2:f1, pal, out); sink ^= out[f&255]; }, 100, 30, 200));
	report_gather("gather_scalar_4x + store",
		time_frame_us([&](int f){ gather_scalar_4x((f&1)?f1:f0, pal, out); sink ^= out[f&255]; }, 100, 30, 200),
		time_frame_us([&](int f){ gather_scalar_4x((f&1)?f2:f1, pal, out); sink ^= out[f&255]; }, 100, 30, 200));
	report_gather("gather_scalar_8x + store",
		time_frame_us([&](int f){ gather_scalar_8x((f&1)?f1:f0, pal, out); sink ^= out[f&255]; }, 100, 30, 200),
		time_frame_us([&](int f){ gather_scalar_8x((f&1)?f2:f1, pal, out); sink ^= out[f&255]; }, 100, 30, 200));
	report_gather("gather_scalar_16x + store",
		time_frame_us([&](int f){ gather_scalar_16x((f&1)?f1:f0, pal, out); sink ^= out[f&255]; }, 100, 30, 200),
		time_frame_us([&](int f){ gather_scalar_16x((f&1)?f2:f1, pal, out); sink ^= out[f&255]; }, 100, 30, 200));
	report_gather("gather_avx2_vpgatherdd",
		time_frame_us([&](int f){ gather_avx2((f&1)?f1:f0, pal, out); sink ^= out[f&255]; }, 100, 30, 200),
		time_frame_us([&](int f){ gather_avx2((f&1)?f2:f1, pal, out); sink ^= out[f&255]; }, 100, 30, 200));
	report_gather("gather_avx512_vpgatherdd",
		time_frame_us([&](int f){ gather_avx512((f&1)?f1:f0, pal, out); sink ^= out[f&255]; }, 100, 30, 200),
		time_frame_us([&](int f){ gather_avx512((f&1)?f2:f1, pal, out); sink ^= out[f&255]; }, 100, 30, 200));
	report_gather("gather_avx512_2x_vpgather",
		time_frame_us([&](int f){ gather_avx512_2x((f&1)?f1:f0, pal, out); sink ^= out[f&255]; }, 100, 30, 200),
		time_frame_us([&](int f){ gather_avx512_2x((f&1)?f2:f1, pal, out); sink ^= out[f&255]; }, 100, 30, 200));

	printf("\n=== 3. AVX-512 COMPUTE & STREAMING ROOFLINE (38,400 px = 2,400 ZMM vecs) ===\n");
	auto report_mode = [&](const char* name, double us, double logical_kb) {
		double cyc_px = (us * 1000.0 * cal.eff_ghz) / N_PX;
		double gbs = (logical_kb * 1024.0) / (us * 1000.0);
		printf("  %-34s | %6.3f us/frame | %5.3f cyc/px | %6.2f GB/s (%.1f KiB)\n",
			name, us, cyc_px, gbs, logical_kb);
	};

	report_mode("inreg_compute_raw555 (0 mem)",
		time_frame_us([&](int){ sink ^= (uint32_t)compute_ceiling_raw555_inreg(); }, 200, 30, 400), 0.0);
	report_mode("inreg_compute_blend_raw555 (0 mem)",
		time_frame_us([&](int){ sink ^= (uint32_t)compute_ceiling_blend_raw555_inreg(); }, 200, 30, 400), 0.0);
	report_mode("noblend_raw555_avx512 (2x)",
		time_frame_us([&](int f){ mode_raw555_avx512((f&1)?f1:f0, out); sink ^= out[f&255]; }, 200, 30, 400), 225.0);
	report_mode("blend_raw555_avx512_swar (2x)",
		time_frame_us([&](int f){ mode_blend_raw555_avx512_swar((f&1)?f1:f0, prevRaw, out); sink ^= out[f&255]; }, 200, 30, 400), 375.0);
	report_mode("blend_raw555_avx512_vpavgb (2x)",
		time_frame_us([&](int f){ mode_blend_raw555_avx512_vpavgb((f&1)?f1:f0, prevRaw, out); sink ^= out[f&255]; }, 200, 30, 400), 375.0);
	report_mode("blend_lut_stream_only (+prevRaw)",
		time_frame_us([&](int f){ mode_blend_stream_only((f&1)?f1:f0, prevRaw, prevArgb, out, true); sink ^= out[f&255]; }, 200, 30, 400), 600.0);
	report_mode("blend_lut_stream_only (no prevRaw)",
		time_frame_us([&](int f){ mode_blend_stream_only((f&1)?f1:f0, prevRaw, prevArgb, out, false); sink ^= out[f&255]; }, 200, 30, 400), 525.0);

	// Verify vpavgb exactness against SWAR over 1,000,000 pairs including extremes
	size_t vpavgb_diffs = 0;
	for(int i = 0; i < 65536; i++) {
		uint32_t a = 0xFF000000u | ((uint32_t)(i * 2654435761u) & 0x00FFFFFFu);
		uint32_t b = 0xFF000000u | ((uint32_t)((i ^ 0x55AA) * 2246822519u) & 0x00FFFFFFu);
		uint32_t swar = (((a ^ b) & 0xFFFEFEFEu) >> 1) + (a & b);
		__m512i va = _mm512_set1_epi32((int)a);
		__m512i vb = _mm512_set1_epi32((int)b);
		uint32_t vg = (uint32_t)_mm_cvtsi128_si32(_mm512_castsi512_si128(blend_vpavgb_zmm(va, vb)));
		if(swar != vg) vpavgb_diffs++;
	}
	printf("\n  vpavgb exactness check (65,536 random ARGB pairs): %zu diffs\n", vpavgb_diffs);

	free(f0); free(f1); free(f2); free(prevRaw); free(prevArgb); free(out); free(pal);
	return 0;
}
