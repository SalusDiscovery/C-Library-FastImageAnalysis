#pragma once

#include "fia/tools/edge_snap.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/geometry.hpp"
#include "fia/tools/types.hpp"

#include <cstdint>
#include <vector>

namespace fia {
namespace tools {

// Common edge, noise-floor, and robust-weighting configuration shared across snapping tools.
struct SnapEngineParams {
    EdgeInputMode input_mode = EdgeInputMode::RawIntensity;
    EdgePolarity polarity = EdgePolarity::StartAny;
    bool adaptive_noise = true;
    float noise_mult = 3.5f;
    float intensity_edge_frac = 0.015f;
    float min_edge_strength = 2.0f;
    float min_step_contrast = 8.0f;
    float intensity_step_frac = 0.06f;
    float outer_step_lo = 1.0f;
    float outer_step_hi = 3.5f;
    float edge_saturation = 22.0f;
    float min_uniformity = 0.45f;
    float region_sigma_mult = 4.5f;

    RobustWeightMode robust_mode = RobustWeightMode::Cauchy;
    float robust_delta = 0.45f;
    float robust_power_p = 2.0f;
    bool consistency_weighting = true;
};

// Adaptive interior (outward) or exterior (inward) baseline intensity & gradient noise model.
struct SnapRegionModel {
    float median_val = 0.0f;
    float sigma_val = 1.0f;
    float grad_noise = 0.0f;
    float eff_edge_thresh = 2.0f;
    float eff_step_thresh = 8.0f;
    float region_tol = 20.0f;
};

// Result of a Local Saturated Radon first-consensus-ridge scan (outward OR inward).
struct RadonRidgeHit {
    bool found = false;
    float sub_idx = 0.0f;
    float score = 0.0f;
    float uniformity = 0.0f;
    float max_env_seen = 0.0f;
    int best_iv_seen = 0;
};

// Per-station hybrid Continuous Newton / Gauss-Newton normal-equation term.
struct StationNewtonTerm {
    double weight_c = 0.0; // Positive-definite curvature / Gauss-Newton weight
    double grad_g = 0.0;   // Signed normal gradient term
    float peak_v = 0.0f;   // Nearest local ridge peak offset from v=0
    float peak_e = 0.0f;   // Saturated ridge peak strength
};

// ============================================================================
// Core 1D / 2D Signal & Weight Primitives
// ============================================================================

float snapMedianOf(std::vector<float> v);
float snapSoftSaturate(float x, float e_sat);
// Project a signed gradient along the migration direction (outward: +G.N_out, inward: -G.N_out)
// using StartLight (intensity drops) / StartDark (intensity rises) / StartAny.
float snapProjectPolarity(float signed_migration_grad, EdgePolarity polarity);
float snapRobustWeight(float r, RobustWeightMode mode, float delta, float power_p);

void snapEvalCatmullRom1D(const std::vector<float>& arr, float idx,
                          float& val, float& d1, float& d2);
float snapEvalLinear1D(const std::vector<float>& arr, float idx);

// Homography-aware sampling on GradientField2D:
// Returns directional derivative along `unit_normal_rect` in intensity-per-image-pixel units.
float sampleFieldNormalGradRect(const GradientField2D& field,
                                Point2f p_rect,
                                Point2f unit_normal_rect,
                                const Homography3x3* H = nullptr);

// Homography-aware 2D gradient vector in rectified space (unit-scaled to intensity-per-image-pixel).
Point2f sampleFieldGradRect(const GradientField2D& field,
                            Point2f p_rect,
                            const Homography3x3* H = nullptr);

float sampleFieldSmoothRect(const GradientField2D& field,
                            Point2f p_rect,
                            const Homography3x3* H = nullptr);

// Compute a tight padded ROI in source image coordinates enclosing a search circle in rectified space.
Rect computePaddedCircleROI(const ImageF32& img,
                            Point2f center_rect,
                            float radius_rect,
                            float margin_px,
                            const Homography3x3* H = nullptr);

// Compute a tight padded ROI in source image coordinates enclosing a polygon in rectified space.
Rect computePaddedPolygonROI(const ImageF32& img,
                             const std::vector<Point2f>& poly_rect,
                             float margin_rect,
                             float margin_px,
                             const Homography3x3* H = nullptr);

// ============================================================================
// Stage 0: Adaptive Disk / Ring / Perimeter Region Models
// ============================================================================

SnapRegionModel estimateDiskRegionModel(const GradientField2D& field,
                                        Point2f center_rect,
                                        float disk_radius,
                                        const SnapEngineParams& params,
                                        const Homography3x3* H = nullptr);

SnapRegionModel estimateRingRegionModel(const GradientField2D& field,
                                        Point2f center_rect,
                                        float outer_radius,
                                        float ring_width,
                                        const SnapEngineParams& params,
                                        const Homography3x3* H = nullptr);

SnapRegionModel estimatePerimeterRegionModel(const GradientField2D& field,
                                             const std::vector<Point2f>& poly_rect,
                                             const SnapEngineParams& params,
                                             const Homography3x3* H = nullptr);

// ============================================================================
// Stage 1 / Stage 2: O(n) Sustained Step Mask & Local Saturated Radon Scanner
// ============================================================================

// Precompute O(n) sustained contrast step mask along a smoothed 1D profile whose index
// increases in the OUTWARD direction (inner = smaller index, outer = larger index).
// `outward == true`: checks start=inner -> target=outer; `outward == false`: checks start=outer -> target=inner.
std::vector<uint8_t> precomputeSustainedStepMask1D(const std::vector<float>& smooth_prof,
                                                   float step_v,
                                                   const SnapEngineParams& params,
                                                   const SnapRegionModel& model,
                                                   bool outward = true);

// Unified outward (dir = +1) or inward (dir = -1) Local Saturated Radon first-ridge scanner
// over a cyclic family of M parallel 1D profiles (`e_raw[M][n_v]`, `e_sat[M][n_v]`, `step_ok[M][n_v]`).
// Sweeps from `iv_start` to `iv_end` (inclusive) in steps of `sweep_dir` (+1 outward, -1 inward).
RadonRidgeHit scanCyclicLocalRadonRidge(const std::vector<std::vector<float>>& e_raw,
                                        const std::vector<std::vector<float>>& e_sat,
                                        const std::vector<std::vector<uint8_t>>& step_ok,
                                        int center_station,
                                        int win_half,
                                        const float* slopes,
                                        int num_slopes,
                                        int iv_start,
                                        int iv_end,
                                        int sweep_dir,
                                        float step_v,
                                        float sat_thresh,
                                        const SnapEngineParams& params,
                                        const SnapRegionModel& model);

// ============================================================================
// Stage 3: Shared Hybrid Continuous Newton / Gauss-Newton Station Term Builder
// ============================================================================

// Evaluates Catmull-Rom derivatives + M-estimator + self-consistency weights across M stations
// centered at `idx_zero_f`, returning per-station (weight_c, grad_g) ready for 3-DOF Circle Newton,
// K-DOF B-Spline Newton, or any linear/curved geometric Jacobian.
std::vector<StationNewtonTerm> buildStationNewtonTerms(const std::vector<std::vector<float>>& e_sat,
                                                       float v_min,
                                                       float step_v,
                                                       float idx_zero_f,
                                                       float search_half_band,
                                                       float ridge_sigma,
                                                       float sat_thresh,
                                                       const SnapEngineParams& params,
                                                       float* out_median_e = nullptr);

} // namespace tools
} // namespace fia
