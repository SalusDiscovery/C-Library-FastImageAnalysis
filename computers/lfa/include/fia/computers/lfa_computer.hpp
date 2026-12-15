#pragma once

#include "fia/tools/color.hpp"
#include "fia/tools/color_calib.hpp"
#include "fia/tools/computer.hpp"
#include "fia/tools/signal.hpp"

#include <deque>
#include <string>
#include <vector>

namespace fia {
namespace computers {

enum class LfaRegistrationMode : uint8_t {
    AutoStrip = 0,     // Free-hand full-frame strip segmentation + self-adjusting zoom/angle
    GuideAssisted = 1, // Free-hand strip segmentation constrained inside `guide_roi`
    FixedRoi = 2       // Fixed crop + 90-deg rotation + pixel-space ReferenceScripts parity mode
};

enum class LfaGuideOrientation : uint8_t {
    Auto = 0,      // Unconstrained 0..180 deg search (no viewfinder orientation prior)
    Landscape = 1, // Horizontal center guideline (default: Control on right, +X = 0 deg)
    Portrait = 2   // Vertical center guideline (default: Control below Test, +Y = +90 deg)
};

enum class LfaControlSide : uint8_t {
    Auto = 0,      // Default: auto/disabled in SmartFiducial (fiducials decide); else Right (Landscape) / Bottom (Portrait)
    Right = 1,     // Control on right (+X = 0 deg, Test on left)
    Left = 2,      // Control on left (-X = 180 deg, Test on right)
    Bottom = 3,    // Control below Test (+Y = +90 deg, Test above Control) — Portrait default
    Top = 4        // Control above Test (-Y = -90 deg, Test below Control)
};

enum class LfaConjugateColor : uint8_t {
    Magenta = 0,   // Gold-NP / red / pink / magenta / purple dye (filters out black text/QR/barcodes)
    Any = 1        // Any dark line including carbon-black / grayscale strips
};

enum class LfaTestSpacingMode : uint8_t {
    Millimeters = 0,    // Expected T offset in mm from Control anchor (test_lines[i].offset_mm)
    StripWidthMult = 1, // Expected T offset as a scale-invariant multiple of strip width H
    Auto = 2            // Search full open Test zone and report peak + line confidence
};

enum class LfaBurstAggMode : uint8_t {
    ImageMean = 0,     // Average N Control-aligned registered 2D canonical patches -> quantify
    ImageMedian = 1,   // Pixel-wise median of N registered 2D canonical patches -> quantify
    ProfileMean = 2,   // Average N Control-anchored 1D intensity profiles -> quantify
    ProfileMedian = 3  // Sample-wise median of N Control-anchored 1D intensity profiles -> quantify
};

enum class LfaLocalBgMode : uint8_t {
    Als = 0,           // Two-step ALS peak max + Warrick window.auc peak shoulders
    Warrick = 1        // Two-step ALS baseline (y=0) + Warrick window.auc peak selection & AUC
};

enum class LfaCalibrationMode : uint8_t {
    Legacy = 0,        // Default: 100% identical to legacy sRGB channel quantification
    LinearSrgb = 1,    // Fiducial-free upgrade: IEC sRGB inverse EOTF -> linear reflectance drop (AUC_lin)
    SmartFiducial = 2  // Canonical v1: 2-Ink 4-Corner Smart Fiducial PCHIP CRF + Root-Poly CCM -> calibrated AUC_lin
};

enum class LfaHydrationState : uint8_t {
    Wet = 0,           // Fresh/wet assay read (explicit widget parameter for dual Wet/Dry lot calibration curves)
    Dry = 1            // Dried strip read (explicit widget parameter for dual Wet/Dry lot calibration curves)
};

enum class LfaScanMode : uint8_t {
    Stationary = 0,         // Default: existing rolling ESD median/mean aggregation
    GlideLowerEnvelope = 1  // Multi-angle glide: tracks strip angle alpha(v) & fuses glare-free reflectance envelope
};

struct LfaTargetLine {
    std::string id;        // e.g. "T_B", "T_A"
    float offset_mm = 0.0f; // Offset from Control anchor in mm (negative = left, positive = right)
};

struct LfaConfig {
    LfaRegistrationMode registration_mode = LfaRegistrationMode::AutoStrip;
    tools::ChannelMode channel = tools::ChannelMode::Green; // Profile quantification channel (G optimal for magenta)
    LfaConjugateColor conjugate_color = LfaConjugateColor::Magenta; // Detection conjugate cue ("magenta" or "any")

