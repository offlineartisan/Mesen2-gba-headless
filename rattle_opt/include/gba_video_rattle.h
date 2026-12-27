// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Preconditions for all functions below:
// - All pointers non-NULL and non-aliasing (mut slices disjoint from all other slices).
// - Slice lengths satisfy n <= ppu_len, n <= out_len (and n <= prev_len / prev_argb_len).
// - For LUT functions: 32768 <= pal_len.
// - For gba_video_apply_blend_lut_cached_opt:
//   for all k < n, prev_argb[k] == pal[prev_raw[k] & 0x7FFF].

void gba_video_apply_raw_base(
    const uint16_t *ppu_ptr, size_t ppu_len,
    uint32_t *out_ptr, size_t out_len,
    size_t n);

void gba_video_apply_raw_opt(
    const uint16_t *ppu_ptr, size_t ppu_len,
    uint32_t *out_ptr, size_t out_len,
    size_t n);

void gba_video_apply_blend_raw_base(
    const uint16_t *ppu_ptr, size_t ppu_len,
    uint16_t *prev_ptr, size_t prev_len,
    uint32_t *out_ptr, size_t out_len,
    size_t n);

void gba_video_apply_blend_raw_opt(
    const uint16_t *ppu_ptr, size_t ppu_len,
    uint16_t *prev_ptr, size_t prev_len,
    uint32_t *out_ptr, size_t out_len,
    size_t n);

void gba_video_apply_lut_base(
    const uint16_t *ppu_ptr, size_t ppu_len,
    const uint32_t *pal_ptr, size_t pal_len,
    uint32_t *out_ptr, size_t out_len,
    size_t n);

void gba_video_apply_lut_opt(
    const uint16_t *ppu_ptr, size_t ppu_len,
    const uint32_t *pal_ptr, size_t pal_len,
    uint32_t *out_ptr, size_t out_len,
    size_t n);

void gba_video_apply_blend_lut_base(
    const uint16_t *ppu_ptr, size_t ppu_len,
    uint16_t *prev_ptr, size_t prev_len,
    const uint32_t *pal_ptr, size_t pal_len,
    uint32_t *out_ptr, size_t out_len,
    size_t n);

void gba_video_apply_blend_lut_cached_opt(
    const uint16_t *ppu_ptr, size_t ppu_len,
    uint16_t *prev_raw_ptr, size_t prev_raw_len,
    uint32_t *prev_argb_ptr, size_t prev_argb_len,
    const uint32_t *pal_ptr, size_t pal_len,
    uint32_t *out_ptr, size_t out_len,
    size_t n);

#ifdef __cplusplus
}
#endif
