#pragma once

#include "fia/tools/result.hpp"
#include "fia/tools/types.hpp"

#include <array>
#include <vector>

namespace fia {
namespace tools {

// 3x3 Projective Homography solved via 4-point DLT.
struct Homography3x3 {
    bool valid = false;
    double h[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};

    bool solveFrom4Points(const std::array<Point2f, 4>& src,
                          const std::array<Point2f, 4>& dst);
    Point2f map(Point2f p) const;

    // Build rectified-space -> raw-image homography from 4 raw-image corners [TL, TR, BL, BR]
    // defining a centered ideal rectangle [-rect_w/2, +rect_w/2] x [-rect_h/2, +rect_h/2].
    // When rect_w <= 0 or rect_h <= 0, automatically uses mean opposing pixel edge lengths of the quad.
    static Homography3x3 fromRectToQuad(const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                        float rect_w = 0.0f,
                                        float rect_h = 0.0f);

    // Build output-image -> raw-image homography mapping output pixel coordinates
    // [0, out_w-1] x [0, out_h-1] (0,0 upper-left) to raw-image corners [TL, TR, BL, BR].
    // When out_w <= 0 or out_h <= 0, automatically uses mean opposing pixel edge lengths of the quad.
    static Homography3x3 fromOutputToQuad(const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                          int out_w = 0,
                                          int out_h = 0);
};

// Bilinearly warp a single-channel float image using an output-to-source Homography3x3
// (for each output pixel (x, y) in [0..out_w-1] x [0..out_h-1], samples src at dst_to_src.map(x, y)).
// @param out_w(min=1, max=4096, step=1, strict_min=T) Output warped image width in pixels
// @param out_h(min=1, max=4096, step=1, strict_min=T) Output warped image height in pixels
// @param fill_value Constant fill intensity for warped pixels landing outside source bounds
ImageF32 warpImageHomography(const ImageF32& src,
                             const Homography3x3& dst_to_src,
                             int out_w,
                             int out_h,
                             float fill_value = 0.0f);

// Nearest-neighbor warp of a binary MaskU8 using an output-to-source Homography3x3.
// @param out_w(min=1, max=4096, step=1, strict_min=T) Output warped mask width in pixels
// @param out_h(min=1, max=4096, step=1, strict_min=T) Output warped mask height in pixels
MaskU8 warpMaskHomography(const MaskU8& src,
                          const Homography3x3& dst_to_src,
                          int out_w,
                          int out_h);

// Nearest-neighbor warp of an integer LabelImageI32 using an output-to-source Homography3x3.
// @param out_w(min=1, max=4096, step=1, strict_min=T) Output warped label-image width in pixels
// @param out_h(min=1, max=4096, step=1, strict_min=T) Output warped label-image height in pixels
LabelImageI32 warpLabelsHomography(const LabelImageI32& src,
                                   const Homography3x3& dst_to_src,
                                   int out_w,
                                   int out_h);

// Bilinearly warp a 4-corner perspective quad [TL, TR, BL, BR] from `src` into an orthographic
// rectified crop of dimensions (out_w x out_h).
// @param out_w(min=1, max=4096, step=1, strict_min=T) Output rectified crop width in pixels
// @param out_h(min=1, max=4096, step=1, strict_min=T) Output rectified crop height in pixels
ImageF32 sampleRectifiedQuad(const ImageF32& src,
                             const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                             int out_w,
                             int out_h);

// Transform a point in canonical oriented patch coordinates (0..patch_w-1, 0..patch_h-1)
// back to oriented source image pixel coordinates.
// @param angle_deg Patch rotation angle in degrees (clockwise from +x)
// @param patch_w Patch width in pixels
// @param patch_h Patch height in pixels
// @param src_step_x Source pixels per patch column
// @param src_step_y Source pixels per patch row
Point2f patchToImage(Point2f p_patch,
                     Point2f center,
                     float angle_deg,
                     int patch_w,
                     int patch_h,
                     float src_step_x = 1.0f,
                     float src_step_y = 1.0f);

// Inverse transform: source image pixel coordinates -> canonical oriented patch coordinates.
// @param angle_deg Patch rotation angle in degrees (clockwise from +x)
// @param patch_w Patch width in pixels
// @param patch_h Patch height in pixels
// @param src_step_x Source pixels per patch column
// @param src_step_y Source pixels per patch row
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
// @param mad_thresh(min>0, max=10, step=0.1) Outlier rejection cutoff in MAD units from the initial OLS line
LineFitResult fitRobustLineXofY(const std::vector<Point2f>& pts, float mad_thresh = 2.5f);

// Linearly resample a 1D float vector to `target_len` points.
// @param target_len(min=2, max=4096, step=1, strict_min=T) Desired number of output samples
std::vector<float> resampleLinear1D(const std::vector<float>& src, int target_len);

} // namespace tools
} // namespace fia
