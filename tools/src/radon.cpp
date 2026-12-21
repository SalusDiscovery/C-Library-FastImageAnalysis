#include "fia/tools/radon.hpp"

#include "fia/tools/filter.hpp"
#include "fia/tools/symmetry.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <string>
#include <vector>

namespace fia {
namespace tools {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kDegToRad = kPi / 180.0;

inline double wrapAngleDeg(double deg, double period) {
    double r = std::fmod(deg, period);
    if (r < 0.0) r += period;
    return r;
}

inline double signedAngleDiffDeg(double a, double b, double period) {
    double d = std::fmod(a - b, period);
    if (d > 0.5 * period) d -= period;
    if (d < -0.5 * period) d += period;
    return d;
}

inline float sampleBilinear(const ImageF32& img, float fx, float fy, bool& ok) {
    const int w = img.width;
    const int h = img.height;
    if (fx < 0.0f || fy < 0.0f || fx > static_cast<float>(w - 1) || fy > static_cast<float>(h - 1)) {
        ok = false;
        return 0.0f;
    }
    ok = true;
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const int x1 = std::min(x0 + 1, w - 1);
    const int y1 = std::min(y0 + 1, h - 1);
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);
    const float* r0 = img.row(y0);
    const float* r1 = img.row(y1);
    const float top = r0[x0] + tx * (r0[x1] - r0[x0]);
    const float bot = r1[x0] + tx * (r1[x1] - r1[x0]);
    return top + ty * (bot - top);
}

inline float reduceSamples(std::vector<float>& vals, RadonReduction mode) {
    if (vals.empty()) return 0.0f;
    const size_t n = vals.size();
    switch (mode) {
        case RadonReduction::Sum: {
            double s = 0.0;
            for (float v : vals) s += static_cast<double>(v);
            return static_cast<float>(s);
        }
        case RadonReduction::Mean: {
            double s = 0.0;
            for (float v : vals) s += static_cast<double>(v);
            return static_cast<float>(s / static_cast<double>(n));
        }
        case RadonReduction::Median: {
            const size_t mid = n / 2;
            std::nth_element(vals.begin(), vals.begin() + static_cast<ptrdiff_t>(mid), vals.end());
            float m = vals[mid];
            if ((n % 2) == 0) {
                const float lo = *std::max_element(vals.begin(), vals.begin() + static_cast<ptrdiff_t>(mid));
                m = 0.5f * (m + lo);
            }
            return m;
        }
        case RadonReduction::TrimmedMean: {
            if (n < 5) {
                double s = 0.0;
                for (float v : vals) s += static_cast<double>(v);
                return static_cast<float>(s / static_cast<double>(n));
            }
            std::sort(vals.begin(), vals.end());
            const size_t trim = std::max<size_t>(1, n / 10);
            const size_t i0 = trim;
            const size_t i1 = (n > 2 * trim) ? (n - trim) : n;
            double s = 0.0;
            for (size_t i = i0; i < i1; ++i) s += static_cast<double>(vals[i]);
            return static_cast<float>(s / static_cast<double>(i1 - i0));
        }
    }
    return 0.0f;
}

float medianOfVector(std::vector<float> v) {
    if (v.empty()) return 0.0f;
    const size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + static_cast<ptrdiff_t>(mid), v.end());
    float m = v[mid];
    if ((v.size() % 2) == 0) {
        const float lo = *std::max_element(v.begin(), v.begin() + static_cast<ptrdiff_t>(mid));
        m = 0.5f * (m + lo);
    }
    return m;
}

// Compute valid line-parameter intervals along s for a line at perpendicular offset rho
// inside the annulus [r_min, r_max]: r_min^2 <= s^2 + rho^2 <= r_max^2.
void buildAnnularLineS(float rho, float r_min, float r_max, float step_s,
                       std::vector<float>& out_s) {
    out_s.clear();
    const float abs_rho = std::abs(rho);
    if (abs_rho >= r_max) return;
    const float s_max = std::sqrt(std::max(0.0f, r_max * r_max - rho * rho));
    if (r_min <= 0.0f || abs_rho >= r_min) {
        for (float s = -s_max; s <= s_max + 1e-4f; s += step_s) {
            out_s.push_back(s);
        }
    } else {
        const float s_min = std::sqrt(std::max(0.0f, r_min * r_min - rho * rho));
        for (float s = -s_max; s <= -s_min + 1e-4f; s += step_s) {
            out_s.push_back(s);
        }
        for (float s = s_min; s <= s_max + 1e-4f; s += step_s) {
            out_s.push_back(s);
        }
    }
}

// Build evenly spaced grid of angles/rhos.
std::vector<float> buildGrid(float start, float end, float step, bool exclusive_end) {
    std::vector<float> out;
    if (step <= 0.0f || end < start) return out;
    const int max_steps = 100000;
    for (int i = 0; i < max_steps; ++i) {
        const float v = start + static_cast<float>(i) * step;
        if (exclusive_end) {
            if (v >= end - 1e-4f * step) break;
        } else {
            if (v > end + 1e-4f * step) break;
        }
        out.push_back(v);
    }
    return out;
}

// Sample a single line (angle_rad, rho) in the annulus [r_in, r_out] on both wall_evidence and optional GradientField2D.
void sampleLineBoth(const ImageF32& wall_img,
                    const GradientField2D* grad_field,
                    Point2f center,
                    float angle_rad,
                    float rho,
                    float r_in,
                    float r_out,
                    float step_s,
                    float edge_sat,
                    RadonReduction wall_red,
                    bool positive_half_only,
                    bool negative_half_only,
                    float& out_wall,
                    float& out_edge,
                    std::vector<float>& s_buf,
                    std::vector<float>& w_buf) {
    const float ca = std::cos(angle_rad);
    const float sa = std::sin(angle_rad);
    const float nx = -sa;
    const float ny = ca;

    buildAnnularLineS(rho, r_in, r_out, step_s, s_buf);
    w_buf.clear();
    double edge_sum = 0.0;
    int edge_cnt = 0;

    for (float s : s_buf) {
        if (positive_half_only && s < 0.0f) continue;
        if (negative_half_only && s > 0.0f) continue;
        const float px = center.x + s * ca + rho * nx;
        const float py = center.y + s * sa + rho * ny;
        bool ok = false;
        const float wv = sampleBilinear(wall_img, px, py, ok);
        if (!ok) continue;
        if (std::isfinite(wv)) {
            w_buf.push_back(wv);
        }
        if (grad_field) {
            const Point2f g = grad_field->sampleGrad(px, py);
            const float gn = std::abs(g.x * nx + g.y * ny);
            const float es = (edge_sat > 1e-9f) ? (gn / (gn + edge_sat)) : gn;
            edge_sum += static_cast<double>(es);
            ++edge_cnt;
        }
    }
    out_wall = reduceSamples(w_buf, wall_red);
    out_edge = (edge_cnt > 0) ? static_cast<float>(edge_sum / static_cast<double>(edge_cnt)) : 0.0f;
}

// Compute exposure-invariant auto edge saturation = 2 * median(|grad|) inside [r_in, r_out] around center.
float estimateAnnularEdgeSaturation(const GradientField2D& gf, Point2f center,
                                    float r_in, float r_out) {
    const int x0 = std::max(gf.roi_x, static_cast<int>(std::floor(center.x - r_out)));
    const int x1 = std::min(gf.roi_x + gf.width - 1, static_cast<int>(std::ceil(center.x + r_out)));
    const int y0 = std::max(gf.roi_y, static_cast<int>(std::floor(center.y - r_out)));
    const int y1 = std::min(gf.roi_y + gf.height - 1, static_cast<int>(std::ceil(center.y + r_out)));
    const float r_in2 = r_in * r_in;
    const float r_out2 = r_out * r_out;
    std::vector<float> mags;
    mags.reserve(4096);
    const int stride = std::max(1, static_cast<int>(std::round((r_out - r_in) / 30.0f)));
    for (int y = y0; y <= y1; y += stride) {
        const float dy = static_cast<float>(y) - center.y;
        const float* gxr = gf.gx.row(y - gf.roi_y);
        const float* gyr = gf.gy.row(y - gf.roi_y);
        for (int x = x0; x <= x1; x += stride) {
            const float dx = static_cast<float>(x) - center.x;
            const float r2 = dx * dx + dy * dy;
            if (r2 < r_in2 || r2 > r_out2) continue;
            const float gx = gxr[x - gf.roi_x];
            const float gy = gyr[x - gf.roi_x];
            const float gm = std::sqrt(gx * gx + gy * gy);
            if (std::isfinite(gm)) mags.push_back(gm);
        }
    }
    const float med = medianOfVector(std::move(mags));
    return std::max(2.0f * med, 1e-6f);
}

