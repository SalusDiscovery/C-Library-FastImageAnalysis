#pragma once

#include "fia/tools/geometry.hpp"
#include "fia/tools/types.hpp"

#include <vector>

namespace fia {
namespace tools {

// Algorithmic paradigm used to snap a straight line onto an image edge.
enum class EdgeSnapMethod {
    OutwardPoints,         // 1D outward first-edge peaks per slice -> deterministic MSAC + weighted IRLS
    ContinuousRadonNewton, // Saturated Local Radon outward first-ridge -> slice-reweighted continuous Newton polish
    BalloonSnake           // Physics-based overdamped rigid rod on trough (-E) with annealed (beta->0, k->0) + Newton polish
};

// Whether the input ImageF32 contains raw pixel intensity or a caller-supplied pre-filtered edge map.
enum class EdgeInputMode {
    RawIntensity,    // Smooth transversely and compute perpendicular derivative dI/dv internally (default)
    PreFilteredEdge  // Input is already an edge/ridge magnitude map (positive = edge strength; skips internal dI/dv)
};

// Edge contrast polarity defined by the starting (seed / initial ROI) intensity:
//   StartAny   : Accept either light->dark or dark->light transition in the search/migration direction
//   StartLight : Starting region is LIGHT; search along migration direction for transition to DARKER
//   StartDark  : Starting region is DARK;  search along migration direction for transition to LIGHTER
enum class EdgePolarity {
    StartAny,
    StartLight,
    StartDark
};

// Longitudinal spatial weighting along the search segment u in [-L/2, +L/2].
enum class SpatialWindowMode {
    Uniform,    // Equal weight 1.0 along full segment
    TukeyTaper, // Flat 1.0 interior with raised-cosine taper at ends (de-weights corner/end-wall artifacts)
    Gaussian,   // Smooth Gaussian taper centered at u = 0
    Custom      // Caller-provided weights in EdgeSnapConfig::custom_u_weights
};

// Bounded M-estimator residual weight function w(r) for IRLS / slice-reweighted Newton polish.
// All modes are regularized at r = 0 (never diverge like raw 1/r^p).
enum class RobustWeightMode {
    Huber,            // 1 for |r| <= delta, else delta / |r|
    Cauchy,           // 1 / (1 + (r / delta)^2)  [regularized 1/r^2]
    GeneralizedPower, // 1 / (1 + (|r| / delta)^p) with configurable p = robust_power_p
    TukeyBiweight     // (1 - (r / delta)^2)^2 for |r| < delta, else 0 (redescending)
};

struct EdgeSnapConfig {
    // Core algorithm & search behavior
    EdgeSnapMethod method = EdgeSnapMethod::ContinuousRadonNewton;
    EdgeInputMode input_mode = EdgeInputMode::RawIntensity;
    EdgePolarity polarity = EdgePolarity::StartAny;
    bool nearest_edge = true; // true = stop at FIRST outward consensus edge; false = global strongest
    bool parallel = false;    // For snapCorridorEdges(): true = co-optimize shared slope m with free offsets (aL, aR)

    // Search geometry (units match search space: pixels if H == nullptr, rectified units e.g. mm if H != nullptr)
    float max_angle_deg = 10.0f;    // +/- slope search fan relative to guess segment
    int angle_steps = 9;            // Coarse Radon slope grid samples (odd, >= 3)
    int longitudinal_samples = 13;  // Number of longitudinal stations u_k along guess segment
    int longitudinal_avg_taps = 3;  // 1 or 3 sub-taps averaged along u at each station to suppress sensor noise
    float min_offset = 0.7f;        // Inner deadzone outward from guess line
    float max_offset = 4.5f;        // Maximum outward search distance in search_dir
    float step_v = 0.12f;           // Transverse sampling resolution