    // Guide / viewfinder orientation, Control-line side & tick mark prior & overlay styling
    LfaGuideOrientation guide_orientation = LfaGuideOrientation::Auto;
    LfaControlSide control_side = LfaControlSide::Auto; // Programmatic Control side (auto/disabled in SmartFiducial; default Right/Bottom)
    float guide_view_zoom = 1.0f;        // Deprecated legacy field (retained for JSON compat; UI view zoom is handled purely by FIAViewport/viewBox)
    float fiducial_guide_fill_frac = 0.37f; // SmartFiducial 4-corner guide outer span as fraction of raw frame (0.37 = comfortable handheld focus distance, invariant to UI viewZoom!)
    float guide_tick_norm = 0.65f;       // Control target along raw center axis (0.65 -> right/bottom, 1-0.65 -> left/top)
    float guide_pos_sigma_frac = 0.065f; // Spatial Gaussian prior sigma around tick mark (fraction of raw min(W,H))
    float guide_roi_along_frac = 0.20f;  // Rotated elliptical Control ROI semi-axis along strip axis (fraction of raw frame length)
    float guide_roi_perp_frac = 0.09f;   // Rotated elliptical Control ROI semi-axis across strip (fraction of raw frame width)
    float fiducial_roi_tighten_frac = 0.45f; // Single multiplier tightening Control ROI (along & across) when fiducials lock upstream
    float guide_angle_sigma_deg = 12.0f; // Angular Gaussian prior sigma around guide orientation
    float guide_max_angle_dev_deg = 32.0f; // Hard angular gate around chosen guide orientation
    bool guide_tick_dot = false;         // false = symmetrical dashed perpendicular Control line; true = circle/dot marker
    std::string guide_color = "rgba(250,204,21,0.92)";       // Crisp high-visibility yellow centerline guide
    std::string guide_tick_color = "#1d4ed8";                // 100% opaque dark blue Control guide (high contrast on white membranes)
    std::string guide_perimeter_color = "rgba(29,78,216,0.92)"; // Thin solid dark blue LFA analysis-zone perimeter guide
    float guide_line_width = 12.0f;
    float guide_tick_len_frac = 0.16f;   // Control guide total length as fraction of image width (0.16 at 1x -> 0.08 at 2x = 16% view width)
    float guide_dot_radius = 24.0f;

    // Guide / fixed ROI (used in FixedRoi or GuideAssisted mode)
    Rect roi = {};
    int rotate_cw_deg = 0;

    // Physical strip geometry (mm) — self-adjusts automatically with live `px_per_mm` in AutoStrip/GuideAssisted!
    float strip_length_mm = 26.0f;
    float strip_width_mm = 4.5f;
    float stripe_width_mm = 0.9f;
    float profile_width_ratio = 0.60f; // Fraction of strip_width_mm integrated for 1D profile
    float control_guess_norm_x = 0.66f; // Expected normalized X of Control line along strip (0..1)
    float control_guess_norm_y = 0.50f;
    float fixed_px_per_mm = 32.0f;     // Used when registration_mode == FixedRoi
    float canonical_px_per_mm = 24.0f; // Resolution of internal canonical strip grid

