#pragma once

#include "fia/tools/types.hpp"

#include <vector>

namespace fia {
namespace tools {

enum class StructElemShape : uint8_t {
    Disk = 0,
    Box = 1,
    Cross = 2
};

// ============================================================================
// Thresholding (ImageF32 -> MaskU8)
// ============================================================================

// @param thresh Intensity cutoff (pixels >= thresh become foreground unless invert = TRUE)
// @param invert TRUE selects pixels <= thresh as foreground; FALSE selects pixels >= thresh
MaskU8 thresholdMask(const ImageF32& img, float thresh, bool invert = false);

// @param lo Lower intensity bound of the pass-band (inclusive)
// @param hi Upper intensity bound of the pass-band (inclusive)
// @param invert TRUE selects pixels outside [lo, hi]; FALSE selects pixels inside [lo, hi]
MaskU8 thresholdBandMask(const ImageF32& img, float lo, float hi, bool invert = false);

// @param invert TRUE selects dark pixels (<= Otsu threshold); FALSE selects bright pixels (>= Otsu threshold)
// @param min_val Lower intensity bound of the Otsu histogram
// @param max_val Upper intensity bound of the Otsu histogram
// @param bins(min=2, max=4096, step=16, strict_min=T) Number of histogram bins used for Otsu threshold estimation
MaskU8 thresholdOtsuMask(const ImageF32& img,
                         bool invert = false,
                         float min_val = 0.0f,
                         float max_val = 255.0f,
                         int bins = 256);

// @param window_radius(min=1, max=100, step=1, strict_min=T) Local neighborhood radius in pixels for computing the background mean
// @param offset(min=-50, max=50, step=0.5) Constant bias subtracted from local mean (positive selects pixels brighter than mean + offset)
// @param gaussian TRUE weights local mean with a Gaussian kernel; FALSE uses a uniform box mean
// @param invert TRUE selects pixels darker than the local threshold; FALSE selects brighter pixels
MaskU8 adaptiveThresholdMask(const ImageF32& img,
                             int window_radius = 15,
                             float offset = 0.0f,
                             bool gaussian = false,
                             bool invert = false);

// @param low_thresh Weak threshold: connected pixels >= low_thresh are kept if linked to a strong pixel
// @param high_thresh Strong seed threshold: pixels >= high_thresh always seed foreground components
// @param eight_connected TRUE links weak-to-strong pixels via 8-neighbor connectivity; FALSE uses 4-neighbor
MaskU8 hysteresisThresholdMask(const ImageF32& img,
                               float low_thresh,
                               float high_thresh,
                               bool eight_connected = true);

// ============================================================================
// Binary Morphology & Mask Repair (MaskU8 -> MaskU8)
// ============================================================================

// @param radius(min=0, max=50, step=1, strict_min=T) Structuring element radius in pixels (0 returns unchanged copy)
// @param shape Structuring element geometry: disk (circular), box (square), or cross (4-connected)
MaskU8 erodeMask(const MaskU8& mask,
                 int radius = 1,
                 StructElemShape shape = StructElemShape::Disk);

// @param radius(min=0, max=50, step=1, strict_min=T) Structuring element radius in pixels (0 returns unchanged copy)
// @param shape Structuring element geometry: disk (circular), box (square), or cross (4-connected)
MaskU8 dilateMask(const MaskU8& mask,
                  int radius = 1,
                  StructElemShape shape = StructElemShape::Disk);

// @param radius(min=0, max=50, step=1, strict_min=T) Opening radius in pixels (erode then dilate; removes small bright speckles/bridges)
// @param shape Structuring element geometry: disk (circular), box (square), or cross (4-connected)
MaskU8 morphOpenMask(const MaskU8& mask,
                     int radius = 1,
                     StructElemShape shape = StructElemShape::Disk);

// @param radius(min=0, max=50, step=1, strict_min=T) Closing radius in pixels (dilate then erode; seals small gaps and narrow notches)
// @param shape Structuring element geometry: disk (circular), box (square), or cross (4-connected)
MaskU8 morphCloseMask(const MaskU8& mask,
                      int radius = 1,
                      StructElemShape shape = StructElemShape::Disk);

// @param radius(min=0, max=50, step=1, strict_min=T) Boundary ring half-width in pixels (dilate minus erode)
// @param shape Structuring element geometry: disk (circular), box (square), or cross (4-connected)
MaskU8 morphGradientMask(const MaskU8& mask,
                         int radius = 1,
                         StructElemShape shape = StructElemShape::Disk);

// @param radius(min=0, max=50, step=1, strict_min=T) Opening radius in pixels (keeps small protrusions/speckles removed by opening)
// @param shape Structuring element geometry: disk (circular), box (square), or cross (4-connected)
MaskU8 topHatMask(const MaskU8& mask,
                  int radius = 3,
                  StructElemShape shape = StructElemShape::Disk);

// @param radius(min=0, max=50, step=1, strict_min=T) Closing radius in pixels (keeps small holes/gaps filled by closing)
// @param shape Structuring element geometry: disk (circular), box (square), or cross (4-connected)
MaskU8 blackHatMask(const MaskU8& mask,
                    int radius = 3,
                    StructElemShape shape = StructElemShape::Disk);

MaskU8 fillHolesMask(const MaskU8& mask);

// @param eight_connected TRUE removes foreground components touching the border via 8-neighbor connectivity; FALSE uses 4-neighbor
MaskU8 clearBorderMask(const MaskU8& mask, bool eight_connected = true);

// @param min_area(min=0, max=10000, step=10, strict_min=T) Minimum component area in pixels required to keep an object
// @param eight_connected TRUE uses 8-neighbor connectivity; FALSE uses 4-neighbor connectivity
MaskU8 removeSmallObjectsMask(const MaskU8& mask,
                              int min_area = 20,
                              bool eight_connected = true);

// @param max_hole_area(min=0, max=10000, step=10, strict_min=T) Maximum interior background hole area in pixels to fill
MaskU8 removeSmallHolesMask(const MaskU8& mask, int max_hole_area = 20);

MaskU8 maskAnd(const MaskU8& a, const MaskU8& b);
MaskU8 maskOr(const MaskU8& a, const MaskU8& b);
MaskU8 maskXor(const MaskU8& a, const MaskU8& b);
MaskU8 maskSubtract(const MaskU8& a, const MaskU8& b);
MaskU8 maskNot(const MaskU8& mask);

// ============================================================================
// Exact 2D Euclidean Distance Transform & Watershed Segmentation
// ============================================================================

// Exact O(W * H) 2D Euclidean distance to nearest background pixel (Felzenszwalb-Huttenlocher).
ImageF32 distanceTransformMask(const MaskU8& mask);

// Exact 2D Euclidean distance to nearest pixel outside each pixel's own label (0 for background).
ImageF32 distanceTransformLabels(const LabelImageI32& labels);

// Distance-transform seeded Meyer watershed to split touching foreground objects.
// @param min_peak_distance(min=1, max=100, step=1, strict_min=T) Minimum pixel spacing between distance-transform seed peaks (larger merges nearby objects)
// @param min_peak_height(min=0, max=100, step=0.5, strict_min=T) Minimum Euclidean distance-to-edge (px) required for a peak to seed a watershed basin
// @param eight_connected TRUE floods via 8-neighbor connectivity; FALSE uses 4-neighbor connectivity
LabelImageI32 watershedDistanceLabels(const MaskU8& mask,
                                      int min_peak_distance = 5,
                                      float min_peak_height = 2.0f,
                                      bool eight_connected = true);

// General marker-seeded watershed within `mask` using optional `elevation` (higher = flooded earlier
// when invert_elevation=true, e.g. distance transform; lower = flooded earlier when false).
// @param invert_elevation TRUE floods high elevation values first (e.g. distance transform); FALSE floods low elevation values first
// @param eight_connected TRUE floods via 8-neighbor connectivity; FALSE uses 4-neighbor connectivity
LabelImageI32 watershedSeededLabels(const MaskU8& mask,
                                    const LabelImageI32& seeds,
                                    const ImageF32* elevation = nullptr,
                                    bool invert_elevation = true,
                                    bool eight_connected = true);

// ============================================================================
// Label Map Operations (MaskU8 <-> LabelImageI32)
// ============================================================================

// @param eight_connected TRUE uses 8-neighbor connectivity; FALSE uses 4-neighbor connectivity
// @param min_area(min=0, max=10000, step=10, strict_min=T) Minimum connected-component area in pixels required to assign a label
LabelImageI32 labelConnectedComponents(const MaskU8& mask,
                                       bool eight_connected = true,
                                       int min_area = 1);

// @param relabel TRUE renumbers surviving labels sequentially 1..K; FALSE preserves original label IDs
LabelImageI32 filterLabels(const LabelImageI32& labels,
                           const std::vector<int>& keep_ids,
                           bool relabel = false);

LabelImageI32 relabelSequential(const LabelImageI32& labels);

// Voronoi-style non-overlapping dilation of label IDs up to Euclidean `radius` pixels.
// @param radius(min=0, max=50, step=1, strict_min=T) Maximum non-overlapping Euclidean dilation radius in pixels
LabelImageI32 dilateLabels(const LabelImageI32& labels,
                           int radius = 1,
                           const MaskU8* restrict_mask = nullptr);

// Non-overlapping label dilation supporting Disk, Box, or Cross structuring elements.
// @param radius(min=0, max=50, step=1, strict_min=T) Maximum non-overlapping dilation radius in pixels
// @param shape Structuring element geometry: disk, box, or cross
LabelImageI32 dilateLabelsShape(const LabelImageI32& labels,
                                int radius = 1,
                                StructElemShape shape = StructElemShape::Disk,
                                const MaskU8* restrict_mask = nullptr);

// Per-label erosion (keeps label L iff every pixel in the structuring element has label L).
// @param radius(min=0, max=50, step=1, strict_min=T) Per-label erosion radius in pixels
// @param shape Structuring element geometry: disk, box, or cross
LabelImageI32 erodeLabels(const LabelImageI32& labels,
                          int radius = 1,
                          StructElemShape shape = StructElemShape::Disk);

// Per-label morphological opening (erode then Voronoi dilate within each original label).
// @param radius(min=0, max=50, step=1, strict_min=T) Per-label opening radius in pixels
// @param shape Structuring element geometry: disk, box, or cross
LabelImageI32 morphOpenLabels(const LabelImageI32& labels,
                              int radius = 1,
                              StructElemShape shape = StructElemShape::Disk);

// Per-label morphological closing (Voronoi dilate then per-label erode).
// @param radius(min=0, max=50, step=1, strict_min=T) Per-label closing radius in pixels
// @param shape Structuring element geometry: disk, box, or cross
LabelImageI32 morphCloseLabels(const LabelImageI32& labels,
                               int radius = 1,
                               StructElemShape shape = StructElemShape::Disk);

// Label-preserving morphological gradient (boundary ring keeping each label's ID).
// @param radius(min=0, max=50, step=1, strict_min=T) Boundary ring half-width in pixels
// @param shape Structuring element geometry: disk, box, or cross
LabelImageI32 morphGradientLabels(const LabelImageI32& labels,
                                  int radius = 1,
                                  StructElemShape shape = StructElemShape::Disk);

// Label-preserving top-hat (pixels removed by opening, retaining label IDs).
// @param radius(min=0, max=50, step=1, strict_min=T) Opening radius in pixels
// @param shape Structuring element geometry: disk, box, or cross
LabelImageI32 topHatLabels(const LabelImageI32& labels,
                           int radius = 3,
                           StructElemShape shape = StructElemShape::Disk);

// Label-preserving black-hat (pixels added by closing, retaining label IDs).
// @param radius(min=0, max=50, step=1, strict_min=T) Closing radius in pixels
// @param shape Structuring element geometry: disk, box, or cross
LabelImageI32 blackHatLabels(const LabelImageI32& labels,
                             int radius = 3,
                             StructElemShape shape = StructElemShape::Disk);

// Fill enclosed interior background holes with their enclosing label ID.
LabelImageI32 fillHolesLabels(const LabelImageI32& labels);

// Fill enclosed interior background holes of area <= max_hole_area with their enclosing label ID.
// @param max_hole_area(min=0, max=10000, step=10, strict_min=T) Maximum interior hole area in pixels to fill
LabelImageI32 removeSmallHolesLabels(const LabelImageI32& labels, int max_hole_area = 20);

// Remove all label IDs touching the image border.
LabelImageI32 clearBorderLabels(const LabelImageI32& labels);

// Remove all label IDs with pixel area < min_area.
// @param min_area(min=0, max=10000, step=10, strict_min=T) Minimum object area in pixels required to keep a label
LabelImageI32 removeSmallObjectsLabels(const LabelImageI32& labels, int min_area = 20);

// Label-preserving boolean operations (clip / combine / symmetric diff / subtract).
LabelImageI32 labelsAndMask(const LabelImageI32& labels, const MaskU8& mask);
LabelImageI32 labelsSubtractMask(const LabelImageI32& labels, const MaskU8& mask);
LabelImageI32 labelsOrLabels(const LabelImageI32& a, const LabelImageI32& b);
LabelImageI32 labelsXorLabels(const LabelImageI32& a, const LabelImageI32& b);

// Convert a LabelImageI32 to a MaskU8 (label_id <= 0 selects all foreground labels > 0).
// @param label_id(min=0, max=1000, step=1, strict_min=T) Specific label ID to isolate (0 selects all foreground labels > 0)
MaskU8 labelsToMask(const LabelImageI32& labels, int label_id = 0);

// ============================================================================
// Grayscale Morphology (ImageF32 -> ImageF32, strictly affine exposure-invariant)
// ============================================================================

// Grayscale morphological erosion (local minimum over structuring element; edge-clamped).
// @param radius(name="Erode Radius (px)", min=0, max=50, step=1, strict_min=T) Structuring element radius in pixels for local minimum filtering (0 returns unchanged copy)
// @param shape(name="Structuring Element") Structuring element geometry: disk (circular), box (square), or cross (4-connected)
ImageF32 grayErode(const ImageF32& img,
                   int radius = 1,
                   StructElemShape shape = StructElemShape::Disk);

// Grayscale morphological dilation (local maximum over structuring element; edge-clamped).
// @param radius(name="Dilate Radius (px)", min=0, max=50, step=1, strict_min=T) Structuring element radius in pixels for local maximum filtering (0 returns unchanged copy)
// @param shape(name="Structuring Element") Structuring element geometry: disk (circular), box (square), or cross (4-connected)
ImageF32 grayDilate(const ImageF32& img,
                    int radius = 1,
                    StructElemShape shape = StructElemShape::Disk);

// Grayscale morphological opening (erode then dilate; removes bright thin lines/specks up to ~2*radius wide while preserving dark-to-bright edges and convex dark corners).
// @param radius(name="Open Radius (px)", min=0, max=50, step=1, strict_min=T) Opening radius in pixels (removes bright thin dust/fiber lines up to 2*radius wide while keeping dark bead boundaries sharp; 0 = disabled)
// @param shape(name="Structuring Element") Structuring element geometry: disk (circular), box (square), or cross (4-connected)
ImageF32 grayOpen(const ImageF32& img,
                  int radius = 1,
                  StructElemShape shape = StructElemShape::Disk);

// Grayscale morphological closing (dilate then erode; fills dark thin cracks/pits up to ~2*radius wide while preserving bright-to-dark edges).
// @param radius(name="Close Radius (px)", min=0, max=50, step=1, strict_min=T) Closing radius in pixels (fills thin dark cracks/pits up to 2*radius wide without expanding dark borders; 0 = disabled)
// @param shape(name="Structuring Element") Structuring element geometry: disk (circular), box (square), or cross (4-connected)
ImageF32 grayClose(const ImageF32& img,
                   int radius = 1,
                   StructElemShape shape = StructElemShape::Disk);

// Grayscale white top-hat (img - grayOpen(img); isolates bright thin lines, fibers, and specks smaller than 2*radius).
// @param radius(name="Top-Hat Radius (px)", min=0, max=50, step=1, strict_min=T) Opening radius in pixels defining the maximum feature half-width isolated in the white top-hat residual
// @param shape(name="Structuring Element") Structuring element geometry: disk (circular), box (square), or cross (4-connected)
ImageF32 grayTopHat(const ImageF32& img,
                    int radius = 3,
                    StructElemShape shape = StructElemShape::Disk);

// Grayscale black-hat (grayClose(img) - img; isolates dark thin cracks and pits smaller than 2*radius).
// @param radius(name="Black-Hat Radius (px)", min=0, max=50, step=1, strict_min=T) Closing radius in pixels defining the maximum dark crack/pit half-width isolated in the black-hat residual
// @param shape(name="Structuring Element") Structuring element geometry: disk (circular), box (square), or cross (4-connected)
ImageF32 grayBlackHat(const ImageF32& img,
                      int radius = 3,
                      StructElemShape shape = StructElemShape::Disk);

} // namespace tools
} // namespace fia
