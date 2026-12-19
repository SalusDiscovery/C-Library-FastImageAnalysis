#pragma once

#include "fia/tools/types.hpp"

namespace fia {
namespace tools {

// Circular-neighborhood local standard deviation filter (edge-clamped, matches ImageJ RankFilters.STDEV).
// @param radius(min=1, max=25, step=0.5, strict_min=T)
ImageF32 localStdDev2D(const ImageF32& img, float radius = 2.0f);

struct VarianceWeightsResult {
    ImageF32 weights;
    ImageF32 local_sd;
    float mode = 0.0f;
    float mad = 0.0f;
};

// Compute inverse-variance background weights from circular local SD via lower-half histogram
// first-mode quadratic regression (exact port of JEX ImageUtility.getImageVarianceWeights).
// @param var_radius(min=1, max=25, step=0.5, strict_min=T)
// @param scale(min>0, max=10, step=0.25)
VarianceWeightsResult computeVarianceWeights(const ImageF32& img,
                                             float var_radius = 2.0f,
                                             float scale = 2.0f,
                                             bool filter_sd_zeros = false);

enum class WeightedMeanOp : uint8_t {
    Subtract = 0,
    Background = 1,
    Divide = 2,
    Threshold = 3,
    SubtractAndThreshold = 4,
    DivideAndThreshold = 5
};

struct WeightedMeanResult {
    ImageF32 image;       // Corrected image (or background when operation == Background)
    ImageF32 background;  // Estimated weighted Gaussian background surface
    ImageF32 snr;         // Local signal-to-noise ratio image (populated in threshold modes when sigma >= 0)
    MaskU8 mask;          // Binary foreground mask (populated when threshold_sigma != 0 in threshold modes)
    ImageF32 var_weights; // Continuous variance weights (or custom weights) used for background estimation
};

// Variance-weighted (or custom-weight) Gaussian background estimation, subtraction/division flat-fielding,
// and local SNR / brightfield thresholding (exact port of JEX WeightedMeanFilter).
// @param mean_radius(min>0, max=300, step=1) Gaussian smoothing scale (sigma = 0.4 * mean_radius)
// @param var_radius(min=1, max=25, step=0.5, strict_min=T) Local SD disk radius for automatic background weighting
// @param sub_scale(min>0, max=10, step=0.25) Inverse-variance exponent for background subtraction/division
// @param thresh_scale(min>0, max=10, step=0.25) Inverse-variance exponent for local SNR thresholding
// @param nominal(min=-1000, max=1000, step=1) Constant offset added after subtraction/division
// @param threshold_sigma(min=-10, max=10, step=0.25) >0: mask(SNR >= sigma); ==0: SNR image only; <0: brightfield weight mask
// @param darkfield(min=0, max=1000, step=1) Dark-field offset subtracted prior to division modes
// @param mean_outer_radius(min=0, max=500, step=5, strict_min=T) Kernel cutoff radius in px (0 auto-uses 5 * sigma)
WeightedMeanResult weightedMeanFilter(const ImageF32& img,
                                      WeightedMeanOp operation = WeightedMeanOp::Subtract,
                                      float mean_radius = 50.0f,
                                      float var_radius = 2.0f,
                                      float sub_scale = 2.0f,
                                      float thresh_scale = 0.75f,
                                      float nominal = 0.0f,
                                      float threshold_sigma = 0.0f,
                                      float darkfield = 0.0f,
                                      float mean_outer_radius = 0.0f,
                                      bool filter_sd_zeros = false,
                                      const ImageF32* custom_weights = nullptr,
                                      const ImageF32* flat_field = nullptr);

// ImageJ-compatible Sliding Paraboloid (exact O(W*H) 2D parabolic opening) or Rolling Ball
// background subtraction / estimation.
// @param radius(min>0, max=250, step=1)
ImageF32 rollingBallBackground(const ImageF32& img,
                               float radius = 50.0f,
                               bool light_background = false,
                               bool paraboloid = true,
                               bool presmooth = true,
                               bool create_background = false);

// Power-law radial decay kernel K(r) = 1 / (1 + (r / radius)^power) convolved via 2D FFT
// with power-of-2 edge-replicated padding (exact port of JEX_ImageFilters.getDecayKernel + convolve).
// @param radius(min>0, max=50, step=0.5)
// @param power(min>0, max=10, step=0.1)
ImageF32 decayKernelConvolve(const ImageF32& img,
                             float radius = 5.0f,
                             float power = 3.5f);

} // namespace tools
} // namespace fia