    // Target test lines relative to Control anchor (0.0 mm) — single Test line T_A by default
    LfaTestSpacingMode test_spacing_mode = LfaTestSpacingMode::Millimeters;
    float test_offset_strip_mult = -1.25f; // Used when test_spacing_mode == StripWidthMult (offset = mult * strip_width_mm)
    float test_search_sigma_mm = 1.5f;     // Positional prior scale (mm) at peak (sets Beta concentration k = t*(1-t)*(L/sigma)^2 = 4.0; see study 07)
    float test_min_dist_mm = 3.5f;         // Finite Beta window start distance from Control (mm); t = 0 here (weight = 0)
    float test_beta_mode_t = 0.2f;         // Normalized Beta peak location in (0, 1); 0.2 maps 5.0 mm -> window length 5*(5-3.5) = 7.5 mm (to 11.0 mm)
    bool test_use_beta = true;             // true = finite-support skewed Beta prior on [d_min, d_min + (d_mode - d_min)/mode_t]; false = Gaussian
    float test_dist_rank_power = 0.0f;     // Optional 1/DistRank^p factor layered on Test prior (0.0 = pure prior)
    float magenta_ratio_penalty = 2.0f;    // Exponent p for ratio-based magenta discriminator (G/max(R,B))^p vs neutral shadows
    bool auto_test_direction = true;       // In unguided Auto mode, search toward strip interior; in Guided mode, uses assumed direction
    float min_peak_mad_mult = 0.0f;        // Optional MAD pull threshold (0 = Python/R honest noise parity via Beta prior!)
    float min_peak_abs_floor = 0.0f;       // Optional absolute amplitude floor for peak pull (0 = preserve negative noise blips)
    float min_line_snr = 4.0f;             // SNR threshold above bg_noise_mad for positive line confidence
    std::vector<LfaTargetLine> test_lines = {
        {"T_A", -5.0f}
    };

    // Control line matched-filter & peak ranking parameters
    float dist_rank_power = 2.0f;    // Matches Flow direct - LAM.ipynb (1.0 or 2.0)
    float min_spacing_mult = 1.5f;   // Minimum spacing between 2D maxima in units of stripe_width
    float min_control_response = 6.0f; // Minimum matched-filter response to detect Control line

    // 1D profile & two-step ALS baseline quantification parameters
    tools::ProfileAgg profile_agg = tools::ProfileAgg::Mean;
    float profile_quantile = 0.5f;
    double als_lambda_factor = 8.0;      // Step-1 global LAMBDA = stripe_width_px * als_lambda_factor (Python style)
    double als_log10_lambda = -1.0;      // If > 0, overrides linear lambda with 10^als_log10_lambda (R style)
    double als_p = 3.162e-6;             // 10^(-5.5) default matching Flow direct - LAM.ipynb (avoids clipping into peaks)
    double local_als_lambda_mult = 2.0;  // Step-2 local shoulder baseline stiffness multiplier
    double local_als_p = -1.0;           // If > 0, overrides als_p for Step-2 local shoulder baseline
    int als_max_iter = 30;
    float presmooth_w = 10.0f;           // Pre-smooth width in canonical pixels (0 = disabled)
    float peak_smooth_mult = 0.35f;      // Local Gaussian peak averaging width = peak_smooth_mult * stripe_width (default 0.35)
    float local_bg_win_mult = 1.5f;      // Local shoulder baseline half-width = local_bg_win_mult * stripe_width
    LfaLocalBgMode local_bg_mode = LfaLocalBgMode::Als; // "als" or "warrick" (alias: "window_auc"); both always quantify to Step-2 local ALS y=0!
    float peak_win_mult = 3.2f;          // Fixed Warrick window.auc width = odd round(peak_win_mult * stripe_width_px)
    bool adaptive_peak_window = true;    // Iteratively optimize Warrick window width on Control via marginal AUC gain knee!
    float adaptive_win_min_mult = 1.2f;  // Starting narrow window multiple of stripe_width_mm (e.g. 1.2 * 0.9 = 1.08 mm)
    float adaptive_win_max_mult = 4.6f;  // Maximum adaptive window multiple of stripe_width_mm (also capped < 0.85 * test_min_dist)
    float adaptive_auc_gain_thresh = 0.055f; // Stop expanding when (dAUC_zero / dw) / C_Peak <= thresh (5.5% tail knee)
    float peak_edge_precision = 1e-4f;   // Below-chord shoulder inclusion precision (a < prec vs b > prec)
    bool baseline_clip_negative = false; // false = preserve negative excursions before Step-2 local baseline (prevents bias!)
    float baseline_neg_floor = -25.0f;   // Optional soft lower floor when baseline_clip_negative=false
    bool stretch_smoothed = false;       // false = Python FlowAnalysisScripts (raw z), true = R LFAReaderApp (x.smooth)

