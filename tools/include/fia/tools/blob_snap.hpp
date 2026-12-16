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
    UniformPhaseLocked,   // Phase-locked to prior anchor; strictly uniform arc-length spacing <= max_spacing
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
    float max_spacing = 12.0f;            // Max arc-length spacing h_max between handles (search-space units: px or rectified mm)
    int min_control_points = 8;           // Minimum K for closed periodic cubic B-spline
    int max_control_points = 128;         // Safety cap on K
    SplineRedistributeMode redistribute_mode = SplineRedistributeMode::UniformPhaseLocked;
    float curvature_weight = 0.75f;       // > 0 clusters handles near bends (used by CurvatureWeighted / MaxCurvatureAnchored)
    int samples_per_span = 4;             // Curvilinear ribbon stations per B-spline span

    // Initialization & search bounds
    BlobInitMode init_mode = BlobInitMode::PolarRadon;
    float min_radius = 2.5f;              // Inner deadzone around seed (outward) or minimum target circle radius (inward)
    float max_radius = 150.0f;            // Max search radius from seed (Stage 1 & outer safety bound)
    int polar_rays = 72;                  // Angular rays for Stage 1 Polar Local Radon & Circular Newton
    float seed_sample_radius = 4.0f;      // Disk radius around seed (outward) or perimeter ring width (inward)
    bool allow_offcenter_rescue = true;   // When outward == false: auto re-center if initial enclosing circle center lies outside object

    // 2D GradientField & Edge model (mirrors EdgeSnapConfig for API consistency)
    float grad_sigma = 1.1f;              // 2D isotropic Gaussian sigma for GradientField2D (used if precomputed_grad == nullptr)
    EdgeInputMode input_mode = EdgeInputMode::RawIntensity;
    EdgePolarity polarity = EdgePolarity::StartAny; // Seed/start intensity: StartLight (light->dark), StartDark (dark->light), StartAny (either)
    bool adaptive_noise = true;           // Floor thresholds using median interior/exterior gradient magnitude
    float noise_mult = 3.5f;              // Multiplier on estimated baseline gradient noise
    float intensity_edge_frac = 0.015f;   // RawIntensity gradient floor as fraction of intensity scale
    float min_edge_strength = 2.0f;       // Absolute minimum gradient / edge strength
    float min_step_contrast = 8.0f;       // Minimum sustained intensity step across boundary (RawIntensity)
    float intensity_step_frac = 0.06f;    // RawIntensity step floor as fraction of intensity scale
    float outer_step_lo = 1.0f;           // Sustained outer-region check start past edge (search-space units)
    float outer_step_hi = 3.5f;           // Sustained outer-region check end past edge (search-space units)
    float edge_saturation = 22.0f;        // Soft M-estimator saturation E_sat
    float min_uniformity = 0.45f;         // Minimum fraction [0..1] of local arc stations supporting edge
    float smooth_sigma_steps = 1.4f;      // Kept for compatibility (ridge scale proxy when grad_sigma <= 0)
    float step_v = 0.35f;                 // Transverse ribbon / radial sampling resolution (search-space units)

    // Region-homogeneity leak guard (RawIntensity mode)
    bool use_interior_guard = true;       // Prevent portals (outward) or concavity bridges (inward) from leaking across faint edges
    float interior_sigma_mult = 4.5f;     // Max deviation from reference region model before stopping expansion/cinching

    // Expansion / Cinching & Continuous Newton polish
    int max_outer_iters = 24;             // Max Stage 2 ribbon-Radon migration/redistribution rounds
    int polish_iters = 5;                 // Stage 3 sub-pixel Continuous Newton iterations (fixed K for spline; 3-DOF for circle)
    float migration_bend_stiffness = 0.35f; // Annealed bending stiffness during Stage 2 migration
    float final_bend_stiffness = 0.015f;    // Residual bending stiffness during Stage 3 polish
    float msac_inlier_tol = 1.5f;         // Radial inlier tolerance for Circular Stage 2 MSAC+Taubin fit
    RobustWeightMode robust_mode = RobustWeightMode::Cauchy;
    float robust_delta = 0.45f;           // M-estimator residual scale delta (search-space units)
    float robust_power_p = 2.0f;          // Exponent p for GeneralizedPower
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
// Optional `precomputed_grad` lets callers compute GradientField2D once and reuse it across many blobs!
BlobSnapResult snapBlobFromSeed(const ImageF32& img,
                                Point2f seed,
                                const BlobSnapConfig& cfg = {},
                                const Homography3x3* H = nullptr,
                                const GradientField2D* precomputed_grad = nullptr);

// Snap a closed B-spline (or circle when cfg.shape == Circular) starting from a circle ROI (center, radius).
// - cfg.outward == false (inward cinch): cinches inward from the enclosing circle onto the outermost boundary.
// - cfg.outward == true  (outward expand): expands outward from the interior circle onto the innermost boundary.
BlobSnapResult snapBlobFromCircle(const ImageF32& img,
                                  Point2f center,
                                  float radius,
                                  const BlobSnapConfig& cfg = {},
                                  const Homography3x3* H = nullptr,
                                  const GradientField2D* precomputed_grad = nullptr);

// Snap a closed B-spline (or circle) starting from an initial closed contour (supports both outward=true and outward=false).
BlobSnapResult snapBlobFromContour(const ImageF32& img,
                                   const std::vector<Point2f>& init_contour,
                                   const BlobSnapConfig& cfg = {},
                                   const Homography3x3* H = nullptr,
                                   const GradientField2D* precomputed_grad = nullptr);

// Convenience wrapper: initialize from an axis-aligned bounding box (e.g. thresholded ROI).
BlobSnapResult snapBlobFromBox(const ImageF32& img,
                               const Rect& roi,
                               const BlobSnapConfig& cfg = {},
                               const Homography3x3* H = nullptr,
                               const GradientField2D* precomputed_grad = nullptr);

// Convenience wrapper for 3-DOF Circular snapping (outward=true expands from interior center; outward=false cinches inward from enclosing circle ROI).
BlobSnapResult snapCircle(const ImageF32& img,
                          Point2f center,
                          float radius,
                          bool outward = true,
                          BlobSnapConfig cfg = {},
                          const Homography3x3* H = nullptr,
                          const GradientField2D* precomputed_grad = nullptr);

// Convenience 4-corner polygon wrapper: pass 4 raw-image corners [TL, TR, BL, BR] defining an
// ideal rectified plane (rect_w x rect_h, or auto-inferred pixel edge lengths if <= 0), snap the
// blob in rectified space, and project control points & contour back into raw image pixels.
BlobSnapResult snapBlobFromSeedInQuad(const ImageF32& img,
                                      const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                      Point2f seed_rect,
                                      const BlobSnapConfig& cfg = {},
                                      float rect_w = 0.0f,
                                      float rect_h = 0.0f);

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
