#pragma once

#include "fia/tools/types.hpp"

#include <limits>

namespace fia {
namespace tools {

// ============================================================================
// Pixelwise Binary Image Math (ImageF32 + Scalar or ImageF32 + ImageF32)
// ============================================================================

ImageF32 mathAddScalar(const ImageF32& img, float value);
ImageF32 mathAddImage(const ImageF32& a, const ImageF32& b);

ImageF32 mathSubtractScalar(const ImageF32& img, float value);
ImageF32 mathSubtractImage(const ImageF32& a, const ImageF32& b);

ImageF32 mathMultiplyScalar(const ImageF32& img, float value);
ImageF32 mathMultiplyImage(const ImageF32& a, const ImageF32& b);

ImageF32 mathDivideScalar(const ImageF32& img, float value, float div_zero = 0.0f);
ImageF32 mathDivideImage(const ImageF32& a, const ImageF32& b, float div_zero = 0.0f);

ImageF32 mathMinScalar(const ImageF32& img, float value);
ImageF32 mathMinImage(const ImageF32& a, const ImageF32& b);

ImageF32 mathMaxScalar(const ImageF32& img, float value);
ImageF32 mathMaxImage(const ImageF32& a, const ImageF32& b);

ImageF32 mathAverageScalar(const ImageF32& img, float value);
ImageF32 mathAverageImage(const ImageF32& a, const ImageF32& b);

ImageF32 mathDifferenceScalar(const ImageF32& img, float value);
ImageF32 mathDifferenceImage(const ImageF32& a, const ImageF32& b);

ImageF32 mathClamp(const ImageF32& img, float lo, float hi);

// ============================================================================
// Pixelwise Unary & Single-Parameter Image Math (ImageF32 -> ImageF32)
// ============================================================================

ImageF32 mathAbs(const ImageF32& img);

// Gamma transform on [min_val, max_val]. When min_val or max_val is NaN, the
// missing bound is inferred from the finite min/max of `img`.
// @param gamma(min>0, max=5, step=0.05)
ImageF32 mathGamma(const ImageF32& img,
                   float gamma,
                   float min_val = std::numeric_limits<float>::quiet_NaN(),
                   float max_val = std::numeric_limits<float>::quiet_NaN());

// Affine intensity remapping [old_min, old_max] -> [new_min, new_max] with optional
// gamma transform and output clipping. NaN old_min/old_max are inferred from finite img min/max.
// @param old_min(min=-1000, max=1000, step=1)
// @param old_max(min=-1000, max=1000, step=1)
// @param new_min(min=-1000, max=1000, step=1)
// @param new_max(min=-1000, max=1000, step=1)
// @param gamma(min>0, max=5, step=0.05)
ImageF32 mathAdjust(const ImageF32& img,
                    float old_min = std::numeric_limits<float>::quiet_NaN(),
                    float old_max = std::numeric_limits<float>::quiet_NaN(),
                    float new_min = 0.0f,
                    float new_max = 255.0f,
                    float gamma = 1.0f,
                    bool clip = false);

ImageF32 mathExp(const ImageF32& img);

// @param eps(min=0, max=1, step=0.01, strict_min=T)
ImageF32 mathLog(const ImageF32& img, float eps = 0.0f);

ImageF32 mathSquare(const ImageF32& img);

ImageF32 mathSqrt(const ImageF32& img);

ImageF32 mathReciprocal(const ImageF32& img, float div_zero = 0.0f);

// @param exponent(min=-5, max=5, step=0.1)
ImageF32 mathPow(const ImageF32& img, float exponent);

// ============================================================================
// Masked / Whole-Image Pixel Assignment (ImageF32 -> ImageF32)
// ============================================================================

// Set pixels to scalar `value` everywhere (mask == nullptr), inside mask (invert == false),
// or outside mask (invert == true).
ImageF32 mathSetScalar(const ImageF32& img,
                       float value,
                       const MaskU8* mask = nullptr,
                       bool invert = false);

// Copy pixels from `src` into `img` everywhere (mask == nullptr), inside mask (invert == false),
// or outside mask (invert == true).
ImageF32 mathSetImage(const ImageF32& img,
                      const ImageF32& src,
                      const MaskU8* mask = nullptr,
                      bool invert = false);

} // namespace tools
} // namespace fia