    // Noise suppression parameters (Python/R parity: keep honest subtle membrane noise around baseline!)
    float noise_level = 4.0f;        // Manual noise level (ignored if auto_noise_level = true)
    bool auto_noise_level = false;   // If true, sets noise_level = auto_noise_sigma_mult * estimateBackgroundMAD()
    float auto_noise_sigma_mult = 3.0f;
    float suppression_factor = 1.0f; // 1.0 = identity/off (Python default); >1 for nonlinear suppression
    int median_window = 1;           // 1 = off (Python default, preserves honest subtle background noise blips!)

    // Quality & safety gates
    float min_px_per_mm = 4.5f;        // Below -> DEGRADED (TOO_FAR); supports 1x sensor feeds under 2x browser pseudo-zoom
    float max_px_per_mm = 80.0f;       // Above -> DEGRADED (TOO_CLOSE_CLIPPED)
    float edge_margin_px = 6.0f;       // Strip corners within margin of frame edge -> DEGRADED (CLIPPED_EDGE)
    float max_tilt_deg = 40.0f;        // Above -> DEGRADED (TILT_EXCESSIVE)
    bool allow_portrait_90 = true;     // Accept vertical (~+/-90 deg) cassettes/strips cleanly without TILT_EXCESSIVE
    float min_edge_sharpness = 0.14f;  // Exposure-invariant normalized edge gradient below -> DEGRADED (LOW_FOCUS)
    float min_focus_var = 6.0f;        // Fallback Laplacian variance threshold (FixedRoi mode)
    float max_glare_fraction = 0.03f;  // Fraction of strip >= glare_thresh -> DEGRADED (GLARE_SATURATED)
    float glare_thresh = 254.0f;       // True 8-bit saturation clipping threshold (254..255)
    float min_control_signal = 12.0f;  // Below -> SEARCHING / NO_CONTROL_LINE

    // Result-based temporal lock, pose smoothing & fixed-span box anchoring
    bool fixed_box_from_control = true;    // Anchor strip box length relative to Control & expected Test distance
    float pose_smooth_alpha = 0.28f;       // Velocity-adaptive EMA pose smoothing (0.28 when still -> up to 0.85 on fast pan; 1.0 = off)
    int lock_required_frames = 3;          // Minimum steady frames in single-frame mode (in rolling mode, uses rolling_frames)
    float lock_max_ctrl_rel_dev = 0.06f;   // Result-based lock: Control peak quantification within +/-6% across lock window
    int lock_max_culled_outliers = 2;      // Result-based lock: max ESD-culled outliers allowed (default 2 -> 7/9, 8/9, 9/9 OK)
    bool lock_require_zero_outliers = false; // Legacy alias: if true, overrides lock_max_culled_outliers to 0
    float lock_max_dx_px = 18.0f;          // Legacy pose-stability parameter (retained for JSON config compatibility)
    float lock_max_dangle_deg = 4.5f;
    float lock_max_dscale_frac = 0.10f;
    int burst_frames = 5;            // Default number of frames N to aggregate on explicit burst capture
    int burst_buffer_capacity = 16;  // Ring-buffer capacity (automatically >= max(burst_frames, rolling_frames))
    LfaBurstAggMode burst_agg_mode = LfaBurstAggMode::ProfileMedian;
    float burst_scale_penalty = 12.0f; // Regularization penalty lambda*(s - 1)^2 discouraging spurious scaling on neg strips
    float burst_max_scale_dev = 0.02f; // Tight +/-2% hand-jitter profile scale bound (0% when fiducials supply exact scale!)