// 1D matched filter on a single profile vector `prof` sampled at `rhos` (uniform step `rho_step`).
void filterProfile1D(const std::vector<float>& prof,
                     float rho_min,
                     float rho_step,
                     float width_px,
                     RadonKernelKind kind,
                     float margin_px,
                     float flank_px,
                     std::vector<float>& out) {
    const int n = static_cast<int>(prof.size());
    out.assign(static_cast<size_t>(n), 0.0f);
    if (n == 0 || rho_step <= 0.0f) return;

    const float half_w = 0.5f * width_px;
    for (int i = 0; i < n; ++i) {
        const float r0 = rho_min + static_cast<float>(i) * rho_step;
        if (kind == RadonKernelKind::BoxcarCore) {
            const float hw = std::max(0.5f * rho_step, half_w - margin_px);
            const int j0 = std::max(0, static_cast<int>(std::ceil((r0 - hw - rho_min) / rho_step)));
            const int j1 = std::min(n - 1, static_cast<int>(std::floor((r0 + hw - rho_min) / rho_step)));
            if (j1 >= j0) {
                double s = 0.0;
                for (int j = j0; j <= j1; ++j) s += static_cast<double>(prof[static_cast<size_t>(j)]);
                out[static_cast<size_t>(i)] = static_cast<float>(s / static_cast<double>(j1 - j0 + 1));
            } else {
                out[static_cast<size_t>(i)] = prof[static_cast<size_t>(i)];
            }
        } else if (kind == RadonKernelKind::BoxcarContrast) {
            const float hw = std::max(0.5f * rho_step, half_w - margin_px);
            const float fl_in = half_w + margin_px;
            const float fl_out = fl_in + std::max(rho_step, flank_px);
            double core_s = 0.0, flank_s = 0.0;
            int core_c = 0, flank_c = 0;
            for (int j = 0; j < n; ++j) {
                const float d = std::abs((rho_min + static_cast<float>(j) * rho_step) - r0);
                if (d <= hw) {
                    core_s += static_cast<double>(prof[static_cast<size_t>(j)]);
                    ++core_c;
                } else if (d >= fl_in && d <= fl_out) {
                    flank_s += static_cast<double>(prof[static_cast<size_t>(j)]);
                    ++flank_c;
                }
            }
            const float cm = core_c > 0 ? static_cast<float>(core_s / core_c) : 0.0f;
            const float fm = flank_c > 0 ? static_cast<float>(flank_s / flank_c) : 0.0f;
            out[static_cast<size_t>(i)] = cm - fm;
        } else {
            // DualEdgePair: average over [r0 - half_w - band, r0 - half_w + band] and [r0 + half_w - band, r0 + half_w + band]
            const float band = std::max(0.5f * rho_step, margin_px);
            double s = 0.0;
            int c = 0;
            for (int sign : {-1, 1}) {
                const float center_e = r0 + static_cast<float>(sign) * half_w;
                const int j0 = std::max(0, static_cast<int>(std::ceil((center_e - band - rho_min) / rho_step)));
                const int j1 = std::min(n - 1, static_cast<int>(std::floor((center_e + band - rho_min) / rho_step)));
                for (int j = j0; j <= j1; ++j) {
                    s += static_cast<double>(prof[static_cast<size_t>(j)]);
                    ++c;
                }
            }
            out[static_cast<size_t>(i)] = (c > 0) ? static_cast<float>(s / static_cast<double>(c)) : 0.0f;
        }
    }
}

inline float evalLinear1D(const std::vector<float>& arr, float idx) {
    if (arr.empty()) return 0.0f;
    if (idx <= 0.0f) return arr.front();
    const float max_i = static_cast<float>(arr.size() - 1);
    if (idx >= max_i) return arr.back();
    const int i0 = static_cast<int>(std::floor(idx));
    const int i1 = std::min(i0 + 1, static_cast<int>(arr.size() - 1));
    const float t = idx - static_cast<float>(i0);
    return arr[static_cast<size_t>(i0)] + t * (arr[static_cast<size_t>(i1)] - arr[static_cast<size_t>(i0)]);
}

// Compute intersection of ray (p0 + t*dir) with circle (c, R), returning the positive t > 0 (or fallback R).
float rayCircleForwardT(Point2f p0, Point2f dir, Point2f circle_c, float R) {
    const double ox = static_cast<double>(p0.x) - static_cast<double>(circle_c.x);
    const double oy = static_cast<double>(p0.y) - static_cast<double>(circle_c.y);
    const double dx = static_cast<double>(dir.x);
    const double dy = static_cast<double>(dir.y);
    const double b = ox * dx + oy * dy;
    const double c = ox * ox + oy * oy - static_cast<double>(R) * static_cast<double>(R);
    const double disc = b * b - c;
    if (disc < 0.0) return R;
    const double t = -b + std::sqrt(disc);
    return static_cast<float>(std::max(0.0, t));
}

} // namespace

RadonResult radonTransform(
    const ImageF32& img,
    Point2f center,
    float angle_start_deg,
    float angle_end_deg,
    float angle_step_deg,
    float rho_min,
    float rho_max,
    float rho_step,
    float r_min,
    float r_max,
    float sample_step_px,
    RadonReduction reduction,
    const MaskU8* mask) {
    RadonResult res;
    if (img.empty() || angle_step_deg <= 0.0f || rho_step <= 0.0f || sample_step_px <= 0.0f) return res;
    if (mask && !mask->empty() && (mask->width != img.width || mask->height != img.height)) return res;

    const bool full_circle_wrap = (std::abs((angle_end_deg - angle_start_deg) - 180.0f) < 1e-3f) ||
                                  (std::abs((angle_end_deg - angle_start_deg) - 360.0f) < 1e-3f);
    res.angles_deg = buildGrid(angle_start_deg, angle_end_deg, angle_step_deg, full_circle_wrap);
    res.rhos = buildGrid(rho_min, rho_max, rho_step, false);
    if (res.angles_deg.empty() || res.rhos.empty()) return res;

    const int n_ang = static_cast<int>(res.angles_deg.size());
    const int n_rho = static_cast<int>(res.rhos.size());
    res.center = center;
    res.sinogram = ImageF32(n_ang, n_rho, 0.0f);
    res.sample_counts = ImageF32(n_ang, n_rho, 0.0f);

    float eff_r_max = r_max;
    if (eff_r_max <= 0.0f) {
        const float dx0 = std::max(center.x, static_cast<float>(img.width - 1) - center.x);
        const float dy0 = std::max(center.y, static_cast<float>(img.height - 1) - center.y);
        eff_r_max = std::sqrt(dx0 * dx0 + dy0 * dy0);
    }
    const float eff_r_min = std::max(0.0f, r_min);

    std::vector<float> s_buf;
    std::vector<float> v_buf;
    s_buf.reserve(512);
    v_buf.reserve(512);

    for (int ri = 0; ri < n_rho; ++ri) {
        const float rho = res.rhos[static_cast<size_t>(ri)];
        buildAnnularLineS(rho, eff_r_min, eff_r_max, sample_step_px, s_buf);
        float* srow = res.sinogram.row(ri);
        float* crow = res.sample_counts.row(ri);

        for (int ai = 0; ai < n_ang; ++ai) {
            const float a_rad = static_cast<float>(static_cast<double>(res.angles_deg[static_cast<size_t>(ai)]) * kDegToRad);
            const float ca = std::cos(a_rad);
            const float sa = std::sin(a_rad);
            const float nx = -sa;
            const float ny = ca;
            v_buf.clear();
            for (float s : s_buf) {
                const float px = center.x + s * ca + rho * nx;
                const float py = center.y + s * sa + rho * ny;
                if (mask && !mask->empty()) {
                    const int ix = static_cast<int>(std::lround(px));
                    const int iy = static_cast<int>(std::lround(py));
                    if (ix < 0 || ix >= mask->width || iy < 0 || iy >= mask->height || mask->at(ix, iy) == 0) {
                        continue;
                    }
                }
                bool ok = false;
                const float v = sampleBilinear(img, px, py, ok);
                if (ok && std::isfinite(v)) v_buf.push_back(v);
            }
            crow[ai] = static_cast<float>(v_buf.size());
            srow[ai] = reduceSamples(v_buf, reduction);
        }
    }

    res.valid = true;
    return res;
}

RadonResult radonEdgeTransform(
    const ImageF32& img,
    Point2f center,
    float angle_start_deg,
    float angle_end_deg,
    float angle_step_deg,
    float rho_min,
    float rho_max,
    float rho_step,
    float r_min,
    float r_max,
    float sample_step_px,
    float grad_sigma,
    float edge_saturation,
    bool signed_grad,
    const MaskU8* mask) {
    RadonResult res;
    if (img.empty() || angle_step_deg <= 0.0f || rho_step <= 0.0f || sample_step_px <= 0.0f) return res;
    if (mask && !mask->empty() && (mask->width != img.width || mask->height != img.height)) return res;

    const bool full_circle_wrap = (std::abs((angle_end_deg - angle_start_deg) - 180.0f) < 1e-3f) ||
                                  (std::abs((angle_end_deg - angle_start_deg) - 360.0f) < 1e-3f);
    res.angles_deg = buildGrid(angle_start_deg, angle_end_deg, angle_step_deg, full_circle_wrap);
    res.rhos = buildGrid(rho_min, rho_max, rho_step, false);
    if (res.angles_deg.empty() || res.rhos.empty()) return res;

    float eff_r_max = r_max;
    if (eff_r_max <= 0.0f) {
        const float dx0 = std::max(center.x, static_cast<float>(img.width - 1) - center.x);
        const float dy0 = std::max(center.y, static_cast<float>(img.height - 1) - center.y);
        eff_r_max = std::sqrt(dx0 * dx0 + dy0 * dy0);
    }
    const float eff_r_min = std::max(0.0f, r_min);

    const float pad = std::ceil(3.0f * std::max(0.5f, grad_sigma)) + 4.0f;
    const int rx0 = std::max(0, static_cast<int>(std::floor(center.x - eff_r_max - pad)));
    const int ry0 = std::max(0, static_cast<int>(std::floor(center.y - eff_r_max - pad)));
    const int rx1 = std::min(img.width, static_cast<int>(std::ceil(center.x + eff_r_max + pad)));
    const int ry1 = std::min(img.height, static_cast<int>(std::ceil(center.y + eff_r_max + pad)));
    Rect roi{rx0, ry0, rx1 - rx0, ry1 - ry0};
    if (roi.empty()) return res;

    const GradientField2D gf = computeGradientField2D(img, std::max(0.2f, grad_sigma), roi);
    const float eff_sat = (edge_saturation > 0.0f)
                              ? edge_saturation
                              : estimateAnnularEdgeSaturation(gf, center, eff_r_min, eff_r_max);

    const int n_ang = static_cast<int>(res.angles_deg.size());
    const int n_rho = static_cast<int>(res.rhos.size());
    res.center = center;
    res.sinogram = ImageF32(n_ang, n_rho, 0.0f);
    res.sample_counts = ImageF32(n_ang, n_rho, 0.0f);

    std::vector<float> s_buf;
    s_buf.reserve(512);

    for (int ri = 0; ri < n_rho; ++ri) {
        const float rho = res.rhos[static_cast<size_t>(ri)];
        buildAnnularLineS(rho, eff_r_min, eff_r_max, sample_step_px, s_buf);
        float* srow = res.sinogram.row(ri);
        float* crow = res.sample_counts.row(ri);

        for (int ai = 0; ai < n_ang; ++ai) {
            const float a_rad = static_cast<float>(static_cast<double>(res.angles_deg[static_cast<size_t>(ai)]) * kDegToRad);
            const float ca = std::cos(a_rad);
            const float sa = std::sin(a_rad);
            const float nx = -sa;
            const float ny = ca;
            double sum = 0.0;
            int cnt = 0;
            for (float s : s_buf) {
                const float px = center.x + s * ca + rho * nx;
                const float py = center.y + s * sa + rho * ny;
                if (px < 0.0f || py < 0.0f || px > static_cast<float>(img.width - 1) || py > static_cast<float>(img.height - 1)) {
                    continue;
                }
                if (mask && !mask->empty()) {
                    const int ix = static_cast<int>(std::lround(px));
                    const int iy = static_cast<int>(std::lround(py));
                    if (ix < 0 || ix >= mask->width || iy < 0 || iy >= mask->height || mask->at(ix, iy) == 0) {
                        continue;
                    }
                }
                const Point2f g = gf.sampleGrad(px, py);
                const float gn_signed = g.x * nx + g.y * ny;
                const float gn_abs = std::abs(gn_signed);
                const float sat_v = gn_abs / (gn_abs + eff_sat);
                sum += static_cast<double>(signed_grad ? (gn_signed >= 0.0f ? sat_v : -sat_v) : sat_v);
                ++cnt;
            }
            crow[ai] = static_cast<float>(cnt);
            srow[ai] = (cnt > 0) ? static_cast<float>(sum / static_cast<double>(cnt)) : 0.0f;
        }
    }

    res.valid = true;
    return res;
}

