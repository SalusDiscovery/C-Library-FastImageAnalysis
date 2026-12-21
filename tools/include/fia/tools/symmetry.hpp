#pragma once

#include "fia/tools/types.hpp"

#include <cstdint>
#include <vector>

namespace fia {
namespace tools {

// Similarity metric for paired reflectional and rotational symmetry evaluation.
// All metrics are strictly invariant to positive affine exposure scaling I -> a*I + b (a > 0):
//   - Spearman: rank correlation (invariant to any strictly monotone tone curve; matches JEX).
//   - Pearson: mean-centered linear correlation (invariant to a*I + b).
//   - L1Centered: 1 - sum(|x - y|) / sum(|x - mu| + |y - mu|) (robust & invariant to a*I + b).
enum class SymmetryMetric : uint8_t {
    Spearman = 0,
    Pearson = 1,
    L1Centered = 2
};

// Baseline subtraction mode for m-fold angular Fourier harmonic amplitudes.
//   - Min (default): subtracts region minimum intensity before summing -> strictly invariant to a*I + b.
//   - Mean: subtracts region mean intensity (zero-mean harmonic contrast).
//   - None: raw pixel values (exact JEX DefaultSymmetryLineAngle formula; invariant to multiplicative a*I).
enum class HarmonicBaselineMode : uint8_t {
    Min = 0,
    Mean = 1,
    None = 2
};

struct AngularHarmonicRow {
    int fold = 1;
    float angle_deg = 0.0f;   // Principal m-fold symmetry angle in [0, 360 / fold) degrees (CW from +x)
    float amplitude = 0.0f;   // Normalized harmonic amplitude in [0, 1]
    float cos_mean = 0.0f;    // Mean of w * cos(m * theta)
    float sin_mean = 0.0f;    // Mean of w * sin(m * theta)
    float magnitude = 0.0f;   // sqrt(cos_mean^2 + sin_mean^2)
};

struct AngularHarmonicsResult {
    bool valid = false;
    Point2f center = {};      // Center used for polar coordinates
    int pixel_count = 0;      // Number of contributing pixels
    float baseline_used = 0.0f;
    std::vector<AngularHarmonicRow> folds;
};

// Single-pass m-fold angular Fourier harmonic analysis for m = 1..max_fold
// (C++17 generalization of JEX DefaultSymmetryLineAngle).
// Works on intensity images (img != nullptr) or pure binary shape masks (img == nullptr, mask != nullptr).
// Optional annulus [r_min, r_max] restricts evaluation radially (r_max <= 0 disables outer cap).
// @param mask Optional binary mask or label image restricting the region analyzed (or standalone shape when img is NULL)
// @param center Optional polar origin c(x, y) in pixels (NULL computes intensity-weighted center of mass)
// @param max_fold(name="Max Fold Order", min=1, max=24, step=1, strict_min=T) Maximum rotational fold order m to evaluate (computes m = 1..max_fold in a single pass)
// @param r_min(name="Inner Radius (px)", min=0, max=2000, step=1, strict_min=T) Inner exclusion radius in pixels around center
// @param r_max(name="Outer Radius (px)", min=0, max=4000, step=1, strict_min=T) Outer inclusion radius in pixels around center (0 = unbounded)
// @param baseline_mode(name="Baseline Mode") Intensity baseline subtraction: min (strictly affine exposure-invariant), mean (zero-mean), or none (raw JEX formula)
// @param radial_power(name="Radial Weight Power", min=-2, max=4, step=0.5) Optional radial weighting exponent p in r^p (0 = uniform pixel weighting; >0 emphasizes outer rim)
AngularHarmonicsResult computeAngularHarmonics(
    const ImageF32* img,
    const MaskU8* mask = nullptr,
    Point2f center = {0.0f, 0.0f},
    bool use_center = false,
    int max_fold = 6,
    float r_min = 0.0f,
    float r_max = 0.0f,
    HarmonicBaselineMode baseline_mode = HarmonicBaselineMode::Min,
    float radial_power = 0.0f);

struct ReflectionAxisRow {
    float angle_deg = 0.0f;
    float score = 0.0f;
    int pair_count = 0;
};

struct ReflectionSymmetryResult {
    bool valid = false;
    Point2f center = {};
    SymmetryMetric metric = SymmetryMetric::Spearman;
    float mean_score = 0.0f;
    float min_score = 0.0f;
    float max_score = 0.0f;
    std::vector<ReflectionAxisRow> axes;
};

// Evaluate reflectional symmetry across one or more line angles (degrees CW from +x) passing through `center`
// (fast C++17 affine-reflection port of JEX MirroredLabelRegionCursor / TwinMirroredLabelRegionCursor).
// Visits each mirrored pixel pair exactly once with bilinear interpolation; strictly exposure-invariant.
// @param angles_deg(name="Mirror Angles (deg)") One or more mirror-line angles in degrees clockwise from +x passing through center
// @param center Optional reflection origin c(x, y) in pixels (NULL uses intensity-weighted center of mass)
// @param mask Optional binary mask or label image restricting evaluated pixels
// @param r_min(name="Inner Radius (px)", min=0, max=2000, step=1, strict_min=T) Inner exclusion radius in pixels around center
// @param r_max(name="Outer Radius (px)", min=0, max=4000, step=1, strict_min=T) Outer inclusion radius in pixels around center (0 = unbounded)
// @param metric(name="Similarity Metric") Exposure-invariant paired similarity: spearman (rank correlation, matches JEX), pearson (linear), or l1_centered (robust L1)
// @param paired_inside_only(name="Both Reflected Inside") TRUE requires both a pixel and its mirror reflection to lie inside the mask/annulus; FALSE matches JEX union pairing
// @param weights Optional continuous per-pixel weight image for weighted correlation
ReflectionSymmetryResult computeReflectionSymmetry(
    const ImageF32& img,
    const std::vector<float>& angles_deg,
    Point2f center = {0.0f, 0.0f},
    bool use_center = false,
    const MaskU8* mask = nullptr,
    float r_min = 0.0f,
    float r_max = 0.0f,
    SymmetryMetric metric = SymmetryMetric::Spearman,
    bool paired_inside_only = false,
    const ImageF32* weights = nullptr);

struct RotationalFoldRow {
    int fold = 2;
    float score = 0.0f;
    int pair_count = 0;
};

// Evaluate pure rotational C_m self-symmetry by correlating I(r, theta) with I(r, theta + 2*pi/m)
// over an optional mask and radial annulus [r_min, r_max]. Strictly exposure-invariant.
// @param folds(name="Rotational Folds") One or more integer fold orders m (correlates I(r, theta) with I(r, theta + 360/m))
// @param center Optional rotation origin c(x, y) in pixels (NULL uses intensity-weighted center of mass)
// @param mask Optional binary mask or label image restricting evaluated pixels
// @param r_min(name="Inner Radius (px)", min=0, max=2000, step=1, strict_min=T) Inner exclusion radius in pixels around center
// @param r_max(name="Outer Radius (px)", min=0, max=4000, step=1, strict_min=T) Outer inclusion radius in pixels around center (0 = unbounded)
// @param metric(name="Similarity Metric") Exposure-invariant paired similarity: spearman, pearson, or l1_centered
// @param weights Optional continuous per-pixel weight image
std::vector<RotationalFoldRow> computeRotationalSymmetry(
    const ImageF32& img,
    const std::vector<int>& folds,
    Point2f center = {0.0f, 0.0f},
    bool use_center = false,
    const MaskU8* mask = nullptr,
    float r_min = 0.0f,
    float r_max = 0.0f,
    SymmetryMetric metric = SymmetryMetric::Spearman,
    const ImageF32* weights = nullptr);

struct SymmetryAxisCorrRow {
    int fold = 1;
    int axis_index = 1;
    float angle_deg = 0.0f;
    float correlation = 0.0f;
    int pair_count = 0;
};

struct SymmetryFeaturesResult {
    bool valid = false;
    Point2f center = {};
    int max_fold = 6;
    SymmetryMetric metric = SymmetryMetric::Spearman;
    std::vector<AngularHarmonicRow> harmonics;        // Size max_fold (m = 1..max_fold)
    std::vector<SymmetryAxisCorrRow> axis_corrs;      // All m axes for each fold m = 1..max_fold
    std::vector<float> mean_reflection_by_fold;       // Size max_fold
    std::vector<float> min_reflection_by_fold;        // Size max_fold
    std::vector<float> rotational_by_fold;            // Size max_fold (C_1 = 1.0, C_m for m >= 2)
};

// Comprehensive m-fold symmetry descriptor combining angular Fourier harmonics, per-axis dihedral
// reflectional correlations (JEX DefaultSymmetryCoefficients), and rotational C_m self-correlations.
// @param mask Optional binary mask or label image restricting evaluated pixels
// @param center Optional polar origin c(x, y) in pixels (NULL uses intensity-weighted center of mass)
// @param max_fold(name="Max Fold Order", min=1, max=12, step=1, strict_min=T) Maximum fold symmetry order m to compute (evaluates harmonics, m reflection axes, and C_m rotation for 1..max_fold)
// @param r_min(name="Inner Radius (px)", min=0, max=2000, step=1, strict_min=T) Inner exclusion radius in pixels around center
// @param r_max(name="Outer Radius (px)", min=0, max=4000, step=1, strict_min=T) Outer inclusion radius in pixels around center (0 = unbounded)
// @param metric(name="Similarity Metric") Exposure-invariant correlation metric: spearman (JEX default), pearson, or l1_centered
// @param baseline_mode(name="Baseline Mode") Harmonic baseline subtraction: min (strictly affine exposure-invariant), mean, or none
// @param paired_inside_only(name="Both Reflected Inside") TRUE requires both reflected points inside mask/annulus; FALSE matches JEX union pairing
SymmetryFeaturesResult computeSymmetryFeatures(
    const ImageF32& img,
    const MaskU8* mask = nullptr,
    Point2f center = {0.0f, 0.0f},
    bool use_center = false,
    int max_fold = 6,
    float r_min = 0.0f,
    float r_max = 0.0f,
    SymmetryMetric metric = SymmetryMetric::Spearman,
    HarmonicBaselineMode baseline_mode = HarmonicBaselineMode::Min,
    bool paired_inside_only = false);

struct RadialLocalizationRow {
    int label_id = 0;
    int area = 0;
    float rog2_signal = 0.0f;          // Intensity-weighted radius of gyration squared
    float rog2_mask = 0.0f;            // Uniform geometric radius of gyration squared
    float radial_localization = 0.0f;  // Ratio rog2_signal / rog2_mask (>1 peripheral, <1 central)
    float centroid_x = 0.0f;           // Geometric centroid X of region
    float centroid_y = 0.0f;           // Geometric centroid Y of region
    float weighted_cx = 0.0f;          // Intensity-weighted centroid X
    float weighted_cy = 0.0f;          // Intensity-weighted centroid Y
};

// Per-label Radius of Gyration Squared and Radial Localization Ratio
// (C++17 port of JEX DefaultRadiusOfGyrationSquared + DefaultRadialLocalization).
// When `use_center == true`, measures radial spread relative to `center` (e.g., tube center);
// when `use_center == false`, measures around each region's own centroid.
// When `subtract_min == true` (default), subtracts each region's minimum intensity so the ratio is
// strictly invariant to positive affine exposure scaling I -> a*I + b.
// @param labels Region label image (or binary mask) defining the objects to measure
// @param center Optional fixed reference point c(x, y) in pixels (NULL measures radial spread around each region's own geometric centroid)
// @param subtract_min(name="Subtract Region Min") TRUE subtracts each label's minimum intensity so the radial localization ratio is strictly invariant to positive affine exposure scaling I -> a*I + b
std::vector<RadialLocalizationRow> computeRadialLocalization(
    const ImageF32& img,
    const LabelImageI32& labels,
    Point2f center = {0.0f, 0.0f},
    bool use_center = false,
    bool subtract_min = true);

} // namespace tools
} // namespace fia