    // Real-time rolling 1D profile aggregation (emits a single consistent ResultPacket every frame!)
    // Allowed odd values: {1, 3, 5, 7, 9, 11, 13, 15} (recommended live rolling preset: 9)
    int rolling_frames = 1;                // 1 = single-frame live output; odd 3..15 = rolling last-N aggregation
    float rolling_outlier_confidence = 0.0f; // 0.0 = off (default); e.g. 0.95 or 0.99 = Rosner ESD outlier culling vs median
    int rolling_max_cull = 0;              // 0 = auto (N-1)/2 cap; >0 = explicit max culled outliers per rolling window

    // Display & capture-crop parameters (emitted in ResultPacket.data.display for fast JS/Shiny/PWA views)
    float plot_y_max = 150.0f;             // Fixed Y-axis upper bound (on ~255 signal scale)
    bool plot_asinh = false;               // Enable asinh Y-axis transform to enhance near-noise-floor peaks
    float plot_asinh_cofactor = 5.0f;      // Cofactor c in asinh(y / c)
    float crop_pad_trans_px = 10.0f;       // Transverse padding (px) around cropped strip image
    float crop_pad_long_px = 30.0f;        // Longitudinal padding (px) at each end of cropped strip image

    // Output options
    bool include_vectors = true;
    bool compute_auc = true;

    // Radiometric calibration & glide-scan options (100% opt-in; defaults preserve legacy behavior byte-for-byte)
    LfaCalibrationMode calibration_mode = LfaCalibrationMode::Legacy;
    LfaHydrationState hydration_state = LfaHydrationState::Wet; // Manual widget parameter (Wet vs Dry lot curve)
    LfaScanMode scan_mode = LfaScanMode::Stationary;
    tools::SmartFiducialConfig fiducial_config = {};
    tools::VisualScoreCard visual_scorecard = {}; // Flow Flip 0..9 visual scorecard PCHIP translator
    float glide_lower_quantile = 0.25f; // Lower reflectance envelope quantile (0.25 -> 75th pct of absorbance drop)
};

struct LfaLineMeasurement {
    std::string id;
    float expected_x_mm = 0.0f;
    float peak_x_mm = 0.0f;
    float left_x_mm = 0.0f;    // Left peak shoulder edge (x1) in mm relative to Control anchor
    float right_x_mm = 0.0f;   // Right peak shoulder edge (x2) in mm relative to Control anchor
    bool edges_valid = false;  // True when Warrick window.auc identified clean left/right peak shoulders
    float peak_hi = 0.0f;
    float peak_lo = 0.0f;
    float signal = 0.0f;
    float ratio_to_control = 0.0f;
    float snr = 0.0f;
    float confidence = 0.0f;
    double auc = 0.0;                  // Raw pixel-unit trapezoidal AUC along profile x-axis
    double auc_ratio_to_control = 0.0; // Scale-invariant AUC_T / AUC_C ratio
    float visual_score = 0.0f;         // Continuous decimal Visual Scoring Card score (0.0 .. 9.0)
};

// Specialized Lateral Flow Assay Computer implementing IComputer by composing `fia::tools`.
class LfaComputer : public IComputer {
public:
    LfaComputer();
    explicit LfaComputer(const LfaConfig& cfg);

    std::string id() const override { return "lfa"; }
    std::string version() const override { return "0.1.0"; }

    void setConfig(const LfaConfig& cfg);
    const LfaConfig& config() const { return cfg_; }

    // Hot-reloadable JSON config parser (zero external JSON library dependency).
    bool configure(std::string_view json_config, std::string& error_out) override;

