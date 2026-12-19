#pragma once

#include "fia/tools/types.hpp"

#include <string>
#include <vector>

namespace fia {
namespace tools {

enum class RoiKind : uint8_t {
    Point = 0,
    Line = 1,
    Polyline = 2,
    Polygon = 3,
    Rect = 4,
    Circle = 5,
    Ellipse = 6
};

// Unified Vector ROI in (0, 0) upper-left (x, y) pixel coordinates (+x right, +y down).
struct Roi {
    int id = 0;
    RoiKind kind = RoiKind::Polygon;
    std::string label;
    std::string role;
    std::string color_hex = "#22c55e";
    bool dashed = false;

    // Parametric fields (used by Point, Rect, Circle, Ellipse)
    float x = 0.0f;         // Center X (Point/Circle/Ellipse) or top-left X (Rect)
    float y = 0.0f;         // Center Y (Point/Circle/Ellipse) or top-left Y (Rect)
    float width = 0.0f;     // Rect width
    float height = 0.0f;    // Rect height
    float rx = 0.0f;        // Circle radius or Ellipse semi-axis X
    float ry = 0.0f;        // Ellipse semi-axis Y
    float angle_deg = 0.0f; // Ellipse orientation in degrees (clockwise from +x)

    // Vertex list (used by Line [2 pts], Polyline, Polygon)
    std::vector<Point2f> points;
};

// Rasterize a single vector ROI onto a binary MaskU8 of size (width x height).
// @param width(min=1, max=8192, step=1, strict_min=T) Output mask width in pixels (or pass an image/dim)
// @param height(min=1, max=8192, step=1, strict_min=T) Output mask height in pixels
MaskU8 roiToMask(const Roi& roi, int width, int height);

// Rasterize a list of vector ROIs onto a LabelImageI32 (later ROIs overwrite earlier on overlap).
// Uses roi.id if > 0, else 1-based index in `rois`.
// @param width(min=1, max=8192, step=1, strict_min=T) Output label-image width in pixels (or pass an image/dim)
// @param height(min=1, max=8192, step=1, strict_min=T) Output label-image height in pixels
LabelImageI32 roisToLabels(const std::vector<Roi>& rois, int width, int height);

// Trace outer boundary contours of each label ID in `labels` as Polygon ROIs.
// @param simplify TRUE applies Douglas-Peucker contour simplification to reduce redundant collinear vertices
std::vector<Roi> labelsToRois(const LabelImageI32& labels, bool simplify = true);

// Configuration for region feature extraction.
struct RegionMeasureConfig {
    bool compute_shape = true;     // Compute area, perimeter, centroid, bbox, axes, circularity, solidity, extent
    bool compute_intensity = true; // Compute per-channel sum, mean, sd, var, min, max, skewness, kurtosis
    bool compute_quantiles = true; // Compute per-channel median, MAD, q05, q10, q25, q75, q90, q95
    bool compute_moments = true;   // Compute intensity-weighted centroid (weighted_cx, weighted_cy)
    int threads = 0; // @param(min=0, max=32, step=1, strict_min=T) 0 = auto (up to 4 threads when num_labels >= 64); 1 = single-threaded
};

// Per-region shape, intensity, quantile, and weighted-moment measurements.
struct RegionFeatureRow {
    int label_id = 0;

    // Shape features
    int area = 0;
    float perimeter = 0.0f;
    float centroid_x = 0.0f;
    float centroid_y = 0.0f;
    int bbox_x = 0;
    int bbox_y = 0;
    int bbox_w = 0;
    int bbox_h = 0;
    float major_axis = 0.0f;
    float minor_axis = 0.0f;
    float angle_deg = 0.0f;
    float eccentricity = 0.0f;
    float circularity = 0.0f;
    float solidity = 0.0f;
    float extent = 0.0f;
    float equiv_diameter = 0.0f;

    // Intensity features
    double sum = 0.0;
    float mean = 0.0f;
    float sd = 0.0f;
    float var = 0.0f;
    float min_val = 0.0f;
    float max_val = 0.0f;
    float median = 0.0f;
    float mad = 0.0f;
    float q05 = 0.0f;
    float q10 = 0.0f;
    float q25 = 0.0f;
    float q75 = 0.0f;
    float q90 = 0.0f;
    float q95 = 0.0f;
    float skewness = 0.0f;
    float kurtosis = 0.0f;

    // Intensity-weighted centroid
    float weighted_cx = 0.0f;
    float weighted_cy = 0.0f;
};

// Measure shape + intensity features for every foreground label in `labels` (sorted ascending by label_id).
// `img` may be empty if only shape features are requested (cfg.compute_intensity = false).
std::vector<RegionFeatureRow> measureRegions(const ImageF32& img,
                                             const LabelImageI32& labels,
                                             const RegionMeasureConfig& cfg = {});

// Convenience single-region measurement on a binary MaskU8 (label_id = 1).
RegionFeatureRow measureMaskRegion(const ImageF32& img,
                                   const MaskU8& mask,
                                   const RegionMeasureConfig& cfg = {});

// Convenience whole-image measurement (label_id = 1).
RegionFeatureRow measureWholeImage(const ImageF32& img,
                                   const RegionMeasureConfig& cfg = {});

// Extract raw float32 pixel values inside `label_id` (or all foreground labels > 0 when label_id <= 0).
// @param label_id Specific label ID to extract (0 extracts all foreground labels > 0)
std::vector<float> extractMaskedPixels(const ImageF32& img,
                                       const LabelImageI32& labels,
                                       int label_id = 0);

// Extract raw float32 pixel values where mask == 1.
std::vector<float> extractMaskPixels(const ImageF32& img, const MaskU8& mask);

// Fast per-label summary vectors (ordered matching sorted unique label_ids > 0).
struct LabelScalarRow {
    int label_id = 0;
    double value = 0.0;
};

std::vector<LabelScalarRow> computeRegionMean(const ImageF32& img, const LabelImageI32& labels);
std::vector<LabelScalarRow> computeRegionSum(const ImageF32& img, const LabelImageI32& labels);
std::vector<LabelScalarRow> computeRegionMedian(const ImageF32& img, const LabelImageI32& labels);

// Inclusive quantile range [lo, hi] in [0, 1] for trimmed / quantile-mean region features.
struct QuantileRange {
    float lo = 0.25f; // @param(min=0, max=1, step=0.05, strict=T) Lower quantile bound in [0, 1]
    float hi = 0.75f; // @param(min=0, max=1, step=0.05, strict=T) Upper quantile bound in [0, 1]
};

// Multi-threaded per-label quantile-range means (matches JEX StatisticsUtility.quantileMean).
// Returns [n_labels x ranges.size()] ordered identically to measureRegions() sorted ascending label_ids.
// If `labels` is empty, computes whole-image quantile means (1 row).
// @param threads(min=0, max=32, step=1, strict_min=T) Worker thread count (0 = auto; 1 = single-threaded)
std::vector<std::vector<float>> computeRegionQuantileMeans(
    const ImageF32& img,
    const LabelImageI32& labels,
    const std::vector<QuantileRange>& ranges,
    int threads = 0);

} // namespace tools
} // namespace fia
