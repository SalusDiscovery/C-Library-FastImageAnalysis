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

MaskU8 thresholdMask(const ImageF32& img, float thresh, bool invert = false);

MaskU8 thresholdBandMask(const ImageF32& img, float lo, float hi, bool invert = false);

MaskU8 thresholdOtsuMask(const ImageF32& img,
                         bool invert = false,
                         float min_val = 0.0f,
                         float max_val = 255.0f,
                         int bins = 256);

MaskU8 adaptiveThresholdMask(const ImageF32& img,
                             int window_radius = 15,
                             float offset = 0.0f,
                             bool gaussian = false,
                             bool invert = false);

MaskU8 hysteresisThresholdMask(const ImageF32& img,
                               float low_thresh,
                               float high_thresh,
                               bool eight_connected = true);

// ============================================================================
// Binary Morphology & Mask Repair (MaskU8 -> MaskU8)
// ============================================================================

MaskU8 erodeMask(const MaskU8& mask,
                 int radius = 1,
                 StructElemShape shape = StructElemShape::Disk);

MaskU8 dilateMask(const MaskU8& mask,
                  int radius = 1,
                  StructElemShape shape = StructElemShape::Disk);

MaskU8 morphOpenMask(const MaskU8& mask,
                     int radius = 1,
                     StructElemShape shape = StructElemShape::Disk);

MaskU8 morphCloseMask(const MaskU8& mask,
                      int radius = 1,
                      StructElemShape shape = StructElemShape::Disk);

MaskU8 morphGradientMask(const MaskU8& mask,
                         int radius = 1,
                         StructElemShape shape = StructElemShape::Disk);

MaskU8 topHatMask(const MaskU8& mask,
                  int radius = 3,
                  StructElemShape shape = StructElemShape::Disk);

MaskU8 blackHatMask(const MaskU8& mask,
                    int radius = 3,
                    StructElemShape shape = StructElemShape::Disk);

MaskU8 fillHolesMask(const MaskU8& mask);

MaskU8 clearBorderMask(const MaskU8& mask, bool eight_connected = true);

MaskU8 removeSmallObjectsMask(const MaskU8& mask,
                              int min_area = 20,
                              bool eight_connected = true);

MaskU8 removeSmallHolesMask(const MaskU8& mask, int max_hole_area = 20);

MaskU8 maskAnd(const MaskU8& a, const MaskU8& b);
MaskU8 maskOr(const MaskU8& a, const MaskU8& b);
MaskU8 maskXor(const MaskU8& a, const MaskU8& b);
MaskU8 maskNot(const MaskU8& mask);

// ============================================================================
// Exact 2D Euclidean Distance Transform & Watershed Segmentation
// ============================================================================

// Exact O(W * H) 2D Euclidean distance to nearest background pixel (Felzenszwalb-Huttenlocher).
ImageF32 distanceTransformMask(const MaskU8& mask);

// Distance-transform seeded Meyer watershed to split touching foreground objects.
LabelImageI32 watershedDistanceLabels(const MaskU8& mask,
                                      int min_peak_distance = 5,
                                      float min_peak_height = 2.0f,
                                      bool eight_connected = true);

// General marker-seeded watershed within `mask` using optional `elevation` (higher = flooded earlier
// when invert_elevation=true, e.g. distance transform; lower = flooded earlier when false).
LabelImageI32 watershedSeededLabels(const MaskU8& mask,
                                    const LabelImageI32& seeds,
                                    const ImageF32* elevation = nullptr,
                                    bool invert_elevation = true,
                                    bool eight_connected = true);

// ============================================================================
// Label Map Operations (MaskU8 <-> LabelImageI32)
// ============================================================================

LabelImageI32 labelConnectedComponents(const MaskU8& mask,
                                       bool eight_connected = true,
                                       int min_area = 1);

LabelImageI32 filterLabels(const LabelImageI32& labels,
                           const std::vector<int>& keep_ids,
                           bool relabel = false);

LabelImageI32 relabelSequential(const LabelImageI32& labels);

// Voronoi-style non-overlapping dilation of label IDs up to Euclidean `radius` pixels.
LabelImageI32 dilateLabels(const LabelImageI32& labels,
                           int radius = 1,
                           const MaskU8* restrict_mask = nullptr);

// Convert a LabelImageI32 to a MaskU8 (label_id <= 0 selects all foreground labels > 0).
MaskU8 labelsToMask(const LabelImageI32& labels, int label_id = 0);

} // namespace tools
} // namespace fia
