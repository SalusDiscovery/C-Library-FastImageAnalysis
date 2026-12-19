#pragma once

#include "fia/tools/types.hpp"

#include <vector>

namespace fia {
namespace tools {

// Double-precision Summed-Area Table (Integral Image) for exact O(1)/pixel box & stripe filtering.
class IntegralImage {
public:
    IntegralImage() = default;
    explicit IntegralImage(const ImageF32& img) { build(img); }

    void build(const ImageF32& img);

    bool empty() const { return width_ <= 0 || height_ <= 0; }
    int width() const { return width_; }
    int height() const { return height_; }

    // Sum over half-open rectangle [x0, x1) x [y0, y1), clamped safely to [0, width) x [0, height).
    double rectSum(int x0, int y0, int x1, int y1) const;

    // Mean over clamped half-open rectangle [x0, x1) x [y0, y1). Returns 0 if clamped area is 0.
    double rectMean(int x0, int y0, int x1, int y1) const;

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<double> sat_; // (width_ + 1) x (height_ + 1)
};

// O(1)/pixel box blur using IntegralImage.
// @param kernel_w(min=1, max=101, step=2, strict_min=T) Box filter width in pixels (rounded up to odd)
// @param kernel_h(min=1, max=101, step=2, strict_min=T) Box filter height in pixels (rounded up to odd)
ImageF32 boxFilter(const ImageF32& img, int kernel_w, int kernel_h);

// Exact O(1)/pixel 3-band vertical stripe matched filter (matches FlowAnalysisScripts::getStripeKernel).
// When dark_stripe=true, dark vertical stripes on a bright background yield positive peaks:
//   response(x, y) = 0.5 * (mean_left_wing + mean_right_wing) - mean_center
// Both stripe_width and stripe_height are rounded up to odd integers if even.
// @param stripe_width(min=1, max=201, step=2, strict_min=T) Expected center stripe width in pixels (and each flanking wing width)
// @param stripe_height(min=1, max=201, step=2, strict_min=T) Vertical averaging height in pixels along the stripe
// @param dark_stripe TRUE detects dark stripes on bright background (positive peaks); FALSE detects bright stripes on dark background
ImageF32 stripeMatchedFilter(const ImageF32& img,
                             int stripe_width,
                             int stripe_height,
                             bool dark_stripe = true);

// Separable 2-pass 2D Gaussian blur with edge-replication border padding.
// If sigma <= 0 and radius > 0, derives OpenCV-compatible sigma from ksize = 2*radius + 1.
// If radius <= 0 and sigma > 0, uses radius = ceil(3 * sigma).
// @param sigma_x(min=0, max=25, step=0.1, strict_min=T) Horizontal Gaussian standard deviation in pixels (0 derives from radius_x)
// @param sigma_y(min=-1, max=25, step=0.1, strict_min=T) Vertical Gaussian standard deviation in pixels (<0 copies sigma_x)
// @param radius_x(min=0, max=50, step=1, strict_min=T) Horizontal kernel half-width in pixels (0 auto-uses ceil(3 * sigma_x))
// @param radius_y(min=0, max=50, step=1, strict_min=T) Vertical kernel half-width in pixels (0 auto-uses ceil(3 * sigma_y))
ImageF32 gaussianBlur2D(const ImageF32& img,
                        float sigma_x,
                        float sigma_y = -1.0f,
                        int radius_x = 0,
                        int radius_y = 0);

// Fast O(1)/pixel 3-pass box approximation to a 2D Gaussian blur (Wells/Kovesi).
// Runtime is independent of sigma — ideal for large smoothing kernels in real-time video.
// @param sigma_x(min>0, max=50, step=0.25) Horizontal approximate Gaussian standard deviation in pixels
// @param sigma_y(min=-1, max=50, step=0.25, strict_min=T) Vertical approximate Gaussian standard deviation in pixels (<0 copies sigma_x)
ImageF32 fastGaussianBlur2D(const ImageF32& img,
                            float sigma_x,
                            float sigma_y = -1.0f);

struct Peak2D {
    int x = 0;
    int y = 0;
    float value = 0.0f;
};

// Find 2D local maxima separated by at least `min_spacing` pixels (Chebyshev / Euclidean NMS),
// with value >= min_value, excluding pixels within `border_margin` of image borders.
// Returned sorted in descending order of `value`.
// @param min_spacing(min=1, max=100, step=1, strict_min=T) Minimum pixel separation between accepted local maxima
// @param min_value Minimum pixel intensity required for a local maximum to be kept
// @param border_margin(min=0, max=100, step=1, strict_min=T) Width in pixels excluded along all four image borders
std::vector<Peak2D> findLocalMaxima2D(const ImageF32& img,
                                      int min_spacing,
                                      float min_value = 0.0f,
                                      int border_margin = 0);

// Compute global Otsu threshold over [min_val, max_val] with `bins` histogram buckets.
// @param min_val Lower intensity bound of the Otsu histogram
// @param max_val Upper intensity bound of the Otsu histogram
// @param bins(min=2, max=4096, step=16, strict_min=T) Number of histogram bins used to maximize between-class variance
float computeOtsuThreshold(const ImageF32& img,
                           float min_val = 0.0f,
                           float max_val = 255.0f,
                           int bins = 256);

struct RegionStats {
    bool valid = false;
    int area = 0;
    float centroid_x = 0.0f;      // Geometric centroid X (matches skimage regionprops)
    float centroid_y = 0.0f;      // Geometric centroid Y
    float weighted_cx = 0.0f;     // Intensity-weighted sub-pixel centroid X
    float weighted_cy = 0.0f;     // Intensity-weighted sub-pixel centroid Y
    Rect bbox;
    float angle_deg = 0.0f;       // Principal axis orientation in [-90, 90] deg (+x right, +y down)
    float major_length = 0.0f;    // Extent along principal axis (projected bounding length)
    float minor_length = 0.0f;    // Extent perpendicular to principal axis (projected width)
    float mean_value = 0.0f;
    float max_value = 0.0f;
};

// Fast single-seed BFS flood-fill starting at (seed_x, seed_y) over pixels >= threshold.
// Computes exact geometric centroid, intensity-weighted centroid, bbox, and 2nd-moment pose.
// @param seed_x Starting pixel x-coordinate for flood-fill
// @param seed_y Starting pixel y-coordinate for flood-fill
// @param threshold Minimum pixel intensity included in the connected region
// @param eight_connected TRUE uses 8-neighbor connectivity (including diagonals); FALSE uses 4-neighbor connectivity
RegionStats measureConnectedRegionBFS(const ImageF32& img,
                                      int seed_x,
                                      int seed_y,
                                      float threshold,
                                      bool eight_connected = true);

// Full-image connected-component segmentation over pixels >= threshold (or <= threshold if invert=true).
// Returns regions with area >= min_area, sorted descending by area.
// @param threshold Intensity cutoff separating foreground from background
// @param min_area(min=1, max=10000, step=10, strict_min=T) Minimum region area in pixels required to keep a component
// @param eight_connected TRUE uses 8-neighbor connectivity; FALSE uses 4-neighbor connectivity
// @param invert TRUE selects dark regions (<= threshold); FALSE selects bright regions (>= threshold)
std::vector<RegionStats> findConnectedRegions(const ImageF32& img,
                                              float threshold,
                                              int min_area = 10,
                                              bool eight_connected = true,
                                              bool invert = false);

struct RidgeCandidate {
    float x = 0.0f;
    float y = 0.0f;
    float sigma = 1.0f;
    float angle_deg = 0.0f; // Direction ACROSS the dark ridge (strip flow axis), in (-90, 90]
    float response = 0.0f;  // Scale-normalized anisotropic ridge strength
    float anisotropy = 0.0f;
};

// Multi-scale rotation-invariant 2D Hessian dark-ridge detector.
// Finds dark linear structures (e.g., LFA control/test lines, fiducial bars) at any orientation
// across multiple spatial scales `sigmas`. If `flank_brightness_img` is provided, candidates whose
// flanking pixels (at +/- 2.2*sigma along the normal) fall below `min_flank_brightness` are skipped.
// @param min_response(min=0, max=100, step=0.5, strict_min=T) Minimum scale-normalized Hessian ridge strength required
// @param max_candidates(min=1, max=500, step=1, strict_min=T) Maximum number of top-scoring ridge candidates to return
// @param min_flank_brightness Minimum brightness required on both flanks (+/- 2.2*sigma) when flank_brightness_img is supplied
std::vector<RidgeCandidate> detectDarkRidgesMultiScale(
    const ImageF32& img,
    const std::vector<float>& sigmas,
    float min_response = 6.0f,
    int max_candidates = 64,
    const ImageF32* flank_brightness_img = nullptr,
    float min_flank_brightness = 0.0f);

// Pre-computed isotropic 2D Gaussian-smoothed intensity & Scharr vector gradient field (Gx, Gy)
// on an optional sub-ROI of an image. Allows O(1) exact directional gradient evaluation along
// any boundary normal (G . N) or tangent (G x T) and reuse across multiple blobs/circles.
struct GradientField2D {
    int roi_x = 0;       // Origin offset in full source image coordinates
    int roi_y = 0;
    int width = 0;       // Dimensions of the stored ROI
    int height = 0;
    float sigma = 1.1f;  // Gaussian smoothing sigma used prior to differentiation
    ImageF32 gx;         // dI/dx (intensity per pixel)
    ImageF32 gy;         // dI/dy (intensity per pixel)
    ImageF32 smooth;     // Gaussian-smoothed intensity