ImageF32 radonMatchedFilter(
    const ImageF32& sinogram,
    float rho_step,
    float width_px,
    RadonKernelKind kernel,
    float margin_px,
    float flank_px) {
    if (sinogram.empty() || rho_step <= 0.0f || width_px <= 0.0f) return {};
    const int n_ang = sinogram.width;
    const int n_rho = sinogram.height;
    ImageF32 out(n_ang, n_rho, 0.0f);

    std::vector<float> col(static_cast<size_t>(n_rho));
    std::vector<float> filt;
    for (int ai = 0; ai < n_ang; ++ai) {
        for (int ri = 0; ri < n_rho; ++ri) {
            col[static_cast<size_t>(ri)] = sinogram.at(ai, ri);
        }
        filterProfile1D(col, 0.0f, rho_step, width_px, kernel, margin_px, flank_px, filt);
        for (int ri = 0; ri < n_rho; ++ri) {
            out.at(ai, ri) = filt[static_cast<size_t>(ri)];
        }
    }
    return out;
}

RadialDividerResult alignRadialDividers(
    const ImageF32& wall_evidence,
    const ImageF32* raw_img,
    Point2f center_prior,
    const RadialDividerConfig& cfg) {
    RadialDividerResult res;
    if (wall_evidence.empty() && (!raw_img || raw_img->empty())) return res;
    const ImageF32& ref_img = !wall_evidence.empty() ? wall_evidence : *raw_img;
    const int W = ref_img.width;
    const int H = ref_img.height;
    if (!wall_evidence.empty() && raw_img && !raw_img->empty()) {
        if (wall_evidence.width != raw_img->width || wall_evidence.height != raw_img->height) return res;
    }

    const int N = std::max(1, std::min(12, cfg.n_lines));
    const float period_deg = 180.0f / static_cast<float>(N);
    const float half_search = std::min(std::max(1.0f, cfg.angle_search_half_deg), 0.5f * period_deg);
    const float r_in = std::max(0.0f, cfg.r_in);
    const float r_out = std::max(r_in + 4.0f, cfg.r_out);
    const float max_shift = std::max(0.0f, cfg.max_shift_px);
    const float half_w = 0.5f * std::max(1.0f, cfg.divider_width);
    const float rho_lim = std::ceil(max_shift + half_w + cfg.edge_band_px + 4.0f);
    const float rho_step = 1.0f;
    const float coarse_step = std::max(0.25f, cfg.coarse_angle_step_deg);
    const float fine_step = std::max(0.05f, std::min(coarse_step, cfg.fine_angle_step_deg));
    const float sample_step = std::max(0.5f, cfg.sample_step_px);

    const bool use_wall = (!wall_evidence.empty() && cfg.wall_weight > 0.0f);
    const bool use_edge = (raw_img && !raw_img->empty() && cfg.edge_weight > 0.0f);
    if (!use_wall && !use_edge) return res;

    // Precompute cropped GradientField2D once (exposure-invariant auto edge saturation!)
    GradientField2D gf;
    const GradientField2D* gf_ptr = nullptr;
    float eff_edge_sat = cfg.edge_saturation;
    if (use_edge) {
        const float pad = std::ceil(3.0f * std::max(0.5f, cfg.grad_sigma)) + max_shift + 6.0f;
        const int rx0 = std::max(0, static_cast<int>(std::floor(center_prior.x - r_out - pad)));
        const int ry0 = std::max(0, static_cast<int>(std::floor(center_prior.y - r_out - pad)));
        const int rx1 = std::min(W, static_cast<int>(std::ceil(center_prior.x + r_out + pad)));
        const int ry1 = std::min(H, static_cast<int>(std::ceil(center_prior.y + r_out + pad)));
        Rect roi{rx0, ry0, rx1 - rx0, ry1 - ry0};
        if (!roi.empty()) {
            gf = computeGradientField2D(*raw_img, std::max(0.2f, cfg.grad_sigma), roi);
            gf_ptr = &gf;
            if (eff_edge_sat <= 0.0f) {
                eff_edge_sat = estimateAnnularEdgeSaturation(gf, center_prior, r_in, r_out);
            }
        }
    }

    // =========================================================================
    // Stage 1: Coarse Annular Radon Sinograms over [0, 180) deg & Global Scan
    // =========================================================================
    RadonResult sino_w, sino_e;
    if (use_wall) {
        sino_w = radonTransform(wall_evidence, center_prior,
                                0.0f, 180.0f, coarse_step,
                                -rho_lim, rho_lim, rho_step,
                                r_in, r_out, sample_step, cfg.wall_reduction, nullptr);
    }
    if (use_edge && gf_ptr) {
        sino_e = radonEdgeTransform(*raw_img, center_prior,
                                    0.0f, 180.0f, coarse_step,
                                    -rho_lim, rho_lim, rho_step,
                                    r_in, r_out, sample_step,
                                    cfg.grad_sigma, eff_edge_sat, false, nullptr);
    }

    const RadonResult& sino_ref = use_wall ? sino_w : sino_e;
    if (!sino_ref.valid) return res;

    const int n_ang = static_cast<int>(sino_ref.angles_deg.size());
    const int n_rho = static_cast<int>(sino_ref.rhos.size());
    const float rho_min = sino_ref.rhos.front();

    // 1D matched-filter sinograms along rho
    ImageF32 mf_w, mf_e;
    float base_w = 1.0f;
    float base_e = 1.0f;

    if (use_wall) {
        mf_w = radonMatchedFilter(sino_w.sinogram, rho_step, cfg.divider_width,
                                  RadonKernelKind::BoxcarCore, cfg.core_inset_px, 0.0f);
        // Scale-invariant baseline = median matched-filter value across all angles at rho in [-max_shift, +max_shift]
        std::vector<float> vals;
        vals.reserve(static_cast<size_t>(n_ang) * 5);
        for (int ri = 0; ri < n_rho; ++ri) {
            if (std::abs(sino_w.rhos[static_cast<size_t>(ri)]) > std::max(2.0f, max_shift)) continue;
            const float* row = mf_w.row(ri);
            for (int ai = 0; ai < n_ang; ++ai) vals.push_back(row[ai]);
        }
        base_w = std::max(medianOfVector(std::move(vals)), 1e-6f);
    }
    if (use_edge && gf_ptr) {
        mf_e = radonMatchedFilter(sino_e.sinogram, rho_step, cfg.divider_width,
                                  RadonKernelKind::DualEdgePair, cfg.edge_band_px, 0.0f);
        std::vector<float> vals;
        vals.reserve(static_cast<size_t>(n_ang) * 5);
        for (int ri = 0; ri < n_rho; ++ri) {
            if (std::abs(sino_e.rhos[static_cast<size_t>(ri)]) > std::max(2.0f, max_shift)) continue;
            const float* row = mf_e.row(ri);
            for (int ai = 0; ai < n_ang; ++ai) vals.push_back(row[ai]);
        }
        base_e = std::max(medianOfVector(std::move(vals)), 1e-6f);
    }

    auto sampleMF = [&](const ImageF32& mf, float ang_deg, float rho) -> float {
        const double a_wrap = wrapAngleDeg(static_cast<double>(ang_deg), 180.0);
        const float af = static_cast<float>(a_wrap / static_cast<double>(coarse_step));
        const int a0 = static_cast<int>(std::floor(af)) % n_ang;
        const int a1 = (a0 + 1) % n_ang;
        const float ta = af - std::floor(af);

        const float rf = (rho - rho_min) / rho_step;
        const float rc = std::min(std::max(rf, 0.0f), static_cast<float>(n_rho - 1));
        const int r0 = static_cast<int>(std::floor(rc));
        const int r1 = std::min(r0 + 1, n_rho - 1);
        const float tr = rc - static_cast<float>(r0);

        const float v00 = mf.at(a0, r0);
        const float v10 = mf.at(a1, r0);
        const float v01 = mf.at(a0, r1);
        const float v11 = mf.at(a1, r1);
        const float top = v00 + ta * (v10 - v00);
        const float bot = v01 + ta * (v11 - v01);
        return top + tr * (bot - top);
    };

    // Coarse 3-DOF scan over candidate angles in [prior - half_search, prior + half_search]
    // with simultaneous O(1) lookup over (dx, dy) on coarse 2px shift grid so even large shifts never miss the angle!
    const bool full_period = (half_search >= 0.5f * period_deg - 1e-3f);
    const std::vector<float> cand_angles = buildGrid(
        cfg.angle_prior_deg - half_search,
        cfg.angle_prior_deg + half_search,
        coarse_step, full_period);

    const float shift_step_coarse = (max_shift > 0.0f) ? std::max(1.0f, std::min(2.0f, max_shift / 4.0f)) : 1.0f;
    std::vector<Point2f> coarse_shifts;
    coarse_shifts.push_back({0.0f, 0.0f});
    if (max_shift > 0.0f) {
        for (float dy = -max_shift; dy <= max_shift + 1e-4f; dy += shift_step_coarse) {
            for (float dx = -max_shift; dx <= max_shift + 1e-4f; dx += shift_step_coarse) {
                if (dx == 0.0f && dy == 0.0f) continue;
                if (dx * dx + dy * dy <= max_shift * max_shift + 1e-3f) {
                    coarse_shifts.push_back({dx, dy});
                }
            }
        }
    }

    const float w_sum = (use_wall ? cfg.wall_weight : 0.0f) + (use_edge && gf_ptr ? cfg.edge_weight : 0.0f);
    const float w_wall_n = (use_wall && w_sum > 0.0f) ? (cfg.wall_weight / w_sum) : 0.0f;
    const float w_edge_n = (use_edge && gf_ptr && w_sum > 0.0f) ? (cfg.edge_weight / w_sum) : 0.0f;

    res.angles_deg = cand_angles;
    res.score_vs_angle.assign(cand_angles.size(), 0.0f);
    std::vector<float> wall_vs_ang(cand_angles.size(), 0.0f);
    std::vector<float> edge_vs_ang(cand_angles.size(), 0.0f);

    float best_coarse_score = -std::numeric_limits<float>::infinity();
    float best_ang = cfg.angle_prior_deg;
    float best_dx = 0.0f;
    float best_dy = 0.0f;

    for (size_t ai = 0; ai < cand_angles.size(); ++ai) {
        const float a0 = cand_angles[ai];
        std::vector<float> aks(static_cast<size_t>(N));
        std::vector<float> nxs(static_cast<size_t>(N));
        std::vector<float> nys(static_cast<size_t>(N));
        for (int k = 0; k < N; ++k) {
            aks[static_cast<size_t>(k)] = a0 + static_cast<float>(k) * period_deg;
            const double rad = static_cast<double>(aks[static_cast<size_t>(k)]) * kDegToRad;
            nxs[static_cast<size_t>(k)] = static_cast<float>(-std::sin(rad));
            nys[static_cast<size_t>(k)] = static_cast<float>(std::cos(rad));
        }

        const float ang_err = static_cast<float>(signedAngleDiffDeg(a0, cfg.angle_prior_deg, period_deg));
        const float ang_pen = (cfg.angle_penalty > 0.0f && half_search > 0.0f)
                                  ? cfg.angle_penalty * (ang_err * ang_err) / (half_search * half_search)
                                  : 0.0f;

        float best_a_sc = -std::numeric_limits<float>::infinity();
        float best_a_w = 0.0f;
        float best_a_e = 0.0f;

        for (const Point2f& sh : coarse_shifts) {
            float sw = 0.0f;
            float se = 0.0f;
            for (int k = 0; k < N; ++k) {
                const float rho_k = sh.x * nxs[static_cast<size_t>(k)] + sh.y * nys[static_cast<size_t>(k)];
                if (use_wall) sw += sampleMF(mf_w, aks[static_cast<size_t>(k)], rho_k) / base_w;
                if (use_edge && gf_ptr) se += sampleMF(mf_e, aks[static_cast<size_t>(k)], rho_k) / base_e;
            }
            sw /= static_cast<float>(N);
            se /= static_cast<float>(N);
            const float sh_pen = (max_shift > 0.0f)
                                     ? cfg.shift_penalty * (sh.x * sh.x + sh.y * sh.y) / (max_shift * max_shift)
                                     : 0.0f;
            const float sc = w_wall_n * sw + w_edge_n * se - sh_pen - ang_pen;
            if (sc > best_a_sc) {
                best_a_sc = sc;
                best_a_w = sw;
                best_a_e = se;
                if (sc > best_coarse_score) {
                    best_coarse_score = sc;
                    best_ang = a0;
                    best_dx = sh.x;
                    best_dy = sh.y;
                }
            }
        }
        res.score_vs_angle[ai] = best_a_sc;
        wall_vs_ang[ai] = best_a_w;
        edge_vs_ang[ai] = best_a_e;
    }

    // Coarse SNR metrics
    const float med_tot = std::max(medianOfVector(res.score_vs_angle), 1e-6f);
    res.peak_to_median_snr = best_coarse_score / med_tot;
    if (use_wall) {
        const float max_w = *std::max_element(wall_vs_ang.begin(), wall_vs_ang.end());
        const float med_w = std::max(medianOfVector(wall_vs_ang), 1e-6f);
        res.wall_snr = max_w / med_w;
    }
    if (use_edge && gf_ptr) {
        const float max_e = *std::max_element(edge_vs_ang.begin(), edge_vs_ang.end());
        const float med_e = std::max(medianOfVector(edge_vs_ang), 1e-6f);
        res.edge_snr = max_e / med_e;
    }

    // =========================================================================
    // Stage 2: Fine 3-DOF Search & Optional Dihedral Symmetry Polish
    // =========================================================================
    std::vector<float> s_buf;
    std::vector<float> w_buf;
    s_buf.reserve(512);
    w_buf.reserve(512);

    const float fine_rho_step = 0.5f;
    const float fine_rho_lim = std::ceil(max_shift + half_w + cfg.edge_band_px + 3.0f);
    const std::vector<float> fine_rhos = buildGrid(-fine_rho_lim, fine_rho_lim, fine_rho_step, false);
    const int n_frho = static_cast<int>(fine_rhos.size());

    auto evalFineAngleTable = [&](float a0,
                                  std::vector<std::vector<float>>& fw_lines,
                                  std::vector<std::vector<float>>& fe_lines) {
        fw_lines.resize(static_cast<size_t>(N));
        fe_lines.resize(static_cast<size_t>(N));
        std::vector<float> raw_w(static_cast<size_t>(n_frho), 0.0f);
        std::vector<float> raw_e(static_cast<size_t>(n_frho), 0.0f);
        for (int k = 0; k < N; ++k) {
            const float ak_rad = static_cast<float>(static_cast<double>(a0 + static_cast<float>(k) * period_deg) * kDegToRad);
            for (int ri = 0; ri < n_frho; ++ri) {
                float wv = 0.0f, ev = 0.0f;
                sampleLineBoth(use_wall ? wall_evidence : ref_img,
                               gf_ptr, center_prior, ak_rad, fine_rhos[static_cast<size_t>(ri)],
                               r_in, r_out, sample_step, eff_edge_sat, cfg.wall_reduction,
                               false, false, wv, ev, s_buf, w_buf);
                raw_w[static_cast<size_t>(ri)] = wv;
                raw_e[static_cast<size_t>(ri)] = ev;
            }
            if (use_wall) {
                filterProfile1D(raw_w, -fine_rho_lim, fine_rho_step, cfg.divider_width,
                                RadonKernelKind::BoxcarCore, cfg.core_inset_px, 0.0f, fw_lines[static_cast<size_t>(k)]);
            }
            if (use_edge && gf_ptr) {
                filterProfile1D(raw_e, -fine_rho_lim, fine_rho_step, cfg.divider_width,
                                RadonKernelKind::DualEdgePair, cfg.edge_band_px, 0.0f, fe_lines[static_cast<size_t>(k)]);
            }
        }
    };

    const float fine_half_ang = std::min(half_search, std::max(2.0f * coarse_step, 2.5f));
    const std::vector<float> fine_angles = buildGrid(best_ang - fine_half_ang, best_ang + fine_half_ang, fine_step, false);

    const float shift_win = std::min(max_shift, 3.0f);
    const float fine_shift_step = 0.5f;

    float best_fine_score = -std::numeric_limits<float>::infinity();
    float best_fine_w = 0.0f;
    float best_fine_e = 0.0f;
    float fin_ang = best_ang;
    float fin_dx = best_dx;
    float fin_dy = best_dy;

    std::vector<std::vector<float>> fw_lines, fe_lines;
    for (float a0 : fine_angles) {
        evalFineAngleTable(a0, fw_lines, fe_lines);
        std::vector<float> nxs(static_cast<size_t>(N));
        std::vector<float> nys(static_cast<size_t>(N));
        for (int k = 0; k < N; ++k) {
            const double rad = static_cast<double>(a0 + static_cast<float>(k) * period_deg) * kDegToRad;
            nxs[static_cast<size_t>(k)] = static_cast<float>(-std::sin(rad));
            nys[static_cast<size_t>(k)] = static_cast<float>(std::cos(rad));
        }
        const float ang_err = static_cast<float>(signedAngleDiffDeg(a0, cfg.angle_prior_deg, period_deg));
        const float ang_pen = (cfg.angle_penalty > 0.0f && half_search > 0.0f)
                                  ? cfg.angle_penalty * (ang_err * ang_err) / (half_search * half_search)
                                  : 0.0f;

        const float dx_lo = std::max(-max_shift, best_dx - shift_win);
        const float dx_hi = std::min(max_shift, best_dx + shift_win);
        const float dy_lo = std::max(-max_shift, best_dy - shift_win);
        const float dy_hi = std::min(max_shift, best_dy + shift_win);

        for (float sy = dy_lo; sy <= dy_hi + 1e-4f; sy += fine_shift_step) {
            for (float sx = dx_lo; sx <= dx_hi + 1e-4f; sx += fine_shift_step) {
                if (max_shift > 0.0f && (sx * sx + sy * sy > max_shift * max_shift + 1e-3f)) continue;
                float sw = 0.0f, se = 0.0f;
                for (int k = 0; k < N; ++k) {
                    const float rho_k = sx * nxs[static_cast<size_t>(k)] + sy * nys[static_cast<size_t>(k)];
                    const float ridx = (rho_k + fine_rho_lim) / fine_rho_step;
                    if (use_wall) sw += evalLinear1D(fw_lines[static_cast<size_t>(k)], ridx) / base_w;
                    if (use_edge && gf_ptr) se += evalLinear1D(fe_lines[static_cast<size_t>(k)], ridx) / base_e;
                }
                sw /= static_cast<float>(N);
                se /= static_cast<float>(N);
                const float sh_pen = (max_shift > 0.0f)
                                         ? cfg.shift_penalty * (sx * sx + sy * sy) / (max_shift * max_shift)
                                         : 0.0f;
                const float sc = w_wall_n * sw + w_edge_n * se - sh_pen - ang_pen;
                if (sc > best_fine_score) {
                    best_fine_score = sc;
                    best_fine_w = sw;
                    best_fine_e = se;
                    fin_ang = a0;
                    fin_dx = sx;
                    fin_dy = sy;
                }
            }
        }
    }

    // Optional continuous coordinate polish (plus 2N-axis dihedral symmetry evaluation!)
    auto evalContinuousPose = [&](float a0, float sx, float sy,
                                  float& out_w, float& out_e, float& out_sym) -> float {
        if (max_shift > 0.0f && (sx * sx + sy * sy > max_shift * max_shift + 1e-3f)) {
            return -std::numeric_limits<float>::infinity();
        }
        // Sample directly on exact core & dual-edge offsets along the N lines passing through (center_prior + (sx, sy))
        const Point2f c0{center_prior.x + sx, center_prior.y + sy};
        const float core_hw = std::max(0.5f, half_w - cfg.core_inset_px);
        const float edge_band = std::max(0.5f, cfg.edge_band_px);
        float sw = 0.0f, se = 0.0f;
        for (int k = 0; k < N; ++k) {
            const float ak_rad = static_cast<float>(static_cast<double>(a0 + static_cast<float>(k) * period_deg) * kDegToRad);
            if (use_wall) {
                double cs = 0.0;
                int cc = 0;
                const float step_c = std::max(1.0f, core_hw / 4.0f);
                for (float u = -core_hw; u <= core_hw + 1e-4f; u += step_c) {
                    float wv = 0.0f, ev = 0.0f;
                    sampleLineBoth(wall_evidence, nullptr, c0, ak_rad, u, r_in, r_out,
                                   sample_step, eff_edge_sat, cfg.wall_reduction, false, false, wv, ev, s_buf, w_buf);
                    cs += static_cast<double>(wv);
                    ++cc;
                }
                sw += (cc > 0 ? static_cast<float>(cs / cc) : 0.0f) / base_w;
            }
            if (use_edge && gf_ptr) {
                double es = 0.0;
                int ec = 0;
                for (int sign : {-1, 1}) {
                    for (float du : {-0.5f * edge_band, 0.0f, 0.5f * edge_band}) {
                        const float u = static_cast<float>(sign) * half_w + du;
                        float wv = 0.0f, ev = 0.0f;
                        sampleLineBoth(ref_img, gf_ptr, c0, ak_rad, u, r_in, r_out,
                                       sample_step, eff_edge_sat, cfg.wall_reduction, false, false, wv, ev, s_buf, w_buf);
                        es += static_cast<double>(ev);
                        ++ec;
                    }
                }
                se += (ec > 0 ? static_cast<float>(es / ec) : 0.0f) / base_e;
            }
        }
        sw /= static_cast<float>(N);
        se /= static_cast<float>(N);
        out_w = sw;
        out_e = se;
        out_sym = 0.0f;

        if (use_wall && cfg.sym_weight > 0.0f) {
            // Evaluate 2N dihedral reflection axes: N divider centerlines + N sector bisectors!
            std::vector<float> sym_axes;
            sym_axes.reserve(static_cast<size_t>(2 * N));
            const float half_p = 0.5f * period_deg;
            for (int k = 0; k < 2 * N; ++k) {
                sym_axes.push_back(a0 + static_cast<float>(k) * half_p);
            }
            const ReflectionSymmetryResult sr = computeReflectionSymmetry(
                wall_evidence, sym_axes, c0, true, nullptr, r_in, r_out,
                SymmetryMetric::Pearson, true, nullptr);
            if (sr.valid) out_sym = sr.mean_score;
        }

        const float sh_pen = (max_shift > 0.0f)
                                 ? cfg.shift_penalty * (sx * sx + sy * sy) / (max_shift * max_shift)
                                 : 0.0f;
        const float ang_err = static_cast<float>(signedAngleDiffDeg(a0, cfg.angle_prior_deg, period_deg));
        const float ang_pen = (cfg.angle_penalty > 0.0f && half_search > 0.0f)
                                  ? cfg.angle_penalty * (ang_err * ang_err) / (half_search * half_search)
                                  : 0.0f;
        return w_wall_n * sw + w_edge_n * se + cfg.sym_weight * out_sym - sh_pen - ang_pen;
    };

    float pol_w = best_fine_w, pol_e = best_fine_e, pol_sym = 0.0f;
    float pol_score = evalContinuousPose(fin_ang, fin_dx, fin_dy, pol_w, pol_e, pol_sym);

    if (cfg.polish) {
        // Pattern-search coordinate refinement down to 0.05 deg and 0.1 px
        float step_a = std::max(0.05f, 0.5f * fine_step);
        float step_xy = (max_shift > 0.0f) ? 0.25f : 0.0f;
        for (int iter = 0; iter < 3; ++iter) {
            bool improved = true;
            int guard = 0;
            while (improved && guard < 8) {
                improved = false;
                ++guard;
                // Angle step
                for (float da : {-step_a, step_a}) {
                    float tw, te, ts;
                    const float sc = evalContinuousPose(fin_ang + da, fin_dx, fin_dy, tw, te, ts);
                    if (sc > pol_score + 1e-6f) {
                        pol_score = sc;
                        pol_w = tw;
                        pol_e = te;
                        pol_sym = ts;
                        fin_ang += da;
                        improved = true;
                    }
                }
                if (step_xy > 0.0f) {
                    // X step
                    for (float ddx : {-step_xy, step_xy}) {
                        float tw, te, ts;
                        const float sc = evalContinuousPose(fin_ang, fin_dx + ddx, fin_dy, tw, te, ts);
                        if (sc > pol_score + 1e-6f) {
                            pol_score = sc;
                            pol_w = tw;
                            pol_e = te;
                            pol_sym = ts;
                            fin_dx += ddx;
                            improved = true;
                        }
                    }
                    // Y step
                    for (float ddy : {-step_xy, step_xy}) {
                        float tw, te, ts;
                        const float sc = evalContinuousPose(fin_ang, fin_dx, fin_dy + ddy, tw, te, ts);
                        if (sc > pol_score + 1e-6f) {
                            pol_score = sc;
                            pol_w = tw;
                            pol_e = te;
                            pol_sym = ts;
                            fin_dy += ddy;
                            improved = true;
                        }
                    }
                }
            }
            step_a *= 0.5f;
            step_xy *= 0.5f;
        }
    }

    // Canonicalize angle_deg closest to angle_prior_deg modulo period_deg
    fin_ang = cfg.angle_prior_deg + static_cast<float>(signedAngleDiffDeg(fin_ang, cfg.angle_prior_deg, period_deg));

    // =========================================================================
    // Stage 3: Per-Spoke Diagnostics & Vector Overlay ROIs
    // =========================================================================
    const Point2f c_final{center_prior.x + fin_dx, center_prior.y + fin_dy};
    res.per_spoke_scores.resize(static_cast<size_t>(2 * N), 0.0f);
    res.per_spoke_offsets_px.resize(static_cast<size_t>(2 * N), 0.0f);

    const float diag_lim = std::ceil(half_w + 8.0f);
    const float diag_step = 0.5f;
    const std::vector<float> diag_rhos = buildGrid(-diag_lim, diag_lim, diag_step, false);
    const int n_drho = static_cast<int>(diag_rhos.size());
    std::vector<float> d_raw_w(static_cast<size_t>(n_drho), 0.0f);
    std::vector<float> d_raw_e(static_cast<size_t>(n_drho), 0.0f);
    std::vector<float> d_fw, d_fe;

    for (int s_idx = 0; s_idx < 2 * N; ++s_idx) {
        const float spoke_deg = fin_ang + static_cast<float>(s_idx) * period_deg;
        const float spoke_rad = static_cast<float>(static_cast<double>(spoke_deg) * kDegToRad);
        for (int ri = 0; ri < n_drho; ++ri) {
            float wv = 0.0f, ev = 0.0f;
            sampleLineBoth(use_wall ? wall_evidence : ref_img,
                           gf_ptr, c_final, spoke_rad, diag_rhos[static_cast<size_t>(ri)],
                           r_in, r_out, sample_step, eff_edge_sat, cfg.wall_reduction,
                           true, false, wv, ev, s_buf, w_buf);
            d_raw_w[static_cast<size_t>(ri)] = wv;
            d_raw_e[static_cast<size_t>(ri)] = ev;
        }
        if (use_wall) {
            filterProfile1D(d_raw_w, -diag_lim, diag_step, cfg.divider_width,
                            RadonKernelKind::BoxcarCore, cfg.core_inset_px, 0.0f, d_fw);
        }
        if (use_edge && gf_ptr) {
            filterProfile1D(d_raw_e, -diag_lim, diag_step, cfg.divider_width,
                            RadonKernelKind::DualEdgePair, cfg.edge_band_px, 0.0f, d_fe);
        }

        // Find unconstrained best offset within [-6, +6] px for this single spoke
        float best_sp_sc = -std::numeric_limits<float>::infinity();
        float best_sp_off = 0.0f;
        for (int ri = 0; ri < n_drho; ++ri) {
            const float u = diag_rhos[static_cast<size_t>(ri)];
            if (std::abs(u) > 6.0f) continue;
            const float sw = use_wall ? (d_fw[static_cast<size_t>(ri)] / base_w) : 0.0f;
            const float se = (use_edge && gf_ptr) ? (d_fe[static_cast<size_t>(ri)] / base_e) : 0.0f;
            const float sc = w_wall_n * sw + w_edge_n * se;
            if (sc > best_sp_sc) {
                best_sp_sc = sc;
                best_sp_off = u;
            }
        }
        res.per_spoke_scores[static_cast<size_t>(s_idx)] = best_sp_sc;
        res.per_spoke_offsets_px[static_cast<size_t>(s_idx)] = best_sp_off;
    }

    // Build diagnostic overlay ROIs: centerlines (dashed yellow) + wall-face corridors (cyan) + refined center point
    int roi_id = 1;
    {
        Roi cpt;
        cpt.id = roi_id++;
        cpt.kind = RoiKind::Point;
        cpt.label = "divider_center";
        cpt.role = "center";
        cpt.color_hex = "#facc15";
        cpt.x = c_final.x;
        cpt.y = c_final.y;
        res.divider_rois.push_back(std::move(cpt));
    }
    for (int k = 0; k < N; ++k) {
        const float ak_rad = static_cast<float>(static_cast<double>(fin_ang + static_cast<float>(k) * period_deg) * kDegToRad);
        const float ca = std::cos(ak_rad);
        const float sa = std::sin(ak_rad);
        const float nx = -sa;
        const float ny = ca;

        // Dashed centerline across tube
        Roi cl;
        cl.id = roi_id++;
        cl.kind = RoiKind::Line;
        cl.label = "divider_axis_" + std::to_string(k + 1);
        cl.role = "axis";
        cl.color_hex = "#facc15";
        cl.dashed = true;
        cl.points = {
            {c_final.x - r_out * ca, c_final.y - r_out * sa},
            {c_final.x + r_out * ca, c_final.y + r_out * sa}
        };
        res.divider_rois.push_back(std::move(cl));

        // Parallel wall face lines at +/- half_w for both opposing spokes
        for (int sgn_ray : {-1, 1}) {
            const float s0 = static_cast<float>(sgn_ray) * r_in;
            const float s1 = static_cast<float>(sgn_ray) * r_out;
            for (float face : {-half_w, half_w}) {
                Roi fl;
                fl.id = roi_id++;
                fl.kind = RoiKind::Line;
                fl.label = "wall_face_" + std::to_string(k + 1);
                fl.role = "wall_face";
                fl.color_hex = "#38bdf8";
                fl.dashed = false;
                fl.points = {
                    {c_final.x + s0 * ca + face * nx, c_final.y + s0 * sa + face * ny},
                    {c_final.x + s1 * ca + face * nx, c_final.y + s1 * sa + face * ny}
                };
                res.divider_rois.push_back(std::move(fl));
            }
        }
    }

    res.valid = true;
    res.center_prior = center_prior;
    res.center_img = c_final;
    res.shift_dx = fin_dx;
    res.shift_dy = fin_dy;
    res.shift_dist = std::sqrt(fin_dx * fin_dx + fin_dy * fin_dy);
    res.angle_deg = fin_ang;
    res.divider_width = cfg.divider_width;
    res.n_lines = N;
    res.total_score = pol_score;
    res.wall_score = pol_w;
    res.edge_score = pol_e;
    res.sym_score = pol_sym;
    if (use_wall) res.sinogram_wall = std::move(sino_w.sinogram);
    if (use_edge && gf_ptr) res.sinogram_edge = std::move(sino_e.sinogram);

    return res;
}

