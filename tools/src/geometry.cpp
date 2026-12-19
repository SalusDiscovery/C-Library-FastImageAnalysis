#include "fia/tools/geometry.hpp"
#include "fia/tools/param_checks_autogen.hpp"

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

namespace {

bool solveLinear8x8(std::vector<std::vector<double>> A,
                    std::vector<double> b,
                    std::vector<double>& x) {
    const size_t n = A.size();
    x.assign(n, 0.0);
    for (size_t col = 0; col < n; ++col) {
        size_t piv = col;
        double max_a = std::abs(A[col][col]);
        for (size_t r = col + 1; r < n; ++r) {
            const double v = std::abs(A[r][col]);
            if (v > max_a) {
                max_a = v;
                piv = r;
            }
        }
        if (max_a < 1e-12) return false;
        if (piv != col) {
            std::swap(A[piv], A[col]);
            std::swap(b[piv], b[col]);
        }
        const double diag = A[col][col];
        for (size_t c = col; c < n; ++c) A[col][c] /= diag;
        b[col] /= diag;
        for (size_t r = 0; r < n; ++r) {
            if (r == col) continue;
            const double f = A[r][col];
            if (std::abs(f) < 1e-15) continue;
            for (size_t c = col; c < n; ++c) A[r][c] -= f * A[col][c];
            b[r] -= f * b[col];
        }
    }
    x = std::move(b);
    return true;
}

} // namespace

bool Homography3x3::solveFrom4Points(const std::array<Point2f, 4>& src,
                                     const std::array<Point2f, 4>& dst) {
    valid = false;
    std::vector<std::vector<double>> A(8, std::vector<double>(8, 0.0));
    std::vector<double> rhs(8, 0.0);
    for (size_t i = 0; i < 4; ++i) {
        const double x = static_cast<double>(src[i].x);
        const double y = static_cast<double>(src[i].y);
        const double u = static_cast<double>(dst[i].x);
        const double v = static_cast<double>(dst[i].y);
        const size_t r0 = 2 * i;
        const size_t r1 = 2 * i + 1;
        A[r0] = {x, y, 1.0, 0.0, 0.0, 0.0, -u * x, -u * y};
        rhs[r0] = u;
        A[r1] = {0.0, 0.0, 0.0, x, y, 1.0, -v * x, -v * y};
        rhs[r1] = v;
    }
    std::vector<double> sol;
    if (!solveLinear8x8(A, rhs, sol)) return false;
    for (size_t i = 0; i < 8; ++i) h[i] = sol[i];
    h[8] = 1.0;
    valid = true;
    return true;
}

Point2f Homography3x3::map(Point2f p) const {
    const double x = static_cast<double>(p.x);
    const double y = static_cast<double>(p.y);
    const double w = h[6] * x + h[7] * y + h[8];
    if (std::abs(w) < 1e-12) return {0.0f, 0.0f};
    return {
        static_cast<float>((h[0] * x + h[1] * y + h[2]) / w),
        static_cast<float>((h[3] * x + h[4] * y + h[5]) / w)
    };
}

Homography3x3 Homography3x3::fromRectToQuad(const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                            float rect_w,
                                            float rect_h) {
    Homography3x3 H;
    const auto& tl = quad_tl_tr_bl_br[0];
    const auto& tr = quad_tl_tr_bl_br[1];
    const auto& bl = quad_tl_tr_bl_br[2];
    const auto& br = quad_tl_tr_bl_br[3];
    if (rect_w <= 0.0f) {
        const float w_top = std::hypot(tr.x - tl.x, tr.y - tl.y);
        const float w_bot = std::hypot(br.x - bl.x, br.y - bl.y);
        rect_w = 0.5f * (w_top + w_bot);
    }
    if (rect_h <= 0.0f) {
        const float h_lft = std::hypot(bl.x - tl.x, bl.y - tl.y);
        const float h_rgt = std::hypot(br.x - tr.x, br.y - tr.y);
        rect_h = 0.5f * (h_lft + h_rgt);
    }
    if (rect_w < 1e-3f || rect_h < 1e-3f) return H;
    const float hw = 0.5f * rect_w;
    const float hh = 0.5f * rect_h;
    const std::array<Point2f, 4> rect_pts = {{
        {-hw, -hh}, {+hw, -hh}, {-hw, +hh}, {+hw, +hh}
    }};
    H.solveFrom4Points(rect_pts, quad_tl_tr_bl_br);
    return H;
}

