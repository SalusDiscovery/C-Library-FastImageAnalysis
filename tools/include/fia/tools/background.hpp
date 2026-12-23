#pragma once

#include "fia/tools/types.hpp"

#include <string>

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

// Result of Lorentzian-weighted robust noise estimation on finite non-zero values.
struct RobustSdStats {
    float mode = 0.0f;           // Robust Lorentzian-weighted center of non-zero finite samples
    float scale = 1.0f;          // Robust Lorentzian-weighted SD with quantization floor
    int count = 0;               // Number of non-zero finite samples used
    std::string source;          // "mask_weighted", "image_weighted", or "flat"
};

// Robust Cauchy/Lorentzian-weighted center and scale on finite non-zero values (e.g. local SD or gradient magnitude).
// Optionally restricts sampling to `mask > 0`. Returns count == 0 when fewer than 16 valid samples exist.
// @param k(name="Outlier Rejection Width (MAD)", min>0, max=10, step=0.25) Cauchy weighting width multiplier around the initial median
// @param min_rel_scale(name="Quantization Floor Ratio", min>0, max=1, step=0.05) Minimum relative scale floor (scale >= min_rel_scale * mode) preventing quantized 8-bit collapse
RobustSdStats estimateRobustSdStats(const ImageF32& local_sd,
                                    const MaskU8* mask = nullptr,
                                    float k = 2.0f,
                                    float min_rel_scale = 0.20f);

// Result of estimateBackgroundNoise().
struct BackgroundNoiseResult {
    float mode = 0.0f;           // Robust Lorentzian-weighted background center
    float scale = 1.0f;          // Robust Lorentzian-weighted background scale (with quantization floor)
    float floor = 0.0f;          // Suggested background noise cutoff (mode + noise_k * scale)
    int count = 0;               // Number of non-zero finite samples used
    std::string source;          // "mask_weighted", "rbf_weighted", "image_weighted", or "flat"
    MaskU8 bg_mask;              // Resolved binary background mask (0/1) when located automatically
};

// Estimate robust background noise from `values` inside `noise_mask`, or automatically locate
// background pixels via the lowest `bg_pct`% of a sliding-paraboloid rolling-ball subtraction on
// `ref_img` (defaults to `values` when NULL), then run estimateRobustSdStats().
// @param values Single-channel image or derived map (e.g., gradient magnitude, local SD) whose background noise stats are measured
// @param noise_mask Optional binary mask marking background reference pixels (NULL = auto sliding-paraboloid lowest bg_pct%)
// @param ref_img Optional reference image used to locate flat/dark background when noise_mask is NULL (NULL = uses `values`)
// @param bg_radius(name="Background Ball Radius (px)", min=3, max=150, step=1, strict_min=T) Sliding-paraboloid radius in pixels (larger than target features) used to identify background when noise_mask is NULL; increase for larger objects
// @param bg_pct(name="Background Percentile (%)", min=1, max=50, step=1, strict=T) Lowest percentage of paraboloid rolling-ball residual pixels sampled as background when noise_mask is NULL
// @param noise_k(name="Noise Floor Multiplier (SD)", min=0, max=6, step=0.25, strict_min=T) Multiplier setting floor = mode + noise_k * scale (higher raises the noise floor conservatively)
BackgroundNoiseResult estimateBackgroundNoise(const ImageF32& values,
                                              const MaskU8* noise_mask = nullptr,
                                              const ImageF32* ref_img = nullptr,
                                              float bg_radius = 25.0f,
                                              float bg_pct = 5.0f,
                                              float noise_k = 1.5f);

} // namespace tools
} // namespace fia