SectorWellsResult buildSectorWells(
    int width,
    int height,
    Point2f outer_center,
    float outer_radius,
    Point2f divider_center,
    float angle_deg,
    const SectorWellsConfig& cfg) {
    SectorWellsResult res;
    if (width <= 0 || height <= 0 || outer_radius <= 0.0f) return res;

    const int N = std::max(1, std::min(12, cfg.n_lines));
    const int n_wells = 2 * N;
    const double sector_deg = 360.0 / static_cast<double>(n_wells);
    const double half_sector = 0.5 * sector_deg;

    const float r_outer_eff = std::max(1.0f, outer_radius - std::max(0.0f, cfg.outer_inset_px));
    const float r_in = std::max(0.0f, cfg.inner_radius);
    const float well_half_offset = 0.5f * std::max(0.0f, cfg.divider_width) + std::max(0.0f, cfg.well_margin_px);
    const float div_half_width = std::max(1.0f, 0.5f * std::max(0.0f, cfg.divider_width) - std::max(0.0f, cfg.divider_inset_px));

    // Step 1: Identify canonical Well 1 (sector whose center angle is nearest to cfg.numbering_start_deg)
    // Spoke ray j sits at angle_deg + j * sector_deg (j = 0..n_wells-1), and sector j lies between ray j and ray j+1.
    int start_sector_idx = 0;
    double best_dist = std::numeric_limits<double>::infinity();
    for (int j = 0; j < n_wells; ++j) {
        const double bisector = static_cast<double>(angle_deg) + static_cast<double>(j) * sector_deg + half_sector;
        const double dist = std::abs(signedAngleDiffDeg(bisector, static_cast<double>(cfg.numbering_start_deg), 360.0));
        if (dist < best_dist) {
            best_dist = dist;
            start_sector_idx = j;
        }
    }

    // Build ordered well definitions (well index w = 0..n_wells-1 -> label_id = w + 1)
    struct SectorGeom {
        int label_id = 0;
        double a1_rad = 0.0; // leading (CCW in image coords) bounding spoke angle
        double a2_rad = 0.0; // trailing (CW in image coords) bounding spoke angle
        double mid_deg = 0.0;
        float t1x = 0.0f, t1y = 0.0f;
        float t2x = 0.0f, t2y = 0.0f;
        float n1x = 0.0f, n1y = 0.0f; // inward normal from spoke a1
        float n2x = 0.0f, n2y = 0.0f; // inward normal from spoke a2

        // Analytical rounded-corner fillet geometry (active when rc > 0.25)
        float rc = 0.0f;
        float rc2 = 0.0f;
        bool single_inner_tip = false;
        Point2f q1_out = {}, q2_out = {}, q1_in = {}, q2_in = {};
        float mo1x = 0.0f, mo1y = 0.0f; // wall-1 side normal of outer radius through q1_out
        float mo2x = 0.0f, mo2y = 0.0f; // wall-2 side normal of outer radius through q2_out
        float md1x = 0.0f, md1y = 0.0f; // wall-1 side normal of inner radius through q1_in
        float md2x = 0.0f, md2y = 0.0f; // wall-2 side normal of inner radius through q2_in
    };
    struct SpokeGeom {
        int label_id;
        double a_rad;
        float tx, ty;
        float nx, ny;
    };

    const float center_shift = std::hypot(divider_center.x - outer_center.x, divider_center.y - outer_center.y);
    float eff_rc = std::max(0.0f, cfg.corner_radius);
    if (eff_rc > 0.0f) {
        const float rc_max_rad = 0.5f * (r_outer_eff - r_in - center_shift - 1.0f);
        float rc_max = rc_max_rad;
        if (N >= 2) {
            const float sin_half = static_cast<float>(std::sin(0.5 * sector_deg * kDegToRad));
            const float rc_max_ang = (r_outer_eff - center_shift - 1.0f - (well_half_offset / sin_half)) / (1.0f + 1.0f / sin_half);
            rc_max = std::min(rc_max, rc_max_ang);
        }
        eff_rc = std::min(eff_rc, std::max(0.0f, rc_max));
        if (eff_rc < 0.25f) eff_rc = 0.0f;
    }

    std::vector<SectorGeom> sectors(static_cast<size_t>(n_wells));
    std::vector<SpokeGeom> spokes(static_cast<size_t>(n_wells));
    res.well_center_angles_deg.resize(static_cast<size_t>(n_wells), 0.0f);

    const int dir = cfg.clockwise ? 1 : -1;
    for (int w_idx = 0; w_idx < n_wells; ++w_idx) {
        const int raw_j = ((start_sector_idx + dir * w_idx) % n_wells + n_wells) % n_wells;
        const double a1_deg = static_cast<double>(angle_deg) + static_cast<double>(raw_j) * sector_deg;
        const double a2_deg = a1_deg + sector_deg;
        const double mid_deg = wrapAngleDeg(a1_deg + half_sector, 360.0);

        SectorGeom sg;
        sg.label_id = w_idx + 1;
        sg.a1_rad = a1_deg * kDegToRad;
        sg.a2_rad = a2_deg * kDegToRad;
        sg.mid_deg = mid_deg;
        sg.t1x = static_cast<float>(std::cos(sg.a1_rad));
        sg.t1y = static_cast<float>(std::sin(sg.a1_rad));
        sg.t2x = static_cast<float>(std::cos(sg.a2_rad));
        sg.t2y = static_cast<float>(std::sin(sg.a2_rad));
        // In image coords (+x right, +y down, angles CW):
        // spoke a1 -> clockwise-inward normal is (-sin(a1), cos(a1))
        // spoke a2 -> counter-clockwise-inward normal is (+sin(a2), -cos(a2))
        sg.n1x = -sg.t1y;
        sg.n1y = sg.t1x;
        sg.n2x = sg.t2y;
        sg.n2y = -sg.t2x;

        if (eff_rc > 0.0f && N >= 2) {
            sg.rc = eff_rc;
            sg.rc2 = eff_rc * eff_rc;
            const float h_in = well_half_offset + eff_rc;
            const Point2f o1_in{divider_center.x + h_in * sg.n1x, divider_center.y + h_in * sg.n1y};
            const Point2f o2_in{divider_center.x + h_in * sg.n2x, divider_center.y + h_in * sg.n2y};
            const Point2f t1{sg.t1x, sg.t1y};
            const Point2f t2{sg.t2x, sg.t2y};

            const float r_out_in = r_outer_eff - eff_rc;
            const float t1_out = rayCircleForwardT(o1_in, t1, outer_center, r_out_in);
            const float t2_out = rayCircleForwardT(o2_in, t2, outer_center, r_out_in);
            sg.q1_out = {o1_in.x + t1_out * sg.t1x, o1_in.y + t1_out * sg.t1y};
            sg.q2_out = {o2_in.x + t2_out * sg.t2x, o2_in.y + t2_out * sg.t2y};

            // Radial unit vectors from outer_center to q1_out and q2_out
            const float ro1_len = std::max(1e-6f, std::hypot(sg.q1_out.x - outer_center.x, sg.q1_out.y - outer_center.y));
            const float ro1x = (sg.q1_out.x - outer_center.x) / ro1_len;
            const float ro1y = (sg.q1_out.y - outer_center.y) / ro1_len;
            // CCW perpendicular (+ry, -rx) points toward wall 1; CW perpendicular (-ry, +rx) points toward wall 2
            sg.mo1x = ro1y;
            sg.mo1y = -ro1x;

            const float ro2_len = std::max(1e-6f, std::hypot(sg.q2_out.x - outer_center.x, sg.q2_out.y - outer_center.y));
            const float ro2x = (sg.q2_out.x - outer_center.x) / ro2_len;
            const float ro2y = (sg.q2_out.y - outer_center.y) / ro2_len;
            sg.mo2x = -ro2y;
            sg.mo2y = ro2x;

            const float r_in_out = r_in + eff_rc;
            const float t_arc = (r_in_out > h_in) ? std::sqrt(r_in_out * r_in_out - h_in * h_in) : 0.0f;
            const float t_vtx = h_in / static_cast<float>(std::tan(0.5 * (sg.a2_rad - sg.a1_rad)));
            if (t_vtx >= t_arc || r_in <= 1e-3f) {
                sg.single_inner_tip = true;
                sg.q1_in = {o1_in.x + t_vtx * sg.t1x, o1_in.y + t_vtx * sg.t1y};
                sg.q2_in = sg.q1_in;
            } else {
                sg.single_inner_tip = false;
                sg.q1_in = {o1_in.x + t_arc * sg.t1x, o1_in.y + t_arc * sg.t1y};
                sg.q2_in = {o2_in.x + t_arc * sg.t2x, o2_in.y + t_arc * sg.t2y};
                const float rd1_len = std::max(1e-6f, std::hypot(sg.q1_in.x - divider_center.x, sg.q1_in.y - divider_center.y));
                const float rd1x = (sg.q1_in.x - divider_center.x) / rd1_len;
                const float rd1y = (sg.q1_in.y - divider_center.y) / rd1_len;
                sg.md1x = rd1y;
                sg.md1y = -rd1x;

                const float rd2_len = std::max(1e-6f, std::hypot(sg.q2_in.x - divider_center.x, sg.q2_in.y - divider_center.y));
                const float rd2x = (sg.q2_in.x - divider_center.x) / rd2_len;
                const float rd2y = (sg.q2_in.y - divider_center.y) / rd2_len;
                sg.md2x = -rd2y;
                sg.md2y = rd2x;
            }
        }

        sectors[static_cast<size_t>(w_idx)] = sg;
        res.well_center_angles_deg[static_cast<size_t>(w_idx)] = static_cast<float>(mid_deg);

        // Divider spoke k = leading spoke of well k (when clockwise; trailing when CCW)
        // Guarantees well k is flanked by divider k and divider ((k % n_wells) + 1) when clockwise!
        const double sp_deg = cfg.clockwise ? a1_deg : a2_deg;
        SpokeGeom sp;
        sp.label_id = w_idx + 1;
        sp.a_rad = sp_deg * kDegToRad;
        sp.tx = static_cast<float>(std::cos(sp.a_rad));
        sp.ty = static_cast<float>(std::sin(sp.a_rad));
        sp.nx = -sp.ty;
        sp.ny = sp.tx;
        spokes[static_cast<size_t>(w_idx)] = sp;
    }

    // Step 2: Rasterize well_labels, divider_labels, and exterior_donut_mask in a single fast pass
    res.well_labels = LabelImageI32(width, height, 0);
    res.divider_labels = LabelImageI32(width, height, 0);
    res.exterior_donut_mask = MaskU8(width, height, 0);

    const float r_out2 = r_outer_eff * r_outer_eff;
    const float r_in2 = r_in * r_in;
    const float ext_r1 = outer_radius + std::max(0.0f, cfg.ext_donut_gap_px);
    const float ext_r2 = ext_r1 + std::max(1.0f, cfg.ext_donut_width_px);
    const float ext_r1_2 = ext_r1 * ext_r1;
    const float ext_r2_2 = ext_r2 * ext_r2;

    for (int y = 0; y < height; ++y) {
        int32_t* wrow = res.well_labels.row(y);
        int32_t* drow = res.divider_labels.row(y);
        uint8_t* erow = res.exterior_donut_mask.row(y);
        const float dy_o = static_cast<float>(y) - outer_center.y;
        const float dy_d = static_cast<float>(y) - divider_center.y;
        for (int x = 0; x < width; ++x) {
            const float dx_o = static_cast<float>(x) - outer_center.x;
            const float ro2 = dx_o * dx_o + dy_o * dy_o;
            if (ro2 >= ext_r1_2 && ro2 <= ext_r2_2) {
                erow[x] = 1;
                continue;
            }
            if (ro2 > r_out2) continue;

            const float dx_d = static_cast<float>(x) - divider_center.x;
            const float rd2 = dx_d * dx_d + dy_d * dy_d;
            if (rd2 < r_in2) continue;

            // Check well sectors (with exact analytical corner rounding when sg.rc > 0)
            int hit_well = 0;
            for (const auto& sg : sectors) {
                const float d1 = dx_d * sg.n1x + dy_d * sg.n1y;
                if (N == 1) {
                    if (d1 >= well_half_offset) {
                        hit_well = sg.label_id;
                        break;
                    }
                } else {
                    const float d2 = dx_d * sg.n2x + dy_d * sg.n2y;
                    if (d1 >= well_half_offset && d2 >= well_half_offset) {
                        bool in_rounded = true;
                        if (sg.rc > 0.0f) {
                            const float px = static_cast<float>(x);
                            const float py = static_cast<float>(y);
                            // Outer corner 1
                            {
                                const float ux = px - sg.q1_out.x;
                                const float uy = py - sg.q1_out.y;
                                if ((ux * sg.t1x + uy * sg.t1y) > 0.0f && (ux * sg.mo1x + uy * sg.mo1y) > 0.0f) {
                                    if (ux * ux + uy * uy > sg.rc2) in_rounded = false;
                                }
                            }
                            // Outer corner 2
                            if (in_rounded) {
                                const float ux = px - sg.q2_out.x;
                                const float uy = py - sg.q2_out.y;
                                if ((ux * sg.t2x + uy * sg.t2y) > 0.0f && (ux * sg.mo2x + uy * sg.mo2y) > 0.0f) {
                                    if (ux * ux + uy * uy > sg.rc2) in_rounded = false;
                                }
                            }
                            // Inner corner(s)
                            if (in_rounded) {
                                if (sg.single_inner_tip) {
                                    const float ux = px - sg.q1_in.x;
                                    const float uy = py - sg.q1_in.y;
                                    if ((ux * sg.t1x + uy * sg.t1y) < 0.0f && (ux * sg.t2x + uy * sg.t2y) < 0.0f) {
                                        if (ux * ux + uy * uy > sg.rc2) in_rounded = false;
                                    }
                                } else {
                                    {
                                        const float ux = px - sg.q1_in.x;
                                        const float uy = py - sg.q1_in.y;
                                        if ((ux * sg.t1x + uy * sg.t1y) < 0.0f && (ux * sg.md1x + uy * sg.md1y) > 0.0f) {
                                            if (ux * ux + uy * uy > sg.rc2) in_rounded = false;
                                        }
                                    }
                                    if (in_rounded) {
                                        const float ux = px - sg.q2_in.x;
                                        const float uy = py - sg.q2_in.y;
                                        if ((ux * sg.t2x + uy * sg.t2y) < 0.0f && (ux * sg.md2x + uy * sg.md2y) > 0.0f) {
                                            if (ux * ux + uy * uy > sg.rc2) in_rounded = false;
                                        }
                                    }
                                }
                            }
                        }
                        if (in_rounded) {
                            hit_well = sg.label_id;
                        }
                        break;
                    }
                }
            }
            if (hit_well > 0) {
                wrow[x] = hit_well;
                continue;
            }

            // Check divider spokes
            for (const auto& sp : spokes) {
                const float along = dx_d * sp.tx + dy_d * sp.ty;
                if (along <= 0.0f) continue;
                const float perp = std::abs(dx_d * sp.nx + dy_d * sp.ny);
                if (perp <= div_half_width) {
                    drow[x] = sp.label_id;
                    break;
                }
            }
        }
    }

    // Step 3: Build analytical closed polygon ROIs for each well (including smooth circular fillets when rc > 0) and each divider spoke
    const char* well_palette[6] = {"#22c55e", "#38bdf8", "#f59e0b", "#a855f7", "#ec4899", "#14b8a6"};

    auto appendArcCW = [](std::vector<Point2f>& pts, Point2f ctr, float rad, double a_start, double a_end, int n_seg, bool include_start) {
        while (a_end < a_start) a_end += kTwoPi;
        const int i0 = include_start ? 0 : 1;
        for (int i = i0; i <= n_seg; ++i) {
            const double phi = a_start + (a_end - a_start) * static_cast<double>(i) / static_cast<double>(n_seg);
            pts.push_back({ctr.x + rad * static_cast<float>(std::cos(phi)),
                           ctr.y + rad * static_cast<float>(std::sin(phi))});
        }
    };
    auto appendArcCCW = [](std::vector<Point2f>& pts, Point2f ctr, float rad, double a_start, double a_end, int n_seg, bool include_start) {
        while (a_end > a_start) a_end -= kTwoPi;
        const int i0 = include_start ? 0 : 1;
        for (int i = i0; i <= n_seg; ++i) {
            const double phi = a_start + (a_end - a_start) * static_cast<double>(i) / static_cast<double>(n_seg);
            pts.push_back({ctr.x + rad * static_cast<float>(std::cos(phi)),
                           ctr.y + rad * static_cast<float>(std::sin(phi))});
        }
    };

    for (const auto& sg : sectors) {
        Roi roi;
        roi.id = sg.label_id;
        roi.kind = RoiKind::Polygon;
        roi.label = "well_" + std::to_string(sg.label_id);
        roi.role = "well";
        roi.color_hex = well_palette[(sg.label_id - 1) % 6];

        if (sg.rc > 0.0f && N >= 2) {
            const float rc = sg.rc;
            // Tangency angles around each fillet center:
            // Wall-1 outward normal (pointing from q1 to wall 1) is -n1
            const double ang_w1 = std::atan2(-sg.n1y, -sg.n1x);
            // Wall-2 outward normal (pointing from q2 to wall 2) is -n2
            const double ang_w2 = std::atan2(-sg.n2y, -sg.n2x);
            // Outer arc tangent directions (pointing outward from outer_center through q_out)
            const double ang_o1 = std::atan2(sg.q1_out.y - outer_center.y, sg.q1_out.x - outer_center.x);
            const double ang_o2 = std::atan2(sg.q2_out.y - outer_center.y, sg.q2_out.x - outer_center.x);

            const int n_fillet = 6;
            const int n_outer_arc = 14;
            const int n_inner_arc = 8;

            // 1) Outer-corner-1 fillet: CW from wall-1 tangent (ang_w1) to outer-arc tangent (ang_o1)
            appendArcCW(roi.points, sg.q1_out, rc, ang_w1, ang_o1, n_fillet, true);
            // 2) Outer circular arc: CW from ang_o1 to ang_o2 around outer_center
            appendArcCW(roi.points, outer_center, r_outer_eff, ang_o1, ang_o2, n_outer_arc, false);
            // 3) Outer-corner-2 fillet: CW from outer-arc tangent (ang_o2) to wall-2 tangent (ang_w2)
            appendArcCW(roi.points, sg.q2_out, rc, ang_o2, ang_w2, n_fillet, false);
            // 4) Inner corner(s):
            if (sg.single_inner_tip) {
                // Single rounded tip: CW from wall-2 tangent (ang_w2) to wall-1 tangent (ang_w1)
                appendArcCW(roi.points, sg.q1_in, rc, ang_w2, ang_w1, n_fillet + 2, true);
            } else {
                // Inner arc tangent directions (pointing inward from q_in toward divider_center)
                const double ang_d2_in = std::atan2(divider_center.y - sg.q2_in.y, divider_center.x - sg.q2_in.x);
                const double ang_d1_in = std::atan2(divider_center.y - sg.q1_in.y, divider_center.x - sg.q1_in.x);
                const double phi2_in = std::atan2(sg.q2_in.y - divider_center.y, sg.q2_in.x - divider_center.x);
                const double phi1_in = std::atan2(sg.q1_in.y - divider_center.y, sg.q1_in.x - divider_center.x);

                // Inner-corner-2 fillet: CW from wall-2 tangent (ang_w2) to inner-arc tangent (ang_d2_in)
                appendArcCW(roi.points, sg.q2_in, rc, ang_w2, ang_d2_in, n_fillet, true);
                // Inner circular arc: CCW from phi2_in back to phi1_in around divider_center
                appendArcCCW(roi.points, divider_center, r_in, phi2_in, phi1_in, n_inner_arc, false);
                // Inner-corner-1 fillet: CW from inner-arc tangent (ang_d1_in) back to wall-1 tangent (ang_w1)
                appendArcCW(roi.points, sg.q1_in, rc, ang_d1_in, ang_w1, n_fillet, false);
            }
        } else {
            // Sharp-corner analytical polygon
            const Point2f t1{sg.t1x, sg.t1y};
            const Point2f t2{sg.t2x, sg.t2y};
            const Point2f o1{divider_center.x + well_half_offset * sg.n1x, divider_center.y + well_half_offset * sg.n1y};
            const Point2f o2{divider_center.x + well_half_offset * sg.n2x, divider_center.y + well_half_offset * sg.n2y};

            float t1_in = (r_in > well_half_offset) ? std::sqrt(r_in * r_in - well_half_offset * well_half_offset) : 0.0f;
            float t2_in = t1_in;
            if (N >= 2) {
                const float t_vertex = well_half_offset / static_cast<float>(std::tan(0.5 * (sg.a2_rad - sg.a1_rad)));
                if (t_vertex > t1_in) {
                    t1_in = t_vertex;
                    t2_in = t_vertex;
                }
            }
            const float t1_out = rayCircleForwardT(o1, t1, outer_center, r_outer_eff);
            const float t2_out = rayCircleForwardT(o2, t2, outer_center, r_outer_eff);

            if (t1_out > t1_in && t2_out > t2_in) {
                const Point2f p1_in{o1.x + t1_in * t1.x, o1.y + t1_in * t1.y};
                const Point2f p1_out{o1.x + t1_out * t1.x, o1.y + t1_out * t1.y};
                const Point2f p2_out{o2.x + t2_out * t2.x, o2.y + t2_out * t2.y};
                const Point2f p2_in{o2.x + t2_in * t2.x, o2.y + t2_in * t2.y};

                const double phi1_out = std::atan2(p1_out.y - outer_center.y, p1_out.x - outer_center.x);
                double phi2_out = std::atan2(p2_out.y - outer_center.y, p2_out.x - outer_center.x);
                while (phi2_out <= phi1_out) phi2_out += kTwoPi;
                const int n_arc = 16;
                roi.points.push_back(p1_in);
                for (int i = 0; i <= n_arc; ++i) {
                    const double phi = phi1_out + (phi2_out - phi1_out) * static_cast<double>(i) / static_cast<double>(n_arc);
                    roi.points.push_back({
                        outer_center.x + r_outer_eff * static_cast<float>(std::cos(phi)),
                        outer_center.y + r_outer_eff * static_cast<float>(std::sin(phi))
                    });
                }
                if (r_in > 1e-3f && std::hypot(p2_in.x - p1_in.x, p2_in.y - p1_in.y) > 1.0f) {
                    const double phi1_in = std::atan2(p1_in.y - divider_center.y, p1_in.x - divider_center.x);
                    double phi2_in = std::atan2(p2_in.y - divider_center.y, p2_in.x - divider_center.x);
                    while (phi2_in <= phi1_in) phi2_in += kTwoPi;
                    const int n_in = 10;
                    for (int i = 0; i < n_in; ++i) {
                        const double phi = phi2_in - (phi2_in - phi1_in) * static_cast<double>(i) / static_cast<double>(n_in);
                        roi.points.push_back({
                            divider_center.x + r_in * static_cast<float>(std::cos(phi)),
                            divider_center.y + r_in * static_cast<float>(std::sin(phi))
                        });
                    }
                } else {
                    roi.points.push_back(p2_in);
                }
            }
        }
        res.well_rois.push_back(std::move(roi));
    }

    for (const auto& sp : spokes) {
        Roi roi;
        roi.id = sp.label_id;
        roi.kind = RoiKind::Polygon;
        roi.label = "divider_" + std::to_string(sp.label_id);
        roi.role = "divider";
        roi.color_hex = "#94a3b8";
        roi.dashed = true;

        const Point2f dir_t{sp.tx, sp.ty};
        const Point2f p_neg{divider_center.x - div_half_width * sp.nx, divider_center.y - div_half_width * sp.ny};
        const Point2f p_pos{divider_center.x + div_half_width * sp.nx, divider_center.y + div_half_width * sp.ny};
        const float t_in = (r_in > div_half_width) ? std::sqrt(r_in * r_in - div_half_width * div_half_width) : 0.0f;
        const float t_out_neg = rayCircleForwardT(p_neg, dir_t, outer_center, r_outer_eff);
        const float t_out_pos = rayCircleForwardT(p_pos, dir_t, outer_center, r_outer_eff);
        if (t_out_neg > t_in && t_out_pos > t_in) {
            roi.points = {
                {p_neg.x + t_in * sp.tx, p_neg.y + t_in * sp.ty},
                {p_neg.x + t_out_neg * sp.tx, p_neg.y + t_out_neg * sp.ty},
                {p_pos.x + t_out_pos * sp.tx, p_pos.y + t_out_pos * sp.ty},
                {p_pos.x + t_in * sp.tx, p_pos.y + t_in * sp.ty}
            };
        }
        res.divider_rois.push_back(std::move(roi));
    }

    res.valid = true;
    res.n_wells = n_wells;
    return res;
}

} // namespace tools
} // namespace fia
