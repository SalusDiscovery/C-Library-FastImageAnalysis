#pragma once

#include "fia/tools/types.hpp"

#include <limits>

namespace fia {
namespace tools {

// ============================================================================
// Pixelwise Binary Image Math (ImageF32 + Scalar or ImageF32 + ImageF32)
// ============================================================================

// @param value Scalar constant added to every pixel
ImageF32 mathAddScalar(const ImageF32& img, float value);
ImageF32 mathAddImage(const ImageF32& a, const ImageF32& b);

// @param value Scalar constant subtracted from every pixel
ImageF32 mathSubtractScalar(const ImageF32& img, float value);
ImageF32 mathSubtractImage(const ImageF32& a, const ImageF32& b);

// @param value Scalar multiplier applied to every pixel
ImageF32 mathMultiplyScalar(const ImageF32& img, float value);
ImageF32 mathMultiplyImage(const ImageF32& a, const ImageF32& b);

// @param value Scalar divisor applied to every pixel
// @param div_zero Replacement value where divisor is zero (|d| <= 1e-12)
ImageF32 mathDivideScalar(const ImageF32& img, float value, float div_zero = 0.0f);
// @param div_zero Replacement value where denominator pixel is zero (|b| <= 1e-12)
ImageF32 mathDivideImage(const ImageF32& a, const ImageF32& b, float div_zero = 0.0f);

// @param value Upper ceiling scalar for pixelwise min(img, value)
ImageF32 mathMinScalar(const ImageF32& img, float value);
ImageF32 mathMinImage(const ImageF32& a, const ImageF32& b);

// @param value Lower floor scalar for pixelwise max(img, value)
ImageF32 mathMaxScalar(const ImageF32& img, float value);
ImageF32 mathMaxImage(const ImageF32& a, const ImageF32& b);

// @param value Scalar constant averaged with every pixel: 0.5 * (img + value)
ImageF32 mathAverageScalar(const ImageF32& img, float value);
ImageF32 mathAverageImage(const ImageF32& a, const ImageF32& b);

// @param value Scalar constant for absolute difference |img - value|
ImageF32 mathDifferenceScalar(const ImageF32& img, float value);
ImageF32 mathDifferenceImage(const ImageF32& a, const ImageF32& b);

// @param lo Lower clamp bound (pixels below lo are raised to lo)
// @param hi Upper clamp bound (pixels above hi are capped at hi)
ImageF32 mathClamp(const ImageF32& img, float lo, float hi);

// ============================================================================
// Pixelwise Unary & Single-Parameter Image Math (ImageF32 -> ImageF32)
// ============================================================================

ImageF32 mathAbs(const ImageF32& img);

// Gamma transform on [min_val, max_val]. When min_val or max_val is NaN, the
// missing bound is inferred from the finite min/max of `img`.
// @param gamma(min>0, max=5, step=0.05) Power-law gamma exponent (<1 brightens midtones, >1 darkens midtones)
// @param min_val Lower normalization bound (NULL/NaN auto-infers from image range or bit depth)
// @param max_val Upper normalization bound (NULL/NaN auto-infers from image range or bit depth)
ImageF32 mathGamma(const ImageF32& img,
                   float gamma,
                   float min_val = std::numeric_limits<float>::quiet_NaN(),
                   float max_val = std::numeric_limits<float>::quiet_NaN());

// Affine intensity remapping [old_min, old_max] -> [new_min, new_max] with optional
// gamma transform and output clipping. NaN old_min/old_max are inferred from finite img min/max.
// @param old_min(min=-1000, max=1000, step=1) Input black point mapped to new_min (NULL/NaN uses image min)
// @param old_max(min=-1000, max=1000, step=1) Input white point mapped to new_max (NULL/NaN uses image max)
// @param new_min(min=-1000, max=1000, step=1) Output target minimum intensity
// @param new_max(min=-1000, max=1000, step=1) Output target maximum intensity
// @param gamma(min>0, max=5, step=0.05) Nonlinear gamma exponent applied after linear scaling (1.0 = linear)
// @param clip TRUE clamps output strictly to [new_min, new_max]; FALSE allows extrapolation outside range
ImageF32 mathAdjust(const ImageF32& img,
                    float old_min = std::numeric_limits<float>::quiet_NaN(),
                    float old_max = std::numeric_limits<float>::quiet_NaN(),
                    float new_min = 0.0f,
                    float new_max = 255.0f,
                    float gamma = 1.0f,
                    bool clip = false);

ImageF32 mathExp(const ImageF32& img);

// @param eps(min=0, max=1, step=0.01, strict_min=T) Non-negative offset added inside log(max(img + eps, 1e-12))
ImageF32 mathLog(const ImageF32& img, float eps = 0.0f);

ImageF32 mathSquare(const ImageF32& img);

ImageF32 mathSqrt(const ImageF32& img);

// @param div_zero Replacement value where pixel is zero (|img| <= 1e-12)
ImageF32 mathReciprocal(const ImageF32& img, float div_zero = 0.0f);

// @param exponent(min=-5, max=5, step=0.1) Real power exponent applied pixelwise: img^exponent
ImageF32 mathPow(const ImageF32& img, float exponent);

// ============================================================================
// Masked / Whole-Image Pixel Assignment (ImageF32 -> ImageF32)
// ============================================================================

// Set pixels to scalar `value` everywhere (mask == nullptr), inside mask (invert == false),
// or outside mask (invert == true).
// @param value Scalar fill value written to selected pixels
// @param invert TRUE writes outside mask (mask == 0); FALSE writes inside mask (mask > 0)
ImageF32 mathSetScalar(const ImageF32& img,
                       float value,
                       const MaskU8* mask = nullptr,
                       bool invert = false);

// Copy pixels from `src` into `img` everywhere (mask == nullptr), inside mask (invert == false),
// or outside mask (invert == true).
// @param invert TRUE copies outside mask (mask == 0); FALSE copies inside mask (mask > 0)
ImageF32 mathSetImage(const ImageF32& img,
                      const ImageF32& src,
                      const MaskU8* mask = nullptr,
                      bool invert = false);

} // namespace tools
} // namespace fia