    // Analyze one oriented camera frame -> universal ResultPacket (`schema_version: "1.0"`).
    ResultPacket compute(const ImageView& frame, const FrameMeta& meta = {}) override;

    // Quantify the pose-registered multi-frame average of the last `max_frames` sharp, valid
    // canonical patches accumulated during live tracking (for high-SNR paired captures!).
    ResultPacket computeRegisteredBurstAverage(int max_frames = 0) const;

    int bufferedBurstFrames() const { return static_cast<int>(burst_patches_.size()); }

    void reset() override;

private:
    struct StripPoseEstimate {
        bool found = false;
        bool clipped_edge = false;
        Pose2D pose;
        float measured_length_px = 0.0f;
        float measured_width_px = 0.0f;
        float edge_sharpness = 0.30f; // Exposure-invariant normalized strip-edge gradient
        int wall_inliers = 0;         // Number of Stage-2 full-corridor wall inliers
        float control_hint_norm_x = -1.0f; // Optional control-line anchor hint inside [0..1] of window
        float candidate_score = 0.0f;
    };

    struct QuantOutput {
        bool valid = false;
        float control_x_patch = 0.0f;
        float control_y_patch = 0.0f;
        float control_response = 0.0f;
        float tilt_refinement_deg = 0.0f;
        LfaLineMeasurement control;
        std::vector<LfaLineMeasurement> tests;
        std::vector<float> x_mm;
        std::vector<float> raw_profile;
        std::vector<float> global_bg;
        std::vector<float> sig_rel_raw; // Illumination-flattened 1D profile BEFORE suppressNoise (for burst aggregation)
        std::vector<float> sig_rel;
        std::vector<float> smoothed;
        float bg_noise_mad = 0.0f;
        int peak_window_px = 0;
        float peak_window_mm = 0.0f;
    };

    StripPoseEstimate detectStripByControlLine(const ImageView& frame, const ImageF32& gray, const Rect& roi) const;
    StripPoseEstimate detectStripIlluminationFlattened(const ImageF32& gray) const;
    QuantOutput quantifyCanonicalPatch(const ImageF32& patch, float px_per_mm, bool refine_tilt,
                                       float control_guess_norm_x_override = -1.0f,
                                       const std::vector<float>* chroma_profile = nullptr,
                                       bool linear_diff_mode = false,
                                       bool lock_center_y = false) const;
    QuantOutput quantifyFrom1DProfile(const std::vector<float>& raw_profile,
                                      float control_x_px,
                                      float control_y_px,
                                      float control_response,
                                      float px_per_mm,
                                      bool already_flattened = false,
                                      const std::vector<float>* chroma_profile = nullptr,
                                      bool linear_diff_mode = false) const;
    struct RollingStats {
        int used_frames = 1;
        int buffer_count = 1;
        int target_frames = 1;
        int culled_frames = 0;
        uint64_t key_frame_index = 0;
        float latest_scale_to_ref = 1.0f;
        float angle_span_deg = 0.0f;
        float glare_slope_pct = 0.0f;
    };

    struct CalibrationStats {
        LfaCalibrationMode requested_mode = LfaCalibrationMode::Legacy;
        bool applied = false;
        std::string fallback = "none";
        LfaHydrationState hydration_state = LfaHydrationState::Wet;
        LfaScanMode scan_mode = LfaScanMode::Stationary;
        LfaControlSide requested_control_side = LfaControlSide::Auto;
        LfaControlSide effective_control_side = LfaControlSide::Auto;
        bool fiducials_flipped_180 = false;
        bool fiducials_upstream = false;
        int fiducials_found = 0;
        float psf_sigma_mm = 0.0f;
        float ccm_fit_rmse = 0.0f;
        float shading_asymmetry = 0.0f;
        float black_asymmetry = 0.0f;
        float perspective_tilt_deg = 0.0f;
        float strip_offset_u_mm = 0.0f;      // Consensus longitudinal Control-line shift in sticker metric mm
        float strip_offset_v_mm = 0.0f;      // Consensus transverse two-edge midline shift in sticker metric mm
        float strip_skew_deg = 0.0f;         // Consensus rotational skew of strip relative to sticker (deg)
        float view_angle_deg = 0.0f;
        float blank_reflectance = 0.0f;