    bool empty() const { return width <= 0 || height <= 0 || gx.empty() || gy.empty(); }
    bool covers(float x, float y, float margin = 0.0f) const;

    // Bilinearly sample 2D gradient vector (Gx, Gy) at full-image coordinates (x, y).
    Point2f sampleGrad(float x, float y) const;

    // Bilinearly sample Gaussian-smoothed intensity at full-image coordinates (x, y).
    float sampleSmooth(float x, float y) const;

    // Exact directional derivative along `unit_normal`: G(x, y) . N.
    float sampleNormalGrad(float x, float y, Point2f unit_normal) const;

    // Equivalent tangent cross form (for positive-area winding in image coords +y down):
    // G(x, y) x T = Gx * ty - Gy * tx == G . N_out.
    float sampleCrossTangent(float x, float y, Point2f unit_tangent) const;
};

// Compute isotropic 2D GradientField2D on `roi` (or full image if `roi.empty()`).
// Internally pads by ceil(3*sigma)+1 inside `img` so ROI borders have no smoothing artifacts.
// @param sigma(min>0, max=15, step=0.1) Isotropic Gaussian pre-smoothing sigma (px) applied before Scharr gradient differentiation
GradientField2D computeGradientField2D(const ImageF32& img,
                                       float sigma = 1.1f,
                                       Rect roi = {});

} // namespace tools
} // namespace fia