    // Filtering, adaptive interior noise floor & edge acceptance
    float smooth_sigma_steps = 1.4f;  // Transverse Gaussian smoothing sigma (in step_v units; 0 disables)
    bool adaptive_noise = true;       // Estimate interior noise (median across u of local |grad|) to floor thresholds
    float noise_mult = 3.5f;          // Adaptive threshold multiplier on estimated interior noise
    float intensity_edge_frac = 0.014f; // RawIntensity floor: fraction of interior core intensity for gradient peak
    float min_edge_strength = 1.8f;   // Absolute minimum gradient / edge peak strength
    float min_step_contrast = 8.5f;   // Minimum sustained intensity step across edge (RawIntensity only)
    float intensity_step_frac = 0.060f; // RawIntensity floor: fraction of interior core intensity for step contrast
    float outer_step_lo = 0.15f;      // Sustained outer-region check start past edge (search-space units)
    float outer_step_hi = 0.55f;      // Sustained outer-region check end past edge (search-space units)
    float edge_saturation = 22.0f;    // Soft M-estimator saturation E_sat (prevents localized artifacts dominating)
    float min_uniformity = 0.40f;     // Minimum fraction [0..1] of longitudinal stations supporting the edge

    // Migration dynamics (ContinuousRadonNewton & BalloonSnake)
    float migration_slope_stiffness = 0.25f; // Dimensionless slope stiffness k during migration (annealed to 0 on polish!)
    float balloon_force_mult = 0.24f;        // BalloonSnake uniform outward pressure as fraction of saturated ridge wall
    bool bounded_pivot_torque = true;        // Bound lever arm during BalloonSnake migration to prevent endpoint pivoting
    int max_migration_steps = 90;            // Max overdamped migration steps for BalloonSnake

    // Flexible two-layer weighting (spatial prior + residual M-estimator + self-consistency)
    SpatialWindowMode spatial_window = SpatialWindowMode::TukeyTaper;
    float tukey_taper_frac = 0.25f;          // Outer taper fraction for TukeyTaper (0..1)
    float endpoint_floor = 0.20f;            // Minimum spatial weight at segment endpoints [0..1]
    std::vector<float> custom_u_weights;     // Optional custom weights (when spatial_window == Custom)

    RobustWeightMode robust_mode = RobustWeightMode::Cauchy;
    float robust_delta = 0.25f;              // Scale parameter delta for residual M-estimator (search-space units)
    float robust_power_p = 2.0f;             // Exponent p for GeneralizedPower: 1 / (1 + (|r| / delta)^p)
    bool consistency_weighting = true;       // De-weight stations whose edge strength deviates from line median
    float msac_inlier_tol = 0.35f;           // Physical inlier tolerance for OutwardPoints MSAC (search-space units)