        // Stationary glare & inter-fiducial consistency diagnostics
        bool fiducial_consistency_ok = true;
        bool glare_warning = false;
        bool hard_clipped = false;
        float strip_p98_rgb = 0.0f;
        float strip_hard_clip_frac = 0.0f;
        float w90_max_rgb = 0.0f;
        float w90_twist_pct = 0.0f;
        float k05_spread_pct = 0.0f;
        float crf_loo_max_pct = 0.0f;
        float neutral_chroma_dev_pct = 0.0f;
        float dynamic_range_dn = 0.0f;
        std::string warning_code;
        std::string warning_message;
        std::string device_id;
    };

    struct BufferedPatch {
        ImageF32 patch;
        std::vector<float> raw_profile;    // Inverted 1D raw profile
        std::vector<float> sig_rel;        // Pre-suppressNoise illumination-flattened 1D profile
        std::vector<float> chroma_profile; // Optional 1D RGB ratio profile G/max(R,B) (~1.0 neutral shadow, <1.0 magenta)
        float control_x_patch = 0.0f;
        float control_y_patch = 0.0f;
        float control_response = 0.0f;
        Pose2D pose;
        float focus_var = 0.0f;
        float glare_frac = 0.0f;
        float view_angle_deg = 0.0f;
        float blank_reflectance = 0.0f;
        bool fiducial_metric_scale = false; // True when patch was rectified via exact 4-corner fiducial homography
        uint64_t frame_index = 0;
        double timestamp_ms = 0.0;
        int img_w = 0;
        int img_h = 0;
    };

    QuantOutput aggregateBufferedProfiles(const std::vector<const BufferedPatch*>& frames,
                                          float canon_ppm,
                                          RollingStats& stats_out) const;
    std::string buildDataJson(const Pose2D& pose, const QuantOutput& q,
                              float focus_var, float glare_frac,
                              const RollingStats& rolling,
                              float strip_len_px, float strip_wid_px,
                              float ctrl_world_x, float ctrl_world_y,
                              const CalibrationStats* cal = nullptr) const;
    void appendOverlays(ResultPacket& pkt, const Pose2D& pose, int patch_w, int patch_h,
                        float step, float canon_ppm, const QuantOutput* q,
                        const std::string& box_color,
                        float overlay_ctrl_x_patch = -1.0f,
                        float overlay_ctrl_y_patch = -1.0f,
                        float overlay_scale_to_ref = 1.0f) const;
    void appendViewfinderGuideOverlays(ResultPacket& pkt, int img_w, int img_h) const;

    LfaConfig cfg_;

    struct StripMetricRelPose {
        float du_ctrl_mm = 0.0f;
        float dv_strip_mm = 0.0f;
        float dtheta_deg = 0.0f;
    };

    // Temporal lock & rolling/burst ring-buffer state
    bool has_prev_pose_ = false;
    Pose2D prev_pose_;
    bool has_prev_fiducials_ = false;
    std::array<Point2f, 4> prev_fiducial_corners_ = {};
    int fid_miss_streak_ = 0;
    std::deque<StripMetricRelPose> strip_rel_history_;
    int strip_rel_jump_streak_ = 0;
    float prev_ctrl_x_ = 0.0f;
    float prev_ctrl_y_ = 0.0f;
    float prev_len_px_ = 0.0f;
    int steady_streak_ = 0;
    int miss_streak_ = 0;
    double last_buffered_ts_ms_ = -1.0;
    std::deque<float> ctrl_signal_history_; // Recent quantified Control peaks for result-based lock steadiness
    std::deque<BufferedPatch> burst_patches_;
    CalibrationStats last_cal_stats_;
    std::string last_device_id_;
};

} // namespace computers
} // namespace fia
