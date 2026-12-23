#pragma once

#include "fia/tools/background.hpp"
#include "fia/tools/types.hpp"

#include <string>

namespace fia {
namespace tools {

// Result of sampling intensity background statistics from an annulus outside a circle.
struct ExteriorStatsResult {
    float median = 0.0f;
    float mad = 1e-6f;
    MaskU8 mask;                 // 1 inside [R + ext_gap_px, R + ext_gap_px + ext_width_px]
};

// Configuration for computeWallEvidenceMap() (strictly positive-affine exposure-invariant).
struct WallEvidenceConfig {
    float var_radius = 2.0f;         // @param(min=1, max=25, step=0.5, strict_min=T) Local SD disk radius (px)
    float var_scale = 2.0f;          // @param(min>0, max=10, step=0.25) Lorentzian sharpness exponent p
    float r_in_frac = 0.56f;         // @param(min=0, max=1, step=0.02) Inner annulus fraction of tube radius R
    float r_out_frac = 0.94f;        // @param(min=0.2, max=1.2, step=0.02) Outer annulus fraction of tube radius R
    float r_in_px = -1.0f;           // Optional explicit inner radius in px (>= 0 overrides r_in_frac)
    float r_out_px = -1.0f;          // Optional explicit outer radius in px (>= 0 overrides r_out_frac)
    float floor_mad_mult = 2.5f;     // @param(min=0, max=10, step=0.1) Background floor multiplier in exterior MAD units
    float floor_soft_mad = -1.0f;    // Sigmoid softness in MAD units (< 0 auto-uses max(0.6 * floor_mad_mult, 0.75))
    float ext_gap_frac = 0.05f;      // Exterior ring inner gap as fraction of R
    float ext_width_frac = 0.10f;    // Exterior ring radial width as fraction of R
    float sd_outlier_k = 2.0f;       // Lorentzian outlier rejection scale multiplier k
    float sd_min_rel_scale = 0.20f;  // Minimum relative SD scale floor (quantization guard for 8-bit images)
};

// Output of computeWallEvidenceMap().
struct WallEvidenceResult {
    ImageF32 wall_map;
    ImageF32 var_weights;
    ImageF32 above_bg;
    MaskU8 ext_mask;
    float ext_median = 0.0f;
    float ext_mad = 1e-6f;
    float sd_mode = 0.0f;
    float sd_scale = 1.0f;
    std::string sd_source;
    float r_in_px = 0.0f;
    float r_out_px = 0.0f;
};

// Sample median, MAD (1.4826-scaled with IQR fallback), and annulus mask outside circle (cx, cy, radius).
ExteriorStatsResult computeExteriorRingStats(const ImageF32& img,
                                             float cx,
                                             float cy,
                                             float radius,
                                             float ext_gap_px,
                                             float ext_width_px);

// Compute exposure-invariant tube wall evidence map (smoothness weights * above-background gate)
// completely in C++17 (zero-copy for rfia and directly reusable from WASM).
WallEvidenceResult computeWallEvidenceMap(const ImageF32& img,
                                          float cx,
                                          float cy,
                                          float radius,
                                          const WallEvidenceConfig& cfg = {});

} // namespace tools
} // namespace fia