Homography3x3 Homography3x3::fromOutputToQuad(const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                              int out_w,
                                              int out_h) {
    Homography3x3 H;
    const auto& tl = quad_tl_tr_bl_br[0];
    const auto& tr = quad_tl_tr_bl_br[1];
    const auto& bl = quad_tl_tr_bl_br[2];
    const auto& br = quad_tl_tr_bl_br[3];
    if (out_w <= 0) {
        const float w_top = std::hypot(tr.x - tl.x, tr.y - tl.y);
        const float w_bot = std::hypot(br.x - bl.x, br.y - bl.y);
        out_w = std::max(2, static_cast<int>(std::lround(0.5f * (w_top + w_bot))));
    }
    if (out_h <= 0) {
        const float h_lft = std::hypot(bl.x - tl.x, bl.y - tl.y);
        const float h_rgt = std::hypot(br.x - tr.x, br.y - tr.y);
        out_h = std::max(2, static_cast<int>(std::lround(0.5f * (h_lft + h_rgt))));
    }
    const float max_x = static_cast<float>(std::max(1, out_w - 1));
    const float max_y = static_cast<float>(std::max(1, out_h - 1));
    const std::array<Point2f, 4> out_pts = {{
        {0.0f, 0.0f}, {max_x, 0.0f}, {0.0f, max_y}, {max_x, max_y}
    }};
    H.solveFrom4Points(out_pts, quad_tl_tr_bl_br);
    return H;
}

ImageF32 warpImageHomography(const ImageF32& src,
                             const Homography3x3& dst_to_src,
                             int out_w,
                             int out_h,
                             float fill_value) {
    if (src.empty() || !dst_to_src.valid || !validate_warpImageHomography(out_w, out_h)) return {};
    ImageF32 out(out_w, out_h, fill_value);
    const float max_sx = static_cast<float>(src.width - 1);
    const float max_sy = static_cast<float>(src.height - 1);
    for (int y = 0; y < out_h; ++y) {
        float* row = out.row(y);
        const float fy_out = static_cast<float>(y);
        for (int x = 0; x < out_w; ++x) {
            const Point2f ip = dst_to_src.map({static_cast<float>(x), fy_out});
            if (ip.x < 0.0f || ip.y < 0.0f || ip.x > max_sx || ip.y > max_sy) {
                row[x] = fill_value;
                continue;
            }
            const int x0 = static_cast<int>(std::floor(ip.x));
            const int y0 = static_cast<int>(std::floor(ip.y));
            const int x1 = std::min(x0 + 1, src.width - 1);
            const int y1 = std::min(y0 + 1, src.height - 1);
            const float ax = ip.x - static_cast<float>(x0);
            const float ay = ip.y - static_cast<float>(y0);
            const float v00 = src.at(x0, y0);
            const float v10 = src.at(x1, y0);
            const float v01 = src.at(x0, y1);
            const float v11 = src.at(x1, y1);
            row[x] = (1.0f - ax) * (1.0f - ay) * v00 + ax * (1.0f - ay) * v10 +
                     (1.0f - ax) * ay * v01 + ax * ay * v11;
        }
    }
    return out;
}

MaskU8 warpMaskHomography(const MaskU8& src,
                          const Homography3x3& dst_to_src,
                          int out_w,
                          int out_h) {
    if (src.empty() || !dst_to_src.valid || !validate_warpMaskHomography(out_w, out_h)) return {};
    MaskU8 out(out_w, out_h, 0);
    for (int y = 0; y < out_h; ++y) {
        uint8_t* row = out.row(y);
        const float fy_out = static_cast<float>(y);
        for (int x = 0; x < out_w; ++x) {
            const Point2f ip = dst_to_src.map({static_cast<float>(x), fy_out});
            const int sx = static_cast<int>(std::lround(ip.x));
            const int sy = static_cast<int>(std::lround(ip.y));
            if (sx >= 0 && sx < src.width && sy >= 0 && sy < src.height) {
                row[x] = src.at(sx, sy) ? 1 : 0;
            }
        }
    }
    return out;
}

LabelImageI32 warpLabelsHomography(const LabelImageI32& src,
                                   const Homography3x3& dst_to_src,
                                   int out_w,
                                   int out_h) {
    if (src.empty() || !dst_to_src.valid || !validate_warpLabelsHomography(out_w, out_h)) return {};
    LabelImageI32 out(out_w, out_h, 0);
    int32_t max_lbl = 0;
    for (int y = 0; y < out_h; ++y) {
        int32_t* row = out.row(y);
        const float fy_out = static_cast<float>(y);
        for (int x = 0; x < out_w; ++x) {
            const Point2f ip = dst_to_src.map({static_cast<float>(x), fy_out});
            const int sx = static_cast<int>(std::lround(ip.x));
            const int sy = static_cast<int>(std::lround(ip.y));
            if (sx >= 0 && sx < src.width && sy >= 0 && sy < src.height) {
                const int32_t v = src.at(sx, sy);
                row[x] = v;
                if (v > max_lbl) max_lbl = v;
            }
        }
    }
    out.num_labels = max_lbl;
    return out;
}

ImageF32 sampleRectifiedQuad(const ImageF32& src,
                             const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                             int out_w,
                             int out_h) {
    if (src.empty() || !validate_sampleRectifiedQuad(out_w, out_h)) return {};
    const Homography3x3 H = Homography3x3::fromOutputToQuad(quad_tl_tr_bl_br, out_w, out_h);
    return warpImageHomography(src, H, out_w, out_h, 0.0f);
}

} // namespace tools
} // namespace fia
