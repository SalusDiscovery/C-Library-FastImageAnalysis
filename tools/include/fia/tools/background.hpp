#pragma once

#include "fia/tools/types.hpp"

namespace fia {
namespace tools {

// Circular-neighborhood local standard deviation filter (edge-clamped, matches ImageJ RankFilters.STDEV).
ImageF32 localStdDev2D(const ImageF32& img, float radius = 2.0f);

struct VarianceWeightsResult {
    ImageF32 weights;
    ImageF32 local_sd;
    float mode = 0.0f;
    float mad = 0.0f;
};

// Compute inverse-variance background weights from circular local SD via lower-half histogram
// first-mode quadratic regression (exact port of JEX ImageUtility.getImageVarianceWeights).
VarianceWeightsResult computeVarianceWeights(const ImageF32& img,
                                             float var_radius = 2.0f,
                                             float scale = 2.0f);

enum class WeightedMeanOp : uint8_t {
    Subtract = 0,
    Background = 1,
    Divide = 2,
    Threshold = 3,
    SubtractAndThreshold = 4,
    DivideAndThreshold = 5
};

struct WeightedMeanConfig {
    WeightedMeanOp operation = WeightedMeanOp::Subtract;
    float mean_radius = 50.0f;        // Gaussian smoothing scale (sigma = 0.4 * mean_radius)
    float mean_outer_radius = 0.0f;   // Kernel cutoff radius in px (<= 0 auto-uses 5 * sigma)
    float var_radius = 2.0f;          // Local SD filter radius for automatic background weighting
    float sub_scale = 2.0f;           // Inverse-variance exponent for background subtraction/division
    float thresh_scale = 0.75f;       // Inverse-variance exponent for local SNR thresholding
    float nominal = 0.0f;             // Constant offset added after subtraction/division
    float threshold_sigma = 0.0f;     // >0: mask(SNR >= sigma); ==0: SNR image only; <0: brightfield weight mask
    float darkfield = 0.0f;           // Dark-field offset subtracted prior to division modes
};

struct WeightedMeanResult {
    ImageF32 image;      // Corrected image (or background when operation == Background)
    ImageF32 background; // Estimated weighted Gaussian background surface
    ImageF32 snr;        // Local signal-to-noise ratio image (populated in threshold modes when sigma >= 0)
    MaskU8 mask;         // Binary foreground mask (populated when threshold_sigma != 0 in threshold modes)
};

// Variance-weighted (or custom-weight) Gaussian background estimation, subtraction/division flat-fielding,
// and local SNR / brightfield thresholding (exact port of JEX WeightedMeanFilter).
WeightedMeanResult weightedMeanFilter(const ImageF32& img,
                                      const WeightedMeanConfig& cfg = {},
                                      const ImageF32* custom_weights = nullptr,
                                      const ImageF32* flat_field = nullptr);

// ImageJ-compatible Sliding Paraboloid (exact O(W*H) 2D parabolic opening) or Rolling Ball
// background subtraction / estimation.
ImageF32 rollingBallBackground(const ImageF32& img,
                               float radius = 50.0f,
                               bool light_background = false,
                               bool paraboloid = true,
                               bool presmooth = true,
                               bool create_background = false);

// Power-law radial decay kernel K(r) = 1 / (1 + (r / radius)^power) convolved via 2D FFT
// with power-of-2 edge-replicated padding (exact port of JEX_ImageFilters.getDecayKernel + convolve).
ImageF32 decayKernelConvolve(const ImageF32& img,
                             float radius = 5.0f,
                             float power = 3.5f);

} // namespace tools
} // namespace fia