    // Corridor sanity bounds (for snapCorridorEdges; <= 0 disables)
    float min_corridor_width = 0.0f;
    float max_corridor_width = 0.0f;
    float max_non_parallel_slope = 0.10f;    // Max |mR - mL| when parallel == false before single-wall fallback
};

struct SingleEdgeResult {
    bool valid = false;
    float offset = 0.0f;          // Signed perpendicular offset v(0) in search-space units (+ along right-hand normal)
    float slope = 0.0f;           // dv / du relative to guess line
    float angle_deg = 0.0f;       // atan(slope) in degrees relative to guess line
    float edge_strength = 0.0f;   // Mean raw edge gradient along snapped line
    float step_contrast = 0.0f;   // Mean sustained step contrast across snapped line (RawIntensity)
    float uniformity = 0.0f;      // Fraction [0..1] of longitudinal stations supporting the edge
    float estimated_noise = 0.0f; // Estimated interior gradient noise floor
    int inliers = 0;              // Supporting stations / MSAC inliers
    float residual_mad = 0.0f;    // Median absolute geometric residual (search-space units)
    bool is_dark_out = true;      // Detected polarity (true if intensity drops moving in search_dir)
    Point2f p0_rect = {};         // Snapped start point in rectified/search coordinates
    Point2f p1_rect = {};         // Snapped end point in rectified/search coordinates
    Point2f p0_img = {};          // Snapped start point in raw source image pixels
    Point2f p1_img = {};          // Snapped end point in raw source image pixels
};

struct CorridorEdgeResult {
    bool valid = false;
    SingleEdgeResult left;             // Snapped wall in search_dir = -1
    SingleEdgeResult right;            // Snapped wall in search_dir = +1
    float mid_offset = 0.0f;           // Midline offset v_mid(0) = 0.5 * (left.offset + right.offset)
    float mid_slope = 0.0f;            // Midline slope dv/du
    float mid_angle_deg = 0.0f;        // atan(mid_slope) in degrees
    float width = 0.0f;                // right.offset - left.offset
    bool parallel_constrained = false; // True when left & right were co-optimized with a shared slope
    Point2f mid_p0_rect = {};          // Midline start in rectified/search coordinates
    Point2f mid_p1_rect = {};          // Midline end in rectified/search coordinates
    Point2f mid_p0_img = {};           // Midline start in raw source image pixels
    Point2f mid_p1_img = {};           // Midline end in raw source image pixels
};

// Snap a single straight line outward in `search_dir` (+1 = right-hand normal, -1 = left-hand normal)
// from an initial guess segment (guess_p0 -> guess_p1).
// If `H` is non-null and valid, `guess_p0/p1` and all distances in `cfg` live in rectified/world space
// and `H->map()` projects every sample into raw source image pixels (no intermediate full-image warp).
SingleEdgeResult snapSingleEdge(const ImageF32& img,
                                Point2f guess_p0,
                                Point2f guess_p1,
                                int search_dir,
                                const EdgeSnapConfig& cfg = {},
                                const Homography3x3* H = nullptr);

// Snap two opposing corridor walls outward (-1 and +1) from a centerline guess segment (guess_p0 -> guess_p1).
// When `cfg.parallel == true`, co-optimizes a shared slope `m` with free independent offsets `(a_L, a_R)`.
CorridorEdgeResult snapCorridorEdges(const ImageF32& img,
                                     Point2f guess_p0,
                                     Point2f guess_p1,
                                     const EdgeSnapConfig& cfg = {},
                                     const Homography3x3* H = nullptr);

// Pre-sampled patch overloads: `patch` has width = longitudinal stations (spanning [-0.5*u_span, +0.5*u_span])
// and height = transverse scan rows (row y corresponds to v = v_min + y * step_v).
SingleEdgeResult snapSingleEdgeInPatch(const ImageF32& patch,
                                       float u_span,
                                       float v_min,
                                       float step_v,
                                       float seed_v,
                                       int search_dir,
                                       const EdgeSnapConfig& cfg = {});

CorridorEdgeResult snapCorridorEdgesInPatch(const ImageF32& patch,
                                            float u_span,
                                            float v_min,
                                            float step_v,
                                            float seed_v,
                                            const EdgeSnapConfig& cfg = {});

// Convenience 4-corner polygon overloads: pass 4 raw-image corners [TL, TR, BL, BR] representing
// an ideal rectangle/parallelogram (e.g., 4 fiducial centers or card corners). Automatically builds
// Homography3x3::fromRectToQuad() using `rect_w x rect_h` (or auto-inferred pixel edge lengths if <= 0),
// searches in the rectified frame, and projects snapped endpoints back into raw image pixels.
SingleEdgeResult snapSingleEdgeInQuad(const ImageF32& img,
                                      const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                      Point2f guess_p0_rect,
                                      Point2f guess_p1_rect,
                                      int search_dir,
                                      const EdgeSnapConfig& cfg = {},
                                      float rect_w = 0.0f,
                                      float rect_h = 0.0f);

CorridorEdgeResult snapCorridorEdgesInQuad(const ImageF32& img,
                                           const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                           Point2f guess_p0_rect,
                                           Point2f guess_p1_rect,
                                           const EdgeSnapConfig& cfg = {},
                                           float rect_w = 0.0f,
                                           float rect_h = 0.0f);

// ============================================================================
// Four-Sided Shape Snapping: Free Quad (8 DOF), Parallelogram (6 DOF), Rectangle (5 DOF)
// ============================================================================

// Geometric constraint across the 4 snapped walls of a closed 4-sided shape.
enum class FourSideConstraint {
    FreeQuad,      // 8 DOF: each of the 4 sides has its own independent offset and angle
    Parallelogram, // 6 DOF: opposite pairs share slope (m_12, m_34), axes need not be perpendicular
    Rectangle      // 5 DOF: opposite pairs parallel AND adjacent pairs perpendicular (single shared angle!)
};

// Interior seed point + two crossing guessed centerlines defining a 4-sided search region.
//   - `center`    : seed & pivot point inside the interior of the 4-sided shape (need not be exact center!)
//   - `angle_deg` : initial orientation of Axis 1 (length axis, Left -> Right) in search space
//   - `span_1`    : longitudinal sampling extent along Axis 1 (searches perpendicular +/- for Top & Bottom walls)
//   - `span_2`    : longitudinal sampling extent along Axis 2 (searches perpendicular +/- for Left & Right walls)
//   - `skew_deg`  : optional non-90 deg shear of Axis 2 relative to Axis 1 + 90 deg (for parallelogram guesses)
struct BoxGuess {
    Point2f center = {};
    float angle_deg = 0.0f;
    float span_1 = 0.0f;
    float span_2 = 0.0f;
    float skew_deg = 0.0f;

