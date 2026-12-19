#pragma once

#include "fia/tools/types.hpp"

namespace fia {
namespace tools {

// Circular-neighborhood local standard deviation filter (edge-clamped, matches ImageJ RankFilters.STDEV).
// @param radius(min=1, max=25, step=0.5, strict_min=T) Circular neighborhood disk radius in pixels
ImageF32 localStdDev2D(const ImageF32& img, float radius = 2.0f);

struct VarianceWeightsResult {
    ImageF32 weights;
    ImageF32 local_sd;
    float mode = 0.0f;
    float mad = 0.0f;
};

// Compute inverse-variance background weights from circular local SD via lower-half histogram
// first-mode quadratic regression (exact port of JEX ImageUtility.getImageVarianceWeights).
// @param var_radius(min=1, max=25, step=0.5, strict_min=T) Circular local standard-deviation disk radius in pixels
// @param scale(min>0, max=10, step=0.25) Inverse-variance sharpness exponent p in 1 / (1 + z^p)
// @param filter_sd_zeros Exclude local_sd <= 0 pixels (e.g., dead/masked borders) when estimating SD mode & MAD
VarianceWeightsResult computeVarianceWeights(const ImageF32& img,
                                             float var_radius = 2.0f,
                                             float scale = 2.0f,
                                             bool filter_sd_zeros = true);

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
// @param operation Operation mode: subtract, background, divide, threshold, subtract_and_threshold, or divide_and_threshold
// @param mean_radius(min>0, max=300, step=1) Gaussian background smoothing radius in px (sigma = 0.4 * mean_radius)
// @param var_radius(min=1, max=25, step=0.5, strict_min=T) Circular local SD disk radius in px for automatic background weighting
// @param sub_scale(min>0, max=10, step=0.25) Inverse-variance weight sharpness exponent for background subtraction/division
// @param thresh_scale(min>0, max=10, step=0.25) Inverse-variance weight sharpness exponent for local SNR thresholding
// @param nominal(min=-1000, max=1000, step=1) Constant intensity offset added back after subtraction/division
// @param threshold_sigma(min=-10, max=10, step=0.25) Threshold in threshold modes: >0 masks SNR >= sigma; 0 outputs SNR only; <0 brightfield weight mask
// @param darkfield(min=0, max=1000, step=1) Dark-field baseline subtracted prior to division flat-fielding
// @param mean_outer_radius(min=0, max=500, step=5, strict_min=T) Explicit Gaussian kernel cutoff radius in px (0 auto-uses 5 * sigma)
// @param filter_sd_zeros Exclude local_sd <= 0 pixels (e.g., dead/masked borders) when estimating SD mode & MAD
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
                                      bool filter_sd_zeros = true,
                                      const ImageF32* custom_weights = nullptr,
                                      const ImageF32* flat_field = nullptr);

// ImageJ-compatible Sliding Paraboloid (exact O(W*H) 2D parabolic opening) or Rolling Ball
// background subtraction / estimation.
// @param radius(min>0, max=250, step=1) Rolling ball or sliding paraboloid radius in px (larger than foreground objects)
// @param light_background TRUE for dark objects on bright background (inverts envelope direction); FALSE for bright objects on dark background
// @param paraboloid TRUE uses exact O(W*H) sliding paraboloid; FALSE uses classic downsampled hemisphere rolling ball
// @param presmooth Apply 3x3 mean smoothing before envelope estimation to suppress single-pixel noise dips
// @param create_background TRUE returns the estimated background surface; FALSE returns the background-subtracted image
ImageF32 rollingBallBackground(const ImageF32& img,
                               float radius = 50.0f,
                               bool light_background = false,
                               bool paraboloid = true,
                               bool presmooth = true,
                               bool create_background = false);

// Power-law radial decay kernel K(r) = 1 / (1 + (r / radius)^power) convolved via 2D FFT
// with power-of-2 edge-replicated padding (exact port of JEX_ImageFilters.getDecayKernel + convolve).
// @param radius(min>0, max=50, step=0.5) Half-weight decay radius R in px where K(R) = 0.5
// @param power(min>0, max=10, step=0.1) Radial falloff exponent p in 1 / (1 + (r / R)^p)
ImageF32 decayKernelConvolve(const ImageF32& img,
                             float radius = 5.0f,
                             float power = 3.5f);

} // namespace tools
} // namespace fia
