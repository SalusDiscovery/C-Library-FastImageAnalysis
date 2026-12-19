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
    bool simple = true;                   // true: uniform-I 1-Poisson; false: full Teague 2-Poisson
    float dz_um = 1.0f;                   // Effective z-separation between `lo` and `hi` in microns
    float pixel_size_um = 6.45f;          // Camera sensor pixel size in microns
    float magnification = 20.0f;          // Objective magnification (sample pixel = pixel_size_um / magnification)
    float wavelength_nm = 600.0f;         // Spectrally weighted brightfield illumination wavelength (nm)
    float cutoff_px = 250.0f;             // Physical Tikhonov high-pass feature-size cutoff in pixels (<= 0 disables)
    float intensity_floor_frac = 0.001f;  // Floor fraction of max(I0) for safe division in simple=false mode
    TieBgMethod bg_method = TieBgMethod::ComboWeighted;

    // Optional post-TIE background removal parameters (used when bg_method != None)
    float rbf_radius = 5.0f;
    bool rbf_paraboloid = true;
    bool rbf_presmooth = true;
    float rbf_percentile = 0.5f;          // Lowest X% (0..100) of RBF-subtracted pixels treated as background (< 0 ignores RBF)
    float var_radius = 4.0f;              // Circular local SD radius on `hi` for VarWeighted / ComboWeighted
    float decay_radius = 5.0f;            // Power-decay convolution radius R for weighted background smoothing
    float decay_power = 3.5f;             // Power-decay convolution exponent p
};

struct TieResult {
    ImageF32 phase;      // Retrieved optical phase shift (radians), background-corrected if bg_method != None
    ImageF32 background; // Estimated phase background surface (empty if bg_method == None)
    MaskU8 bg_mask;      // Background weight mask (populated for weighted bg_methods)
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