    // Build two crossing centerline guesses from an axis-aligned bounding box (e.g., thresholded ROI).
    // `span_frac` insets each centerline span inside the box (default 0.72) so corner walls don't overlap.
    static BoxGuess fromRect(const Rect& roi, float span_frac = 0.72f);

    // Build two crossing centerline guesses (including initial orientation & shear `skew_deg`) from
    // a 4-point quad in [TL, TR, BL, BR] order (matching Homography3x3::fromRectToQuad).
    static BoxGuess fromQuad(const std::array<Point2f, 4>& quad_tl_tr_bl_br, float span_frac = 0.72f);

    // Same as fromQuad(), for polygons ordered clockwise/counter-clockwise around the perimeter [TL, TR, BR, BL].
    static BoxGuess fromPolygonCW(const std::array<Point2f, 4>& poly_tl_tr_br_bl, float span_frac = 0.72f);
};

struct FourSideEdgeResult {
    bool valid = false;
    FourSideConstraint constraint = FourSideConstraint::FreeQuad;

    SingleEdgeResult top;    // Axis 1, dir = -1 (-v1)
    SingleEdgeResult bottom; // Axis 1, dir = +1 (+v1)
    SingleEdgeResult left;   // Axis 2, dir = +1 (-u1)
    SingleEdgeResult right;  // Axis 2, dir = -1 (+u1)

