#pragma once

#include "fia/tools/result.hpp"
#include "fia/tools/types.hpp"

#include <vector>

namespace fia {
namespace tools {

// Transform a point in canonical oriented patch coordinates (0..patch_w-1, 0..patch_h-1)
// back to oriented source image pixel coordinates.
Point2f patchToImage(Point2f p_patch,
                     Point2f center,
                     float angle_deg,
                     int patch_w,
                     int patch_h,
                     float src_step_x = 1.0f,
                     float src_step_y = 1.0f);

// Inverse transform: source image pixel coordinates -> canonical oriented patch coordinates.
Point2f imageToPatch(Point2f p_img,
                     Point2f center,
                     float angle_deg,
                     int patch_w,
                     int patch_h,
                     float src_step_x = 1.0f,
                     float src_step_y = 1.0f);

// Transform an OverlayPrimitive from canonical patch coordinates into sensor pixel space.
// Note: Rect primitives automatically become 4-corner Polygons when angle_deg != 0.
OverlayPrimitive transformOverlayPatchToImage(const OverlayPrimitive& ov,
                                              Point2f center,
                                              float angle_deg,
                                              int patch_w,
                                              int patch_h,
                                              float src_step_x = 1.0f,
                                              float src_step_y = 1.0f);

struct LineFitResult {
    bool valid = false;
    float slope = 0.0f;      // dx / dy
    float intercept = 0.0f;  // x at y = 0
    float tilt_deg = 0.0f;   // atan(dx/dy) in degrees (clockwise tilt of a vertical stripe)
    int inliers = 0;
};

// Robustly fit x(y) = intercept + slope * y using ordinary least squares followed by
// MAD-based outlier rejection and refit. Ideal for multi-band sub-degree stripe tilt refinement.
LineFitResult fitRobustLineXofY(const std::vector<Point2f>& pts, float mad_thresh = 2.5f);

// Linearly resample a 1D float vector to `target_len` points.
std::vector<float> resampleLinear1D(const std::vector<float>& src, int target_len);

} // namespace tools
} // namespace fia
