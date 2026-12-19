#pragma once

#include "fia/tools/types.hpp"

namespace fia {
namespace tools {

enum class TieBgMethod : uint8_t {
    None = 0,
    RollingBall = 1,
    RbfWeighted = 2,
    VarWeighted = 3,
    ComboWeighted = 4
};

struct TieConfig {
    bool simple = true;                  // true: uniform-I 1-Poisson; false: full Teague 2-Poisson
    float dz_um = 3.0f;                  // @param(min>0, max=25, step=0.25) Strictly positive z-separation between lo and hi (um)
    float pixel_size_um = 6.45f;         // @param(min>0, max=20, step=0.05) Camera sensor pixel size (um)
    float magnification = 20.0f;         // @param(min>0, max=100, step=1) Objective magnification (sample pixel = pixel_size_um / magnification)
    float wavelength_nm = 600.0f;        // @param(min>0, max=900, step=5) Spectrally weighted brightfield illumination wavelength (nm)
    float cutoff_px = 250.0f;            // @param(min=0, max=1000, step=5, strict_min=T) Physical Tikhonov high-pass feature-size cutoff in pixels (0 disables)
    float intensity_floor_frac = 0.001f; // @param(min>0, max<1, step=0.001) Floor fraction of max(I0) for safe division in simple=false mode
    TieBgMethod bg_method = TieBgMethod::ComboWeighted; // Post-TIE background removal: combo_weighted, none, rolling_ball, rbf_weighted, or var_weighted

    // Optional post-TIE background removal parameters (used when bg_method != None)
    float rbf_radius = 5.0f;             // @param(min>0, max=100, step=0.5) Rolling-ball / sliding-paraboloid radius (px)
    bool rbf_paraboloid = true;          // true: sliding paraboloid; false: classic rolling ball
    bool rbf_presmooth = true;           // Apply 3x3 mean presmoothing before rolling-ball subtraction
    float rbf_percentile = 0.5f;         // @param(min=0, max=100, step=0.1, strict=T) Lowest X% (0..100) of RBF-subtracted pixels treated as background (0 disables RBF)
    float var_radius = 4.0f;             // @param(min=1, max=25, step=0.5, strict_min=T) Circular local SD disk radius on hi for VarWeighted / ComboWeighted (px)
    float var_sigma = 1.0f;              // @param(min=-2, max=10, step=0.25) Signed SD threshold in MAD units above/below mode (sd <= mode + var_sigma * mad; 1.0 matches w > 0.5)
    bool filter_sd_zeros = true;         // Exclude local_sd <= 0 pixels when estimating background SD mode and MAD
    float decay_radius = 5.0f;           // @param(min>0, max=50, step=0.5) Power-decay convolution half-weight radius R (px)
    float decay_power = 3.5f;            // @param(min>0, max=10, step=0.1) Power-decay convolution exponent p
};

struct TieResult {
    ImageF32 phase;       // Retrieved optical phase shift (radians), background-corrected if bg_method != None
    ImageF32 background;  // Estimated phase background surface (empty if bg_method == None)
    MaskU8 bg_mask;       // Final combined background weight mask (populated for weighted bg_methods)
    ImageF32 var_weights; // Continuous variance weights on hi (populated for VarWeighted / ComboWeighted)
    MaskU8 var_mask;      // Opened variance-only background mask (populated for VarWeighted / ComboWeighted)
    MaskU8 rbf_mask;      // RBF-percentile-only background mask (populated for RbfWeighted / ComboWeighted)
};

// Boundary-artifact-free Transport of Intensity Equation (TIE) quantitative phase retrieval
// using mirror-symmetric 2D FFT (Zuo et al., Opt. Express 22:9220, 2014).
// Supports 2-plane (`mid == nullptr`) and 3-plane (`mid != nullptr`) stacks.
TieResult computeTiePhase(const ImageF32& lo,
                          const ImageF32& hi,
                          const ImageF32* mid = nullptr,
                          const TieConfig& cfg = {});

} // namespace tools
} // namespace fia
