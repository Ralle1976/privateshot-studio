#pragma once

// Pixel-level redaction effects: pixelate, blur, solid fill.
// Pure buffer operations — no Win32, no GDI+.

#include "redaction_ops_types.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace privateshot {
namespace v2 {

constexpr int kDefaultPixelateBlock = 12;
constexpr int kDefaultBlurRadius = 6;
constexpr int kBlurHeightPerRadiusPx = 2;

// Fills every pixel of the clipped box with the given opaque BGRA color.
void FillBox(std::vector<uint8_t>& bgra, int img_w, const Box& b,
             uint8_t value_b, uint8_t value_g, uint8_t value_r);

// Applies pixelation: replaces each block with its mean color.
void PixelateBox(std::vector<uint8_t>& bgra, int img_w, const Box& b);

// Applies a 4-pass separable box blur (approximates Gaussian).
void BlurBox(std::vector<uint8_t>& bgra, int img_w, const Box& b);

// Single separable box blur pass (horizontal or vertical).
// Edge replication: sampling stays inside the box so no outside pixel leaks in.
void BoxBlurPass(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src,
                 int w, int h, int radius, bool horizontal);

// Computes the sum of the first sliding window for a line (row or column).
// Used to seed the rolling sum in BoxBlurPass.
void FirstWindowSum(const uint8_t* line, size_t stride, int length, int radius,
                    int& b, int& g, int& r);

// Effective pixelate block size for a strength value (0 = default).
int PixelateBlockSize(int strength);

// Effective blur radius for a strength value (0 = default).
// Default is half the box height (rounded down), never below 6.
int BlurRadius(int strength, int box_height);

} // namespace v2
} // namespace privateshot