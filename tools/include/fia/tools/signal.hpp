#pragma once

#include "fia/tools/types.hpp"

#include <vector>

namespace fia {
namespace tools {

enum class ProfileAgg : uint8_t {
    Mean = 0,
    Quantile = 1
};

struct LineProfileResult : ColumnarTable {
    std::vector<float> x;       // Coordinate along profile (0..N-1 or pixel X for horizontal scan)
    std::vector<float> y;       // Image Y coordinate of each sample point
    std::vector<float> signal;  // Aggregated intensity across perpendicular band
    int band_samples = 0;       // Number of perpendicular samples aggregated per point
};

// Extract a 1D intensity profile from p1 to p2 aggregating across perpendicular `band_width`.
// Uses a fast column-wise path for horizontal scans and exact bilinear perpendicular sampling
// for arbitrary angles (fixing the angled-profile bug in ROIs.py:77).
// @param band_width(min>0, max=100, step=1) Perpendicular averaging band width in pixels across the line segment
// @param agg Perpendicular aggregation mode: mean or quantile
// @param quantile(min=0, max=1, step=0.05, strict=T) Quantile in [0, 1] used across the perpendicular band when agg = "quantile"
// @param num_samples(min=0, max=2000, step=10, strict_min=T) Number of sample points along the line (0 auto-uses pixel length + 1)
LineProfileResult extractLineProfile(const ImageF32& img,
                                     Point2f p1,
                                     Point2f p2,
                                     float band_width = 1.0f,
                                     ProfileAgg agg = ProfileAgg::Mean,
                                     float quantile = 0.5f,
                                     int num_samples = 0);

// Linear intensity rescaling: maps [old_min, old_max] -> [new_min, new_max], with optional clipping.
// @param old_min Input minimum mapped to new_min
// @param old_max Input maximum mapped to new_max
// @param new_min Output target minimum
// @param new_max Output target maximum
// @param clip TRUE clamps output to [new_min, new_max]; FALSE allows extrapolation
std::vector<float> adjustIntensity(const std::vector<float>& x,
                                   float old_min, float old_max,
                                   float new_min, float new_max,
                                   bool clip = false);

// Per-sample baseline-relative intensity stretch (matches FlowAnalysisScripts::adjustIntensity with bg vector).
std::vector<float> adjustIntensity(const std::vector<float>& x,
                                   const std::vector<float>& old_min_vec,
                                   float old_max,
                                   float new_min, float new_max,
                                   bool clip = false);

// 1D Gaussian smoothing matching jbase.rollGaussian(x, w):
// sigma = w / 2, kernel half-width = 5 * round(w), edge-replication padding.
// @param w(min>0, max=50, step=0.5) Gaussian width parameter in samples (sigma = w / 2)
std::vector<float> rollGaussian1D(const std::vector<float>& x, float w);

// Centered 1D rolling median matching jbase.rollingMedian(x, window_size) with edge padding.
// @param window_size(min=1, max=101, step=2, strict_min=T) Rolling median window length in samples
std::vector<float> rollingMedian1D(const std::vector<float>& x, int window_size);

// Nonlinear noise suppression matching jbase.suppressNoise / .Rprofile::suppressNoise.
// @param median_window(min=1, max=51, step=2, strict_min=T) Pre-smoothing rolling median window length in samples (1 disables)
// @param noise_level(min>0, max=100, step=0.5) Reference noise floor amplitude below which signal is attenuated
// @param suppression_factor(min=0, max=10, step=0.1, strict_min=T) Steepness exponent controlling how strongly values below noise_level are suppressed
std::vector<float> suppressNoise(const std::vector<float>& x,
                                 int median_window = 1,
                                 float noise_level = 1.0f,
                                 float suppression_factor = 1.0f);

// Linear-ramp exponent variant matching .Rprofile::suppressNoise2.
// @param median_window(min=1, max=51, step=2, strict_min=T) Pre-smoothing rolling median window length in samples (1 disables)
// @param noise_level(min>0, max=100, step=0.5) Reference noise floor amplitude below which signal is attenuated
// @param suppression_factor(min=0, max=10, step=0.1, strict_min=T) Steepness exponent controlling sub-threshold attenuation
std::vector<float> suppressNoise2(const std::vector<float>& x,
                                  int median_window = 1,
                                  float noise_level = 1.0f,
                                  float suppression_factor = 1.0f);

struct BaselineALSResult : ColumnarTable {
    std::vector<float> baseline;   // Estimated smooth asymmetric baseline (z)
    std::vector<float> corrected;  // x_input - baseline
    std::vector<float> smoothed;   // Pre-smoothed input (if presmooth_w > 0, else copy of x)
    std::vector<float> weights;    // Final ALS weights
    int iterations = 0;            // Number of iterations executed (early exit supported)
};

// Exact O(N) Asymmetric Least Squares (Eilers & Boelens) baseline estimation
// using a dedicated SPD Pentadiagonal Cholesky (LDL^T) solver for (W + lambda * D^T D) z = W x.
// Note: `lambda` is linear (matching Python jbase.baselineALS). For R baseline::baseline.als
// compatibility where R takes log10(lambda), pass `std::pow(10.0, r_lambda)`.
// @param lambda(min>0, max=1000000, step=100) Second-derivative smoothness penalty (larger = stiffer, flatter baseline; typically 1e3..1e6)
// @param p(min>0, max<1, step=0.001) Asymmetry weight in (0, 1) for positive residuals (small p ~ 0.001..0.05 hugs below peaks)
// @param max_iter(min=1, max=200, step=1, strict_min=T) Maximum IRLS iterations (exits early once weights converge)
// @param presmooth_w(min=0, max=50, step=0.5, strict_min=T) Optional Gaussian pre-smoothing width before baseline fitting (0 disables)
// @param postsmooth_w(min=0, max=50, step=0.5, strict_min=T) Optional Gaussian smoothing width applied to corrected signal (0 disables)
BaselineALSResult baselineALS(const std::vector<float>& x,
                              double lambda,
                              double p = 0.002,
                              int max_iter = 30,
                              float presmooth_w = 0.0f,
                              float postsmooth_w = 0.0f);

struct SubpixelPeak1D {
    bool valid = false;
    int index = -1;       // Integer peak index
    float sub_index = 0.0f; // Sub-pixel refined index via 3-point parabolic fit
    float value = 0.0f;     // Parabolic interpolated peak amplitude
};

// Parabolic (3-point quadratic) sub-pixel peak refinement around `peak_idx`.
// @param peak_idx Integer sample index of the peak center to refine
SubpixelPeak1D refinePeakParabolic1D(const std::vector<float>& y, int peak_idx);

// Find the maximum in y[idx_start..idx_end] (inclusive, clamped) with sub-pixel parabolic refinement.
// @param idx_start Starting sample index of search window (inclusive)
// @param idx_end Ending sample index of search window (inclusive)
SubpixelPeak1D findMaxPeakInWindow1D(const std::vector<float>& y, int idx_start, int idx_end);

// Trapezoidal Area Under Curve over x[idx_start..idx_end], y[idx_start..idx_end] (inclusive).
// If x is empty, assumes unit spacing (dx = 1).
// @param idx_start Starting sample index for integration (inclusive)
// @param idx_end Ending sample index for integration (inclusive)
double trapezoidAUC(const std::vector<float>& x,
                    const std::vector<float>& y,
                    int idx_start,
                    int idx_end);

// ============================================================================
// Extended 1D Vector, Background Estimation, Rolling, Peak/AUC & Crossing Tools
// (Ported from vetted ReferenceScripts/.Rprofile and ReferenceScripts/jbase.py)
// ============================================================================

// --- Ranking, Normalization & Robust Quantile Statistics ---

// Average tie-breaking 1-based ranks (matches R rank() and jbase.getRanks()).
std::vector<float> computeRanks(const std::vector<float>& x);

// Min-max normalize a vector to [0, 1]. Returns zeros if constant.
std::vector<float> normalizeMinMax(const std::vector<float>& x);

struct MedMadResult {
    float median = 0.0f;
    float mad = 0.0f; // 1.4826 * median(|x - median|) (Gaussian-consistent sigma)
};

// Robust location and scale (matches jbase.med_mad and .Rprofile::myMAD).
MedMadResult medMAD(const std::vector<float>& x);

// Mean of values falling within [quantile(q_lo), quantile(q_hi)] (jbase.quantile_mean).
// @param q_lo(min=0, max=1, step=0.05, strict=T) Lower quantile cutoff in [0, 1] (inclusive)
// @param q_hi(min=0, max=1, step=0.05, strict=T) Upper quantile cutoff in [0, 1] (inclusive)
float quantileMean(const std::vector<float>& x, float q_lo = 0.5f, float q_hi = 1.0f);

// Median of values falling within [quantile(q_lo), quantile(q_hi)] (jbase.quantile_median).
// @param q_lo(min=0, max=1, step=0.05, strict=T) Lower quantile cutoff in [0, 1] (inclusive)
// @param q_hi(min=0, max=1, step=0.05, strict=T) Upper quantile cutoff in [0, 1] (inclusive)
float quantileMedian(const std::vector<float>& x, float q_lo = 0.5f, float q_hi = 1.0f);

// Weighted percentile/quantile in [0, 1] (matches .Rprofile::weighted.percentile).
// @param q(min=0, max=1, step=0.05, strict=T) Target weighted quantile probability in [0, 1]
float weightedQuantile(const std::vector<float>& x, const std::vector<float>& weights, float q = 0.5f);

// --- Background & Noise-Floor Estimation ---

// Automatic quiet-background noise-floor estimator (matches jbase.getBGMad):
// computes centered rolling MAD (window=n_mad), sorts valid MADs, and returns the MAD at the
// minimum rolling range plateau (window=n_range).
// @param n_mad(min=2, max=51, step=1, strict_min=T) Rolling MAD window length in samples
// @param n_range(min=1, max=51, step=1, strict_min=T) Plateau search window over sorted rolling MADs
float estimateBackgroundMAD(const std::vector<float>& x, int n_mad = 5, int n_range = 7);

enum class WeightedBGWeight : uint8_t { DNorm = 0, InverseRank = 1 };
enum class WeightedBGType : uint8_t { Lower = 0, Middle = 1, Upper = 2 };

struct WeightedBGOptions {
    bool use_median_center = false; // false = mean/weighted mean, true = median/weighted median
    bool use_mad_scale = true;      // true = MAD, false = sample SD
    WeightedBGWeight weight_mode = WeightedBGWeight::DNorm; // Weighting kernel: d_norm (Gaussian) or inverse_rank
    WeightedBGType bg_type = WeightedBGType::Lower;         // Target baseline region: lower, middle, or upper tail
    float sd_adj = 1.0f;            // @param(min>0, max=10, step=0.1) Scale adjustment multiplier for outlier downweighting
};

// Outlier-downweighted scalar background estimator (matches .Rprofile::getWeightedBG).
float getWeightedBG(const std::vector<float>& x, WeightedBGOptions opts = {});

struct WeightedMeanSubResult : ColumnarTable {
    std::vector<float> corrected; // x - bg
    std::vector<float> baseline;  // Asymmetric weighted Gaussian background
};

// Single-pass asymmetric weighted-Gaussian background subtraction (matches .Rprofile::weightedMeanSubtraction).
// If custom_weights is empty, computes weights = 1 / pow^(x - smooth) automatically.
// @param width(min>0, max=200, step=1) Gaussian smoothing width in samples for baseline interpolation
// @param pow_base(min>0, max=10, step=0.1) Base b in automatic downweighting 1 / b^(x - smooth) (>1 suppresses positive peaks)
// @param reflect TRUE uses mirror-reflected boundary padding; FALSE uses edge clamping
WeightedMeanSubResult weightedMeanSubtraction(const std::vector<float>& x,
                                              float width,
                                              float pow_base = 2.0f,
                                              bool reflect = true,
                                              const std::vector<float>& custom_weights = {});

// --- Rolling Window Suite & Local Derivatives ---

enum class RollAlign : uint8_t { Center = 0, Left = 1, Right = 2 };

// Partial-window rolling statistics matching .Rprofile roll.mean / roll.min / roll.max / roll.sd / roll.rank.
// @param window_size(min=1, max=101, step=2, strict_min=T) Rolling window width in samples
// @param align Window alignment relative to each index: center, left, or right
std::vector<float> rollingMean1D(const std::vector<float>& x, int window_size, RollAlign align = RollAlign::Center);
// @param window_size(min=1, max=101, step=2, strict_min=T) Rolling window width in samples
// @param align Window alignment relative to each index: center, left, or right
std::vector<float> rollingMin1D(const std::vector<float>& x, int window_size, RollAlign align = RollAlign::Center);
// @param window_size(min=1, max=101, step=2, strict_min=T) Rolling window width in samples
// @param align Window alignment relative to each index: center, left, or right
std::vector<float> rollingMax1D(const std::vector<float>& x, int window_size, RollAlign align = RollAlign::Center);
// @param window_size(min=2, max=101, step=1, strict_min=T) Rolling window width in samples (>= 2)
// @param align Window alignment relative to each index: center, left, or right
std::vector<float> rollingSD1D(const std::vector<float>& x, int window_size, RollAlign align = RollAlign::Center);
// @param window_size(min=1, max=101, step=2, strict_min=T) Rolling window width in samples
// @param align Window alignment relative to each index: center, left, or right
std::vector<float> rollingRank1D(const std::vector<float>& x, int window_size, RollAlign align = RollAlign::Center);

// 3-point Lagrange quadratic derivative (handles both evenly & unevenly spaced x; .Rprofile::getDerivative).
// If x is empty, assumes unit spacing (0, 1, ..., n-1).
std::vector<float> derivative1D(const std::vector<float>& y, const std::vector<float>& x = {});

// Chord-minus-curve curvature integral (jbase.AUCdiff & jbase.rollAUCdiff).
// @param idx_start Starting sample index of chord interval (inclusive)
// @param idx_end Ending sample index of chord interval (inclusive)
float aucDiff(const std::vector<float>& y, int idx_start, int idx_end);
// @param window_size(min=3, max=101, step=1, strict_min=T) Rolling chord window width in samples
std::vector<float> rollingAUCDiff(const std::vector<float>& y, int window_size = 8);

// --- Multi-Peak / Valley Detection, Peak AUCs & Threshold Crossings ---

struct Peak1D {
    int index = -1;
    float x = 0.0f;
    float y = 0.0f;
};

// Detect all local peaks (or valleys if valleys=true) separated by >= neigh_lim samples
// with height >= (min_h_rel ? min_h * max(y) : min_h) (matches .Rprofile::getPeaks).
// @param neigh_lim(min=1, max=100, step=1, strict_min=T) Minimum sample spacing between neighboring extrema
// @param min_h(min=0, max=1, step=0.05) Minimum peak height (fraction of max(y) when min_h_rel = TRUE, else absolute)
// @param min_h_rel TRUE treats min_h as a fraction of max(y); FALSE treats min_h as an absolute height
// @param valleys TRUE detects local minima (valleys) instead of local maxima (peaks)
std::vector<Peak1D> findPeaks1D(const std::vector<float>& x,
                                const std::vector<float>& y,
                                int neigh_lim = 5,
                                float min_h = 0.1f,
                                bool min_h_rel = true,
                                bool valleys = false);

struct PeakAUCResult {
    int peak_index = -1;
    float peak_x = 0.0f;
    float peak_y = 0.0f;
    float left_x = 0.0f;
    float right_x = 0.0f;
    double auc = 0.0;
    double total_auc = 0.0;
};

// Automated peak/valley boundary detection + trapezoidal peak AUC integration (.Rprofile::calculate.peak.AUCs).
// If x is empty, assumes unit spacing (0, 1, ..., n-1).
// @param peak_neigh_lim(min=1, max=100, step=1, strict_min=T) Minimum sample spacing between detected peaks
// @param valley_neigh_lim(min=1, max=100, step=1, strict_min=T) Minimum sample spacing between flanking boundary valleys
// @param min_h(min=0, max=1, step=0.05) Minimum peak height (relative to max(y) when min_h_rel = TRUE)
// @param min_h_rel TRUE treats min_h as a fraction of max(y); FALSE treats min_h as absolute
// @param interpolate_bounds TRUE interpolates exact valley crossing endpoints before integrating
std::vector<PeakAUCResult> calculatePeakAUCs(const std::vector<float>& x,
                                             const std::vector<float>& y,
                                             int peak_neigh_lim = 5,
                                             int valley_neigh_lim = 5,
                                             float min_h = 0.1f,
                                             bool min_h_rel = true,
                                             bool interpolate_bounds = true);

// --- Warrick Chord-Window Peak Shoulder & AUC Detection (window.auc / find.peaks) ---

struct WindowPeakAUC {
    bool valid = false;
    int x1 = -1;                 // Left peak shoulder index (inclusive, 0-based)
    int x2 = -1;                 // Right peak shoulder index (inclusive, 0-based)
    int peak_index = -1;         // Integer argmax inside [x1..x2]
    float peak_sub_index = 0.0f; // 3-point parabolic sub-pixel peak index
    float peak_max = 0.0f;       // Peak amplitude at peak_index
    float chord_m = 0.0f;        // Endpoint chord slope (per sample)
    float chord_b = 0.0f;        // Endpoint chord intercept at index 0 of global signal
    float chord_at_peak = 0.0f;  // Endpoint chord value L(peak_index)
    double auc = 0.0;            // Selected trapezoidal AUC over [x1..x2]
    double auc_to_zero = 0.0;    // Trapezoidal AUC down to y=0 local baseline (Warrick method)
    double auc_above_chord = 0.0;// Trapezoidal AUC above endpoint chord L(x)
};

// Evaluate a single window y[win_start .. win_start + win_width - 1] using the Warrick
// endpoint-chord crossing rule (exact match to R window.auc).
// @param win_start Starting sample index of the window
// @param win_width(min=3, max=201, step=2, strict_min=T) Evaluation window width in samples (should span a full peak)
// @param subtract_chord TRUE integrates AUC above the endpoint chord; FALSE integrates down to y = 0 (Warrick method)
// @param y_precision(min=0, max=1, step=0.0001, strict_min=T) Tolerance for chord-crossing shoulder ties
WindowPeakAUC evalWindowAUC(const std::vector<float>& y,
                            int win_start,
                            int win_width,
                            bool subtract_chord = false,
                            float y_precision = 1e-4f);

// Centered rolling window peak & shoulder detector (exact match to R find.peaks):
// deduplicates unique (x1, x2, peak_index) peaks with auc > 0, sorted descending by auc,
// then peak_max, then ascending peak_index.
// @param win_width(min=3, max=201, step=2, strict_min=T) Rolling search window width in samples (wider merges close peaks)
// @param subtract_chord TRUE integrates AUC above the local endpoint chord; FALSE integrates down to y = 0
// @param y_precision(min=0, max=1, step=0.0001, strict_min=T) Tolerance for chord-crossing shoulder detection
std::vector<WindowPeakAUC> findPeaksWindowAUC(const std::vector<float>& y,
                                              int win_width = 15,
                                              bool subtract_chord = false,
                                              float y_precision = 1e-4f);

// --- Fast Lookup-Table Student's-t Quantile & One-Sided Rosner Generalized ESD ---

// Upper-tail Student's-t quantile t_{1 - p_upper, df} via 1 KB exact table + log-p interpolation.
// Accurate to <0.2% across df >= 1 and p_upper in [0.0001, 0.10].
// @param p_upper(min>0, max<0.5, step=0.001) Upper-tail probability in (0, 0.5)
// @param df(min=1, max=1000, step=1, strict_min=T) Degrees of freedom (>= 1)
float studentTQuantile(float p_upper, int df);

// One-sided upper Grubbs / ESD critical value G_crit(n, alpha) for sample size n >= 3.
// @param n(min=3, max=1000, step=1, strict_min=T) Sample size (>= 3)
// @param alpha(min>0, max<1, step=0.005) Significance level in (0, 1)
float grubbsUpperCriticalValue(int n, float alpha);

struct EsdOutlierResult : ColumnarTable {
    std::vector<bool> is_outlier; // True for each flagged upper outlier
    int outlier_count = 0;        // Number of flagged upper outliers (0..max_outliers)
};

// Iterative one-sided upper Rosner Generalized ESD test on non-negative discrepancy values `vals`.
// `confidence` is 1 - alpha (e.g., 0.95 or 0.99); 0 disables culling cleanly.
// `min_rel_scale` floors the sample SD at min_rel_scale * median(vals) to avoid false culling
// on ultra-clean low-variance benches.
// @param confidence(min=0, max<1, step=0.01, strict_min=T) Confidence level 1 - alpha (e.g. 0.99; 0 disables outlier culling)
// @param max_outliers(min=0, max=50, step=1, strict_min=T) Maximum number of upper outliers to test (0 auto-caps at floor((n - 3)/2))
// @param min_rel_scale(min=0, max=1, step=0.01, strict_min=T) Floor on sample SD as a fraction of median(vals) to prevent false culling
EsdOutlierResult detectUpperOutliersESD(const std::vector<float>& vals,
                                        float confidence = 0.99f,
                                        int max_outliers = 0,
                                        float min_rel_scale = 0.15f);

// Linearly interpolated threshold crossings (matches jbase.py & .Rprofile::findFirst*Crossing).
// @param thresh Threshold level to detect upward crossing
// @param undetected_val Sentinel value returned when no upward crossing occurs
float findFirstUpCrossing(const std::vector<float>& x,
                          const std::vector<float>& y,
                          float thresh,
                          float undetected_val = -1.0f);

// @param thresh Threshold level to detect sustained upward crossing
// @param min_consecutive(min=1, max=50, step=1, strict_min=T) Minimum consecutive samples staying >= thresh to confirm crossing
// @param undetected_val Sentinel value returned when no reliable crossing occurs
float findFirstReliableUpCrossing(const std::vector<float>& x,
                                  const std::vector<float>& y,
                                  float thresh,
                                  int min_consecutive = 1,
                                  float undetected_val = -1.0f);

// @param thresh Threshold level to detect downward crossing
// @param undetected_val Sentinel value returned when no downward crossing occurs
float findFirstDownCrossing(const std::vector<float>& x,
                            const std::vector<float>& y,
                            float thresh,
                            float undetected_val = -1.0f);

} // namespace tools
} // namespace fia
