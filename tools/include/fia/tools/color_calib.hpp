#pragma once

#include "fia/tools/result.hpp"
#include "fia/tools/types.hpp"

#include <array>
#include <vector>

namespace fia {
namespace tools {

// Exact IEC 61966-2-1 sRGB EOTF (encoded [0..1] -> linear [0..1]).
float srgbToLinear01(float y_01);

// Convenience wrapper for 8-bit [0..255] encoded channel -> linear [0..1].
float srgbByteToLinear01(float y_255);

// Fritsch-Carlson Monotone Piecewise Cubic Hermite Interpolant (PCHIP).
// Preserves strict monotonicity for physical camera response curve (CRF) inversion
// with C1 continuity and zero Runge overshoot.
class MonotonePchip1D {
public:
    bool fit(const std::vector<float>& x_obs, const std::vector<float>& y_true);
    float eval(float x_val, float y_min = 0.002f, float y_max = 1.25f) const;
    bool valid() const { return valid_; }

private:
    bool valid_ = false;
    std::vector<float> xs_;
    std::vector<float> ys_;
    std::vector<float> m_;
};

// Finlayson et al. (2015) Degree-2 Root-Polynomial Color Correction (3x6).
// Feature vector: [r, g, b, sqrt(r*g), sqrt(g*b), sqrt(r*b)] (strictly exposure-invariant!).
class RootPolyCCM {
public:
    bool fit(const std::vector<std::array<float, 3>>& src_lin,
             const std::vector<std::array<float, 3>>& dst_d65,
             float ridge_lambda = 3e-4f);

    std::array<float, 3> apply(const std::array<float, 3>& rgb_lin) const;
    bool valid() const { return valid_; }
    float fitRmse() const { return fit_rmse_; }

private:
    bool valid_ = false;
    float fit_rmse_ = 0.0f;
    double w_[6][3] = {};
};

// 3x3 Projective Homography solved via 4-point DLT.
struct Homography3x3 {
    bool valid = false;
    double h[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};

    bool solveFrom4Points(const std::array<Point2f, 4>& src,
                          const std::array<Point2f, 4>& dst);
    Point2f map(Point2f p) const;
};

// Physical geometry & lot metrology metadata for the 2-Ink 4-Corner Smart Fiducial label
// (matches research/lfa_colorimetry/printable/lfa_smart_fiducial_sheet_1to1.svg).
// Geometry is referenced directly to the LFA strip axes:
//   - rect_l_mm   : center-to-center distance along strip LENGTH (flow axis, Left <-> Right)
//   - rect_w_mm   : center-to-center distance across strip WIDTH  (transverse, Top <-> Bottom)
//   - square_mm   : outer side length of ONE 2x2 fiducial square (contains 4 sub-squares of square_mm / 2)
//   - offset_l_mm : optional shift of fiducial rectangle center along strip LENGTH (+ = toward Control)
//   - offset_w_mm : optional shift of fiducial rectangle center across strip WIDTH
struct SmartFiducialConfig {
    float rect_l_mm = 45.0f;        // Center-to-center spacing along strip LENGTH (Left <-> Right X-junctions)
    float rect_w_mm = 13.0f;        // Center-to-center spacing across strip WIDTH (Top <-> Bottom X-junctions)
    float square_mm = 7.0f;         // Outer side length of one 2x2 fiducial square (4 sub-squares of square_mm/2)
    float offset_l_mm = 0.0f;       // Longitudinal shift of 4-corner grid center relative to strip center (+ = toward C)
    float offset_w_mm = 0.0f;       // Transverse shift of 4-corner grid center relative to strip centerline
    float search_radius_mm = 0.0f;  // Hand-placement search tolerance (0 = auto max(3.0, 0.5*square_mm), capped < 0.42*min(L,W))
    float min_kw_contrast = 45.0f;  // Minimum (W - K) contrast in 0..255 DN to accept a corner
    float ridge_lambda = 3e-4f;

    float subTileMm() const { return 0.5f * square_mm; }

    // Spectrophotometer lot ground-truth neutral reflectances [W90, G72, G52, G34, G18, K05]
    std::array<float, 6> neutral_reflectances = {0.90f, 0.72f, 0.52f, 0.34f, 0.18f, 0.05f};

