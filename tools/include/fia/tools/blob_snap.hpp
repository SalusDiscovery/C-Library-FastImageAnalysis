#pragma once

#include "fia/tools/edge_snap.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/geometry.hpp"
#include "fia/tools/types.hpp"

#include <array>
#include <vector>

namespace fia {
namespace tools {

// Policy for redistributing closed periodic cubic B-spline control points as perimeter grows or deforms.
enum class SplineRedistributeMode {
    UniformPhaseLocked,   // Phase-locked to prior anchor; strictly uniform arc-length handle_spacing
    CurvatureWeighted,    // Smoothly clusters extra handles around high-|kappa| bends via dS = (1 + w*h*|kappa|) ds
    MaxCurvatureAnchored  // Anchors redistribution symmetrically around dominant max-|kappa| peak (falls back to phase-locked on flat curvature)
};

// Geometric constraint on the snapped closed boundary.
enum class BlobShapeConstraint {
    FreeSpline, // K-DOF closed periodic uniform cubic B-spline (arbitrary convex & non-convex shapes)
    Circular    // 3-DOF exact circle (cx, cy, R) via MSAC+Taubin + 3-DOF Continuous Circle Newton
};

// How to initialize the closed spline when expanding outward from a single interior seed point.
enum class BlobInitMode {
    PolarRadon, // Stage 1 Polar Local Saturated Radon visibility core from seed (1-shot for star-convex + portals for non-star-convex)
    SeedCircle  // Start from a small circle around seed and expand purely via Stage 2 Curvilinear-Ribbon Radon
};

struct BlobSnapConfig {
    // Migration direction & shape constraint
    bool outward = true; // true = expand outward from interior seed/circle/contour; false = cinch inward from enclosing circle/contour
    BlobShapeConstraint shape = BlobShapeConstraint::FreeSpline;

    // Spline geometry & boundary stiffness
    float handle_spacing = 12.0f;         // @param(min>0, max=100, step=0.5) Target arc-length spacing between spline handles
    int min_control_points = 8;           // @param(min=3, max=64, step=1, strict_min=T) Minimum K for closed periodic cubic B-spline
    int max_control_points = 128;         // @param(min=4, max=512, step=4, strict_min=T) Safety cap on K
    SplineRedistributeMode redistribute_mode = SplineRedistributeMode::UniformPhaseLocked;
    float curvature_weight = 0.75f;       // @param(min=0, max=5, step=0.05, strict_min=T) > 0 clusters handles near bends
    int samples_per_span = 4;             // @param(min=1, max=32, step=1, strict_min=T) Curvilinear ribbon stations per B-spline span

    // Initialization & search bounds
    BlobInitMode init_mode = BlobInitMode::PolarRadon;
    float min_radius = 2.5f;              // @param(min=0, max=100, step=0.5, strict_min=T) Inner deadzone around seed or minimum target circle radius
    float max_radius = 150.0f;            // @param(min>0, max=500, step=2) Max search radius from seed
    int polar_rays = 72;                  // @param(min=8, max=360, step=4, strict_min=T) Angular rays for Stage 1 Polar Local Radon & Circular Newton
    float seed_sample_radius = 4.0f;      // @param(min>0, max=50, step=0.5) Disk radius around seed or perimeter ring width
    bool allow_offcenter_rescue = true;   // When outward == false: auto re-center if initial enclosing circle center lies outside object

    // 2D GradientField & Edge model (mirrors EdgeSnapConfig for API consistency)
    float grad_sigma = 1.1f;              // @param(min=0, max=10, step=0.1, strict_min=T) 2D isotropic Gaussian sigma for GradientField2D
    EdgeInputMode input_mode = EdgeInputMode::RawIntensity;
    EdgePolarity polarity = EdgePolarity::StartAny; // Seed/start intensity: StartLight, StartDark, StartAny
    bool adaptive_noise = true;           // Floor thresholds using median interior/exterior gradient magnitude
    float noise_mult = 3.5f;              // @param(min=0, max=20, step=0.25, strict_min=T) Multiplier on estimated baseline gradient noise
    float intensity_edge_frac = 0.015f;   // @param(min=0, max=1, step=0.005, strict=T) RawIntensity gradient floor as fraction of intensity scale
    float min_edge_strength = 2.0f;       // @param(min=0, max=100, step=0.5, strict_min=T) Absolute minimum gradient / edge strength
    float min_step_contrast = 8.0f;       // @param(min=0, max=255, step=1, strict_min=T) Minimum sustained intensity step across boundary
    float intensity_step_frac = 0.06f;    // @param(min=0, max=1, step=0.01, strict=T) RawIntensity step floor as fraction of intensity scale
    float outer_step_lo = 1.0f;           // @param(min=0, max=20, step=0.25, strict_min=T) Sustained outer-region check start past edge
    float outer_step_hi = 3.5f;           // @param(min>0, max=30, step=0.25) Sustained outer-region check end past edge
    float edge_saturation = 22.0f;        // @param(min>0, max=100, step=1) Soft M-estimator saturation E_sat
    float min_uniformity = 0.45f;         // @param(min=0, max=1, step=0.05, strict=T) Minimum fraction [0..1] of local arc stations supporting edge
    float smooth_sigma_steps = 1.4f;      // @param(min=0, max=10, step=0.1, strict_min=T) Ridge scale proxy when grad_sigma <= 0
    float step_v = 0.35f;                 // @param(min>0, max=5, step=0.05) Transverse ribbon / radial sampling resolution

    // Region-homogeneity leak guard (RawIntensity mode)
    bool use_interior_guard = true;       // Prevent portals or concavity bridges from leaking across faint edges
    float interior_sigma_mult = 4.5f;     // @param(min>0, max=20, step=0.25) Max deviation from reference region model before stopping

