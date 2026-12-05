#include "fia/tools/geometry.hpp"

#include <algorithm>
#include <cmath>

namespace fia {
namespace tools {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;
} // namespace

Point2f patchToImage(Point2f p_patch,
                     Point2f center,
                     float angle_deg,
                     int patch_w,
                     int patch_h,
                     float src_step_x,
                     float src_step_y) {
    const float rad = angle_deg * kDegToRad;
    const float ca = std::cos(rad);
    const float sa = std::sin(rad);

    const float dx = (p_patch.x - 0.5f * static_cast<float>(patch_w - 1)) * src_step_x;
    const float dy = (p_patch.y - 0.5f * static_cast<float>(patch_h - 1)) * src_step_y;

    return {
        center.x + dx * ca - dy * sa,
        center.y + dx * sa + dy * ca
    };
}

Point2f imageToPatch(Point2f p_img,
                     Point2f center,
                     float angle_deg,
                     int patch_w,
                     int patch_h,
                     float src_step_x,
                     float src_step_y) {
    const float rad = angle_deg * kDegToRad;
    const float ca = std::cos(rad);
    const float sa = std::sin(rad);

    const float rx = p_img.x - center.x;
    const float ry = p_img.y - center.y;

    const float dx = (rx * ca + ry * sa) / (src_step_x != 0.0f ? src_step_x : 1.0f);
    const float dy = (-rx * sa + ry * ca) / (src_step_y != 0.0f ? src_step_y : 1.0f);

    return {
        dx + 0.5f * static_cast<float>(patch_w - 1),
        dy + 0.5f * static_cast<float>(patch_h - 1)
    };
}

OverlayPrimitive transformOverlayPatchToImage(const OverlayPrimitive& ov,
                                              Point2f center,
                                              float angle_deg,
                                              int patch_w,
                                              int patch_h,
                                              float src_step_x,
                                              float src_step_y) {
    OverlayPrimitive out = ov;
    auto xform = [&](float px, float py) {
        return patchToImage({px, py}, center, angle_deg, patch_w, patch_h, src_step_x, src_step_y);
    };

    if (ov.kind == OverlayPrimitive::Kind::Rect && ov.coords.size() == 4) {
        const float x = ov.coords[0];
        const float y = ov.coords[1];
        const float w = ov.coords[2];
        const float h = ov.coords[3];
        Point2f c0 = xform(x, y);
        Point2f c1 = xform(x + w, y);
        Point2f c2 = xform(x + w, y + h);
        Point2f c3 = xform(x, y + h);
        out.kind = OverlayPrimitive::Kind::Polygon;
        out.coords = {c0.x, c0.y, c1.x, c1.y, c2.x, c2.y, c3.x, c3.y};
        return out;
    }

    if (ov.kind == OverlayPrimitive::Kind::Circle && ov.coords.size() == 3) {
        Point2f c = xform(ov.coords[0], ov.coords[1]);
        float avg_scale = 0.5f * (std::abs(src_step_x) + std::abs(src_step_y));
        out.coords = {c.x, c.y, ov.coords[2] * avg_scale};
        return out;
    }

    // Line, Polygon, Point, Polyline, Text all store interleaved [x0, y0, x1, y1, ...]
    for (size_t i = 0; i + 1 < out.coords.size(); i += 2) {
        Point2f p = xform(out.coords[i], out.coords[i + 1]);
        out.coords[i] = p.x;
        out.coords[i + 1] = p.y;
    }
    return out;
}

namespace {

bool fitOLSXofY(const std::vector<Point2f>& pts, const std::vector<bool>& mask,
                float& slope, float& intercept, int& count) {
    double sy = 0.0, sx = 0.0, syy = 0.0, sxy = 0.0;
    count = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
        if (!mask[i]) continue;
        const double y = pts[i].y;
        const double x = pts[i].x;
        sy += y;
        sx += x;
        syy += y * y;
        sxy += x * y;
        ++count;
    }
    if (count < 2) return false;
    const double n = static_cast<double>(count);
    const double denom = n * syy - sy * sy;
    if (std::abs(denom) < 1e-12) return false;
    slope = static_cast<float>((n * sxy - sy * sx) / denom);
    intercept = static_cast<float>((sx - slope * sy) / n);
    return true;
}

} // namespace

LineFitResult fitRobustLineXofY(const std::vector<Point2f>& pts, float mad_thresh) {
    LineFitResult res;
    if (pts.size() < 2) return res;

    std::vector<bool> mask(pts.size(), true);
    float slope = 0.0f, intercept = 0.0f;
    int count = 0;
    if (!fitOLSXofY(pts, mask, slope, intercept, count)) return res;

    if (pts.size() >= 4 && mad_thresh > 0.0f) {
        std::vector<float> abs_res;
        abs_res.reserve(pts.size());
        for (const auto& p : pts) {
            abs_res.push_back(std::abs(p.x - (intercept + slope * p.y)));
        }
        std::vector<float> sorted = abs_res;
        const size_t mid = sorted.size() / 2;
        std::nth_element(sorted.begin(), sorted.begin() + static_cast<ptrdiff_t>(mid), sorted.end());
        const float med = sorted[mid];
        const float sigma = 1.4826f * med;
        if (sigma > 1e-6f) {
            const float cutoff = mad_thresh * sigma;
            int kept = 0;
            for (size_t i = 0; i < pts.size(); ++i) {
                mask[i] = (abs_res[i] <= cutoff);
                if (mask[i]) ++kept;
            }
            if (kept >= 2) {
                fitOLSXofY(pts, mask, slope, intercept, count);
            }
        }
    }

    res.valid = true;
    res.slope = slope;
    res.intercept = intercept;
    // If a vertical stripe shifts by +dx as y increases by +dy, the horizontal strip normal
    // rotated by -atan(dx/dy) in image coordinates (+x right, +y down).
    res.tilt_deg = -std::atan(slope) * kRadToDeg;
    res.inliers = count;
    return res;
}

std::vector<float> resampleLinear1D(const std::vector<float>& src, int target_len) {
    const int n = static_cast<int>(src.size());
    if (target_len <= 0 || n == 0) return {};
    if (n == target_len) return src;

    std::vector<float> dst(static_cast<size_t>(target_len));
    if (target_len == 1 || n == 1) {
        std::fill(dst.begin(), dst.end(), src[0]);
        return dst;
    }
    const double step = static_cast<double>(n - 1) / static_cast<double>(target_len - 1);
    for (int i = 0; i < target_len; ++i) {
        const double pos = i * step;
        const int idx0 = static_cast<int>(pos);
        const int idx1 = (idx0 + 1 < n) ? (idx0 + 1) : (n - 1);
        const float t = static_cast<float>(pos - idx0);
        dst[static_cast<size_t>(i)] = src[static_cast<size_t>(idx0)] * (1.0f - t) +
                                      src[static_cast<size_t>(idx1)] * t;
    }
    return dst;
}

} // namespace tools
} // namespace fia