    // Nominal D65 linear sRGB for [Red-L (TL), Red-M (TR), Red-D (BL)]
    // Derived from sRGB hex (#e57368, #cf2e26, #8e1515) — override with lot spectrophotometer data.
    std::array<std::array<float, 3>, 3> red_d65_srgb = {{
        {{0.7835f, 0.1714f, 0.1384f}}, // Red-L
        {{0.6240f, 0.0273f, 0.0194f}}, // Red-M
        {{0.2664f, 0.0075f, 0.0075f}}  // Red-D
    }};

    // Stationary glare & inter-fiducial self-consistency warning thresholds
    // (camera- and lighting-invariant; relies on sub-square values relative to other sub-squares)
    float warn_clip_dn = 247.0f;           // Highlight approaching-clip warning ceiling (max(R,G,B) >= 247)
    float hard_clip_dn = 252.0f;           // Hard highlight clip reject threshold (max(R,G,B) >= 252)
    float max_w90_twist_frac = 0.12f;      // 4-corner W90 planar twist |(TL+BR)-(TR+BL)| / (2*mean_W) > 12%
    float max_k05_spread_frac = 0.14f;     // 4-corner K05 spread (max(K)-min(K)) / mean_W > 14%
    float max_w90_spread_frac = 0.35f;     // Overall 4-corner W90 spread (max(W)-min(W)) / mean_W > 35%
    float min_neutral_step_dn = 3.0f;      // Advisory monotonic ordering step across the 6 neutral grays (DN)
    float max_crf_loo_frac = 0.08f;        // Advisory leave-one-out smooth PCHIP residual on interior grays
    float max_neutral_chroma_dev = 0.12f;  // Advisory max relative (R/G or B/G) deviation across neutral grays
    float max_ccm_fit_rmse = 0.06f;        // Advisory Root-Poly CCM fit RMSE across 9 swatches
    float min_dynamic_range_dn = 45.0f;    // Minimum W90 - K05 dynamic range (DN; catches severe washout)
    float min_w90_luma_dn = 85.0f;         // Minimum W90 luma (DN; catches severe underexposure)
    float strip_glare_excess_dn = 22.0f;   // Strip 98th-pct max(R,G,B) > W90_max_rgb + 22 DN -> strip glare warning
    float strip_glare_rbg_max = 1.12f;     // Calibrated blank membrane R_bg > 1.12 (for W90=0.90) -> strip glare warning
};

struct SmartFiducialModel {
    bool valid = false;
    bool detected_upstream = false;
    int fiducials_found = 0;
    bool flipped_180 = false;
    std::array<Point2f, 4> corners_img = {}; // [TL, TR, BL, BR] X-junction image coordinates
    Homography3x3 metric_to_img;             // Label metric (mm, origin at strip center) -> image px
    Pose2D inferred_strip_pose = {};         // Exact strip center, +L angle (-180..180 deg), and px_per_mm from H
    float psf_sigma_mm = 0.0f;               // Median 4-corner 5-deg slanted-edge PSF sigma (mm)
    float shading_asymmetry = 0.0f;          // Max-Min / Mean of W90 across 4 corners
    float black_asymmetry = 0.0f;            // Max-Min of K05 across 4 corners (0..255 DN)
    float ccm_fit_rmse = 0.0f;
    float perspective_tilt_deg = 0.0f;       // Estimated out-of-plane camera tilt (deg) from 4-corner foreshortening

    // Stationary glare & inter-fiducial self-consistency diagnostics
    bool consistency_ok = true;
    bool glare_warning = false;
    bool hard_clipped = false;
    float w90_max_rgb = 0.0f;                // Max of max(R,G,B) across the 4 corner W90 sub-squares (0..255)
    float w90_median_luma = 0.0f;            // Median luma across the 4 corner W90 sub-squares (0..255)
    float w90_twist_frac = 0.0f;             // |(W_TL + W_BR) - (W_TR + W_BL)| / (2 * W_mean)
    float k05_spread_frac = 0.0f;            // (K_max - K_min) / W_mean
    float crf_loo_max_frac = 0.0f;           // Max leave-one-out PCHIP residual across interior neutral grays
    float neutral_chroma_dev = 0.0f;         // Max relative (R/G or B/G) deviation across the 6 neutral grays
    float dynamic_range_dn = 0.0f;           // W90_mean - K05_mean (DN)
    std::string warning_code;                // "" if clean, else diagnostic code
    std::string warning_message;             // User-facing guidance message
    std::string device_id;                   // Decoded 1D Code 128 barcode device ID ("" if absent/unread)

