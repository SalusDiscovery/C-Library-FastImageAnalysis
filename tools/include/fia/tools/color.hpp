#pragma once

#include "fia/tools/types.hpp"

namespace fia {
namespace tools {

enum class ChannelMode : uint8_t {
    Red = 0,
    Green = 1,
    Blue = 2,
    Luma = 3,          // Rec. 709 luma: 0.2126 R + 0.7152 G + 0.0722 B
    GreenOverRed = 4,  // G / max(R, 1)
    RedOverGreen = 5   // R / max(G, 1)
};

// Extract a single float32 channel (0..255 scale for R/G/B/Luma; raw ratio for G/R and R/G)
// in a single fused pass with optional ROI crop and 90-degree clockwise rotation (0, 90, 180, 270).
// @param mode Channel extraction mode: red, green, blue, luma, green_over_red, or red_over_green
// @param rotate_cw_deg Clockwise rotation angle in degrees (0, 90, 180, or 270)
ImageF32 extractChannel(const ImageView& src,
                        ChannelMode mode = ChannelMode::Green,
                        Rect roi = {},
                        int rotate_cw_deg = 0);

// Bilinear sample at floating-point (x, y) in image coordinates.
// Clamps coordinates to image edges when clamp_border is true; otherwise returns border_val outside bounds.
// @param x Subpixel x-coordinate (0 = left edge, +x right)
// @param y Subpixel y-coordinate (0 = top edge, +y down)
// @param clamp_border TRUE clamps out-of-bounds coordinates to border pixels; FALSE returns border_val
// @param border_val Constant value returned outside image bounds when clamp_border is FALSE
float sampleBilinear(const ImageF32& img, float x, float y,
                     bool clamp_border = true, float border_val = 0.0f);

// Sample an oriented rectangular patch centered at `center` with primary axis along `angle_deg`
// (0 deg = +x horizontal right; positive = clockwise in standard image coordinates with +y down).
// Each patch pixel advances by `src_step_x` / `src_step_y` source pixels (1.0 = native 1:1 resolution).
// @param angle_deg(min=-180, max=180, step=1) Patch orientation in degrees (0 = +x right, positive clockwise)
// @param out_w(min=1, max=4096, step=1, strict_min=T) Output patch width in pixels
// @param out_h(min=1, max=4096, step=1, strict_min=T) Output patch height in pixels
// @param src_step_x(min>0, max=10, step=0.1) Source pixels advanced per output column (1.0 = native 1:1)
// @param src_step_y(min>0, max=10, step=0.1) Source pixels advanced per output row (1.0 = native 1:1)
// @param clamp_border TRUE clamps out-of-bounds samples to image edge; FALSE fills with border_val
// @param border_val Fill value outside source image bounds when clamp_border is FALSE
ImageF32 sampleOrientedPatch(const ImageF32& src,
                             Point2f center,
                             float angle_deg,
                             int out_w,
                             int out_h,
                             float src_step_x = 1.0f,
                             float src_step_y = 1.0f,
                             bool clamp_border = true,
                             float border_val = 0.0f);

// Anti-aliased area/box-averaged downsampling by an integer factor (>= 1).
// Never skips pixels, preventing high-frequency aliasing and boosting coarse SNR.
// @param factor(min=1, max=16, step=1, strict_min=T) Integer downsampling factor (averages factor x factor blocks)
ImageF32 downsampleArea(const ImageF32& src, int factor);

// Anti-aliased area-averaged downsampling so max(width, height) <= max_dim.
// Sets out_scale = dst_dim / src_dim (<= 1.0).
// @param max_dim(min=1, max=4096, step=16, strict_min=T) Maximum allowed output width or height in pixels
ImageF32 downsampleToMaxDim(const ImageF32& src, int max_dim, float& out_scale);

// Focus/sharpness metric: variance of the discrete 3x3 Laplacian response inside roi (or full image).
float computeLaplacianVariance(const ImageF32& img, Rect roi = {});

// Result of exposure-invariant, noise-guarded focus measurement.
struct FocusResult {
    float focus = 0.0f;       // Contrast-normalized bandpass gradient RMS around background mode (1/px; higher = sharper)
    float snr = 0.0f;         // Top-edge gradient SNR relative to background noise floor
    bool low_signal = true;   // TRUE when signal is too weak or noisy (snr < min_snr or < 32 pixels) to trust focus
};

// Exposure-invariant, noise-guarded optical focus metric inside `region_mask` (or auto non-background
// foreground when NULL). Normalizes noise-floored Scharr gradient magnitudes by interior contrast
// (`I_99 - I_05`) and measures their RMS deviation around the lowest gradient mode (1/px).
// @param img Single-channel 2D image to evaluate for optical sharpness
// @param region_mask Optional binary mask limiting focus evaluation to a target region (NULL = auto non-background scene)
// @param noise_mask Optional binary mask marking background pixels for noise estimation (NULL = auto lowest-5% paraboloid rolling-ball background)
// @param noise_radius(name="Noise Filter Radius (px)", min=0, max=10, step=0.5, strict_min=T) Gaussian pre-smoothing radius in pixels (sigma = 0.4 * radius) applied before measuring edge gradients. Default 1.5 px (sigma = 0.6 px) suppresses single-pixel camera noise while keeping sharp edges intact. Set to 0 only on noise-free images; increase to 2.5-5 px on heavily grainy images (larger values blur fine features and lower the measured focus score).
// @param min_snr(name="Low SNR Flag Thresh", min=0, max=20, step=0.5, strict_min=T) Minimum top-edge gradient SNR below which `low_signal` is flagged TRUE (default 2.5). Raise (e.g. 4-5) to flag dim early-timepoint frames more strictly; set to 0 to disable SNR flagging.
FocusResult measureFocus(const ImageF32& img,
                         const MaskU8* region_mask = nullptr,
                         const MaskU8* noise_mask = nullptr,
                         float noise_radius = 1.5f,
                         float min_snr = 2.5f);

// Glare/saturation metric: fraction of pixels >= thresh inside roi (or full image), in [0, 1].
// @param thresh Intensity threshold at or above which pixels count as saturated
float computeSaturationFraction(const ImageF32& img, float thresh = 252.0f, Rect roi = {});

} // namespace tools
} // namespace fia
