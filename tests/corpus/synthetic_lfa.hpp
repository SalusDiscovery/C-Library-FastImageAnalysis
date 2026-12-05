#pragma once

#include "fia/tools/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace fia {
namespace corpus {

struct LfaLineSpec {
    std::string id;
    float offset_mm = 0.0f;       // Relative to Control anchor (0.0 = Control; negative = left of Control)
    float width_mm = 0.9f;        // FWHM-like band width in mm (sigma ~= width_mm / 2.355)
    float amplitude = 60.0f;      // Peak absorption drop in primary channel (0..200)
    // Relative RGB absorption spectrum (default = red gold-nanoparticle: absorbs green strongly, red weakly)
    float absorb_r = 0.18f;
    float absorb_g = 1.00f;
    float absorb_b = 0.72f;
};

struct LfaPhantomSpec {
    int canvas_width = 960;
    int canvas_height = 640;

    float strip_length_mm = 22.0f;
    float strip_width_mm = 4.5f;
    float px_per_mm = 32.0f;
    float control_offset_from_center_mm = 4.0f; // Control anchor slightly right of strip center

    // Realistic warm-white nitrocellulose membrane & dark cassette/bench surround
    float membrane_rgb[3] = {232.0f, 228.0f, 222.0f};
    float background_rgb[3] = {42.0f, 46.0f, 54.0f};
    float membrane_shading = 6.0f; // Subtle realistic longitudinal membrane unevenness

    std::vector<LfaLineSpec> lines = {
        {"C",   0.0f,  0.90f, 75.0f, 0.18f, 1.00f, 0.72f},
        {"T_B", -5.5f, 0.90f, 20.0f, 0.18f, 1.00f, 0.72f},
        {"T_A", -7.2f, 0.90f,  6.0f, 0.18f, 1.00f, 0.72f} // Faint LoD line
    };
};

struct MasterScene {
    ImageU8 rgba;
    Pose2D strip_pose; // Ground-truth pose of the strip center in master canvas
    LfaPhantomSpec spec;
};

// Render a clean, noise-free master RGBA8 LFA strip scene with exact physical ground truth.
MasterScene renderMasterLfaScene(const LfaPhantomSpec& spec);

enum class TrajectoryPhase : uint8_t {
    Empty = 0,
    Entering = 1,
    DegradedTooFar = 2,
    DegradedClipped = 3,
    DegradedGlare = 4,
    DegradedBlur = 5,
    JitterTracking = 6,
    QuietLocked = 7
};

const char* trajectoryPhaseToString(TrajectoryPhase p);

struct TrajectoryFrameSpec {
    uint64_t frame_index = 0;
    double timestamp_ms = 0.0;

    // Non-compounding transform applied directly from master scene center
    float tx_px = 0.0f;
    float ty_px = 0.0f;
    float angle_deg = 0.0f;
    float scale = 1.0f;

    // Lighting, glare, blur, and independent per-frame CMOS noise
    float exposure = 1.0f;
    float light_grad_x = 0.0f; // Intensity shift from left edge to right edge
    float light_grad_y = 0.0f; // Intensity shift from top edge to bottom edge
    float glare_strength = 0.0f;
    float glare_cx = 0.0f;
    float glare_cy = 0.0f;
    float glare_radius_px = 60.0f;
    float blur_sigma = 0.0f;
    float read_noise_sigma = 3.5f;  // Gaussian read noise (0..255 scale)
    float shot_noise_gain = 0.15f;  // Signal-dependent shot noise factor

    TrajectoryPhase expected_phase = TrajectoryPhase::QuietLocked;
    Pose2D ground_truth_pose; // Exact strip-center pose in the rendered frame
};

enum class TrajectoryKind : uint8_t {
    SlideInAndLock = 0,       // Empty -> smooth slide-in arc -> settling jitter -> quiet dwell
    QuietStationaryNoise = 1, // Zero motion + independent CMOS noise (mounted Dino-Lite baseline)
    FreeHandJitterHold = 2,   // Smooth low-freq drift + realistic hand jitter + CMOS noise (proves registered averaging!)
    ZoomAndTiltArc = 3,       // Too far -> smooth zoom & ±25 deg tilt arc -> too close/clipped -> recover
    LightingAndGlareArc = 4,  // Smooth shadow ramp sweep + specular glare crossing strip and receding
    FocusShakeBurst = 5       // Locked quiet dwell interrupted by brief hand-shake blur burst -> recover
};

struct VideoTrajectory {
    std::string name;
    double fps = 30.0;
    std::vector<TrajectoryFrameSpec> frames;
};

// Generate a smooth, physically realistic continuous camera trajectory (no random frame teleports).
VideoTrajectory generateTrajectory(TrajectoryKind kind,
                                   const MasterScene& master,
                                   double fps = 30.0);

// Render one frame directly from `master` (non-compounding!) with exact affine transform,
// lighting ramp, glare hotspot, optional blur, and independent deterministic per-frame CMOS noise.
ImageU8 renderTrajectoryFrame(const MasterScene& master,
                              const TrajectoryFrameSpec& tf,
                              uint32_t base_seed = 1337u);

// Write an ImageU8 (RGBA8/RGB8/Gray8) to a standard binary PPM (P6) file for visual inspection.
bool writePPM(const std::string& path, const ImageU8& img);

} // namespace corpus
} // namespace fia