    std::array<MonotonePchip1D, 3> crf_inv;  // Per-channel [R, G, B] inverse CRF (0..1 -> linear R)
    RootPolyCCM ccm;                         // 2-Ink Finlayson Degree-2 Root-Polynomial CCM

    // Convert an 8-bit RGBA/RGB pixel (0..255) into canonical D65 linear reflectance [R, G, B].
    std::array<float, 3> calibrateByteRGB(float r_255, float g_255, float b_255) const;
};

// Visual Scoring Card translator (default: Flow Flip 0..9 card from ReferenceScripts/Flow Flip Quick Start_vv.svg).
// Maps calibrated peak Green reflectance drop (dG_lin in [0..1]) or legacy sRGB drop (dG_srgb in [0..1])
// smoothly and monotonically via Fritsch-Carlson PCHIP to a continuous decimal visual score (e.g. 2.3).
struct VisualScoreCard {
    float card_white_reflectance = 0.90f; // Physical reflectance of matte white scorecard paper
    std::vector<float> scores = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f};
    std::vector<float> dg_lin_knots = {
        0.0000f, 0.0699f, 0.1037f, 0.1531f, 0.2009f,
        0.3486f, 0.5713f, 0.7878f, 0.9631f, 0.9877f
    };
    std::vector<float> dg_srgb_knots = {
        0.0000f, 0.0314f, 0.0471f, 0.0706f, 0.0941f,
        0.1725f, 0.3137f, 0.5020f, 0.7882f, 0.8863f
    };

    float mapLinearDropToScore(float dg_lin) const;
    float mapSrgbDropToScore(float dg_srgb) const;
};

// Direct solver given observed encoded [0..1] RGB for the 6 neutrals [W90, G72, G52, G34, G18, K05]
// and 3 crimson reds [Red-L, Red-M, Red-D]. Exposed for unit testing and direct lot calibration.
bool fitSmartFiducialColorModel(const std::array<std::array<float, 3>, 6>& obs_neutrals_01,
                                const std::array<std::array<float, 3>, 3>& obs_reds_01,
                                const SmartFiducialConfig& cfg,
                                SmartFiducialModel& out_model);

// Fast Tier-0 temporal / perspective-exact tracker: refines all 4 corner X-junctions directly around
// `seed_corners` ([TL, TR, BL, BR] in image px) using local homography Jacobians (handles out-of-plane
// perspective tilt, pan, rotation, and Z-height changes in < 0.5 ms!).
SmartFiducialModel detectSmartFiducialFromSeed(const ImageView& frame,
                                               const std::array<Point2f, 4>& seed_corners,
                                               const SmartFiducialConfig& cfg = {},
                                               float search_frac = 0.30f);

// Standalone UPSTREAM 4-corner Smart Fiducial detector (zero strip dependency!):
// Uses Integral-Image multi-scale 2x2 area-box X-junction + crimson-red triad detection across the full
// frame (0..360 deg, 5..28 px/mm, +/-35 deg out-of-plane perspective tilt, 3-corner parallelogram rescue),
// refines sub-pixel corners via local homography Jacobians, resolves orientation via 3-Red + 1-Gray BR anchor,
// fits Homography3x3 + PCHIP CRF + Root-Poly CCM + MTF sigma_PSF, and populates `inferred_strip_pose`!
SmartFiducialModel detectSmartFiducialUpstream(const ImageView& frame,
                                               const SmartFiducialConfig& cfg = {},
                                               const std::array<Point2f, 4>* guide_corners_hint = nullptr,
                                               float guide_square_px_hint = 0.0f);

// Decode an ISO/IEC 15417 1D Code 128 (B/C) barcode from a 1D super-sampled luma profile
// (black bars on light/gray background). Verifies exact Stop pattern & Modulo-103 checksum;
// returns "" on blank/non-barcode profiles (zero false positives).
std::string decodeCode128FromProfile(const std::vector<float>& luma_profile);

// Detect the 4-corner 2-Ink Smart Fiducial label around an existing LFA strip pose,
// refine sub-pixel X-junctions, solve homography, measure 4-corner MTF sigma_PSF (mm),
// and fit per-channel PCHIP inverse CRF + 2-Ink Finlayson Root-Polynomial CCM.
SmartFiducialModel detectSmartFiducialLabel(const ImageView& frame,
                                            const Pose2D& strip_pose,
                                            float px_per_mm,
                                            const SmartFiducialConfig& cfg = {});

} // namespace tools
} // namespace fia