    // 4 exact pairwise-intersected corners in [TL, TR, BL, BR] order (matching Homography3x3::fromRectToQuad!)
    std::array<Point2f, 4> corners_rect = {};
    std::array<Point2f, 4> corners_img = {};
    Point2f center_rect = {};
    Point2f center_img = {};
    float length_axis1 = 0.0f; // Mean length along Axis 1 (|TR-TL| + |BR-BL|) / 2
    float width_axis2 = 0.0f;  // Mean width along Axis 2  (|BL-TL| + |BR-TR|) / 2
    float angle_axis1_deg = 0.0f; // Refined orientation of Axis 1 in search space (deg)
    float angle_axis2_deg = 0.0f; // Refined orientation of Axis 2 in search space (deg; = axis1 + 90 for Rectangle)
};

// Generic 4-sided snapper supporting FreeQuad (8 DOF), Parallelogram (6 DOF), and Rectangle (5 DOF).
// `cfg_axis1` configures the Top/Bottom search (perpendicular to Axis 1); if `cfg_axis2` is non-null,
// it configures the Left/Right search (perpendicular to Axis 2), otherwise `cfg_axis1` is used for both.
FourSideEdgeResult snapFourSideEdges(const ImageF32& img,
                                     const BoxGuess& guess,
                                     FourSideConstraint constraint,
                                     const EdgeSnapConfig& cfg_axis1 = {},
                                     const EdgeSnapConfig* cfg_axis2 = nullptr,
                                     const Homography3x3* H = nullptr);

// Convenience named wrappers for the 3 constraint levels:
FourSideEdgeResult snapQuadEdges(const ImageF32& img,
                                 const BoxGuess& guess,
                                 const EdgeSnapConfig& cfg_axis1 = {},
                                 const EdgeSnapConfig* cfg_axis2 = nullptr,
                                 const Homography3x3* H = nullptr);

FourSideEdgeResult snapParallelogramEdges(const ImageF32& img,
                                          const BoxGuess& guess,
                                          const EdgeSnapConfig& cfg_axis1 = {},
                                          const EdgeSnapConfig* cfg_axis2 = nullptr,
                                          const Homography3x3* H = nullptr);

FourSideEdgeResult snapRectangleEdges(const ImageF32& img,
                                      const BoxGuess& guess,
                                      const EdgeSnapConfig& cfg_axis1 = {},
                                      const EdgeSnapConfig* cfg_axis2 = nullptr,
                                      const Homography3x3* H = nullptr);

// Bounding-box (Rect) and 4-point polygon ([TL, TR, BL, BR]) guess overloads:
// automatically derive the two crossing centerlines via BoxGuess::fromRect() / BoxGuess::fromQuad().
FourSideEdgeResult snapFourSideEdges(const ImageF32& img,
                                     const Rect& roi_guess,
                                     FourSideConstraint constraint,
                                     const EdgeSnapConfig& cfg_axis1 = {},
                                     const EdgeSnapConfig* cfg_axis2 = nullptr,
                                     const Homography3x3* H = nullptr,
                                     float span_frac = 0.72f);

FourSideEdgeResult snapFourSideEdges(const ImageF32& img,
                                     const std::array<Point2f, 4>& quad_guess_tl_tr_bl_br,
                                     FourSideConstraint constraint,
                                     const EdgeSnapConfig& cfg_axis1 = {},
                                     const EdgeSnapConfig* cfg_axis2 = nullptr,
                                     const Homography3x3* H = nullptr,
                                     float span_frac = 0.72f);

FourSideEdgeResult snapQuadEdges(const ImageF32& img,
                                 const Rect& roi_guess,
                                 const EdgeSnapConfig& cfg_axis1 = {},
                                 const EdgeSnapConfig* cfg_axis2 = nullptr,
                                 const Homography3x3* H = nullptr,
                                 float span_frac = 0.72f);

FourSideEdgeResult snapQuadEdges(const ImageF32& img,
                                 const std::array<Point2f, 4>& quad_guess_tl_tr_bl_br,
                                 const EdgeSnapConfig& cfg_axis1 = {},
                                 const EdgeSnapConfig* cfg_axis2 = nullptr,
                                 const Homography3x3* H = nullptr,
                                 float span_frac = 0.72f);

FourSideEdgeResult snapParallelogramEdges(const ImageF32& img,
                                          const Rect& roi_guess,
                                          const EdgeSnapConfig& cfg_axis1 = {},
                                          const EdgeSnapConfig* cfg_axis2 = nullptr,
                                          const Homography3x3* H = nullptr,
                                          float span_frac = 0.72f);

FourSideEdgeResult snapParallelogramEdges(const ImageF32& img,
                                          const std::array<Point2f, 4>& quad_guess_tl_tr_bl_br,
                                          const EdgeSnapConfig& cfg_axis1 = {},
                                          const EdgeSnapConfig* cfg_axis2 = nullptr,
                                          const Homography3x3* H = nullptr,
                                          float span_frac = 0.72f);

FourSideEdgeResult snapRectangleEdges(const ImageF32& img,
                                      const Rect& roi_guess,
                                      const EdgeSnapConfig& cfg_axis1 = {},
                                      const EdgeSnapConfig* cfg_axis2 = nullptr,
                                      const Homography3x3* H = nullptr,
                                      float span_frac = 0.72f);

FourSideEdgeResult snapRectangleEdges(const ImageF32& img,
                                      const std::array<Point2f, 4>& quad_guess_tl_tr_bl_br,
                                      const EdgeSnapConfig& cfg_axis1 = {},
                                      const EdgeSnapConfig* cfg_axis2 = nullptr,
                                      const Homography3x3* H = nullptr,
                                      float span_frac = 0.72f);

// Convenience 4-corner polygon-rectified wrapper (e.g., pass 4 fiducial centers [TL, TR, BL, BR]).
FourSideEdgeResult snapFourSideEdgesInQuad(const ImageF32& img,
                                           const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                           const BoxGuess& guess_rect,
                                           FourSideConstraint constraint,
                                           const EdgeSnapConfig& cfg_axis1 = {},
                                           const EdgeSnapConfig* cfg_axis2 = nullptr,
                                           float rect_w = 0.0f,
                                           float rect_h = 0.0f);

} // namespace tools
} // namespace fia