    // Expansion / Cinching & Continuous Newton polish
    int max_outer_iters = 24;             // @param(min=1, max=100, step=1, strict_min=T) Max Stage 2 ribbon-Radon migration/redistribution rounds
    int polish_iters = 5;                 // @param(min=0, max=30, step=1, strict_min=T) Stage 3 sub-pixel Continuous Newton iterations
    float migration_bend_stiffness = 0.35f; // @param(min=0, max=5, step=0.05, strict_min=T) Annealed bending stiffness during Stage 2 migration
    float final_bend_stiffness = 0.015f;    // @param(min=0, max=5, step=0.005, strict_min=T) Residual bending stiffness during Stage 3 polish
    float msac_inlier_tol = 1.5f;         // @param(min>0, max=20, step=0.1) Radial inlier tolerance for Circular Stage 2 MSAC+Taubin fit
    RobustWeightMode robust_mode = RobustWeightMode::Cauchy;
    float robust_delta = 0.45f;           // @param(min>0, max=10, step=0.05) M-estimator residual scale delta
    float robust_power_p = 2.0f;          // @param(min>0, max=10, step=0.1) Exponent p for GeneralizedPower
    bool consistency_weighting = true;    // Down-weight stations whose edge strength deviates from contour median
};

struct BlobSnapResult {
    bool valid = false;
    BlobShapeConstraint shape = BlobShapeConstraint::FreeSpline;
    bool outward = true;

    std::vector<Point2f> control_points_rect; // Closed periodic cubic B-spline control points P_k (positive-area order)
    std::vector<Point2f> control_points_img;  // Same projected through H (or identical if H == nullptr)
    std::vector<Point2f> contour_rect;        // Densely evaluated smooth closed spline polyline
    std::vector<Point2f> contour_img;
    std::vector<Point2f> init_contour_rect;   // Stage 1 initial contour / Polar Radon hits (for diagnostics & overlays)
    std::vector<float> curvature;             // Signed curvature kappa(s) along contour_rect (+ convex, - concave)
    std::vector<float> handle_confidence;     // Per-control-point edge support confidence [0..1]

    // Exact geometric measurements computed directly from the closed contour
    Point2f centroid_rect = {};
    Point2f centroid_img = {};
    float area = 0.0f;                        // Exact area in search-space units^2
    float perimeter = 0.0f;                   // Exact closed arc length
    float circularity = 0.0f;                 // 4 * pi * area / perimeter^2

    // Exact circle parameters (populated when shape == BlobShapeConstraint::Circular)
    Point2f circle_center_rect = {};
    Point2f circle_center_img = {};
    float circle_radius = 0.0f;
    float circle_rmse = 0.0f;                 // Inlier radial residual RMSE
    float inlier_fraction = 0.0f;             // Fraction [0..1] of circumference supporting the circle
    bool recentered = false;                  // True if off-center rescue re-centered an inward enclosing ROI

    float mean_edge_strength = 0.0f;
    float mean_uniformity = 0.0f;
    float estimated_noise = 0.0f;
    int init_control_points = 0;
    int outer_iters_used = 0;
    bool converged = false;
    bool hit_max_radius = false;
};

// Snap a closed B-spline (or circle when cfg.shape == Circular) outward from an interior seed point.
BlobSnapResult snapBlobFromSeed(const ImageF32& img,
                                Point2f seed,
                                const BlobSnapConfig& cfg = {});

// Snap a closed B-spline (or circle when cfg.shape == Circular) starting from a circle ROI (center, radius).
// - cfg.outward == false (inward cinch): cinches inward from the enclosing circle onto the outermost boundary.
// - cfg.outward == true  (outward expand): expands outward from the interior circle onto the innermost boundary.
// @param radius(min>0, max=1000, step=1) Initial circle ROI radius in pixels
BlobSnapResult snapBlobFromCircle(const ImageF32& img,
                                  Point2f center,
                                  float radius,
                                  const BlobSnapConfig& cfg = {});

// Snap a closed B-spline (or circle) starting from an initial closed contour (supports both outward=true and outward=false).
BlobSnapResult snapBlobFromContour(const ImageF32& img,
                                   const std::vector<Point2f>& init_contour,
                                   const BlobSnapConfig& cfg = {});

// Convenience wrapper: initialize from an axis-aligned bounding box (e.g. thresholded ROI).
BlobSnapResult snapBlobFromBox(const ImageF32& img,
                               const Rect& roi,
                               const BlobSnapConfig& cfg = {});

// Convenience wrapper for 3-DOF Circular snapping (outward=true expands from interior center; outward=false cinches inward from enclosing circle ROI).
// @param radius(min=0, max=1000, step=1, strict_min=T) Initial guess circle radius in pixels (0 expands outward from center point)
// @param outward TRUE expands outward from interior center; FALSE cinches inward from enclosing circle radius
BlobSnapResult snapCircle(const ImageF32& img,
                          Point2f center,
                          float radius,
                          bool outward = true,
                          BlobSnapConfig cfg = {});

// Evaluate a closed periodic uniform cubic B-spline at `samples_per_span` stations per control span.
// Optionally returns outward unit normals (for positive-area winding) and signed curvature kappa(s).
void evaluateClosedBSpline(const std::vector<Point2f>& control_points,
                           int samples_per_span,
                           std::vector<Point2f>& out_points,
                           std::vector<Point2f>* out_normals = nullptr,
                           std::vector<float>* out_curvature = nullptr);

// Exact O(K) periodic cubic B-spline interpolation: find control points P_k such that the
// closed uniform cubic B-spline passes EXACTLY through every input point Q_k (zero shrinkage).
std::vector<Point2f> interpolateClosedBSpline(const std::vector<Point2f>& curve_points);

} // namespace tools
} // namespace fia
