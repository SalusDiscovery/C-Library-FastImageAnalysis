#include "fia/tools/snap_engine.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fia {
namespace tools {

namespace {

constexpr float kPi = 3.14159265358979323846f;

inline float clampf(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int clampi(int v, int lo, int hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int wrapIdx(int i, int n) {
    int r = i % n;
    return (r < 0) ? (r + n) : r;
}

inline Point2f mapRectToImg(Point2f p, const Homography3x3* H) {
    return (H && H->valid) ? H->map(p) : p;
}

// Analytical 2x2 Jacobian of projective Homography3x3 at rectified point p = (u, v).
void homographyJacobian(const Homography3x3& H, Point2f p,
                        float& j00, float& j01, float& j10, float& j11) {
    const double u = static_cast<double>(p.x);
    const double v = static_cast<double>(p.y);
    const double w = H.h[6] * u + H.h[7] * v + H.h[8];
    const double inv_w = (std::abs(w) > 1e-12) ? (1.0 / w) : 1.0;
    const double xp = (H.h[0] * u + H.h[1] * v + H.h[2]) * inv_w;
    const double yp = (H.h[3] * u + H.h[4] * v + H.h[5]) * inv_w;
    j00 = static_cast<float>((H.h[0] - H.h[6] * xp) * inv_w);
    j01 = static_cast<float>((H.h[1] - H.h[7] * xp) * inv_w);
    j10 = static_cast<float>((H.h[3] - H.h[6] * yp) * inv_w);
    j11 = static_cast<float>((H.h[4] - H.h[7] * yp) * inv_w);
}

SnapRegionModel finalizeRegionModel(const std::vector<float>& vals,
                                    const std::vector<float>& grads,
                                    const SnapEngineParams& params) {
    SnapRegionModel m;
    if (vals.empty()) return m;

    m.median_val = snapMedianOf(vals);
    std::vector<float> devs(vals.size());
    for (size_t i = 0; i < vals.size(); ++i) devs[i] = std::abs(vals[i] - m.median_val);
    m.sigma_val = std::max(1.0f, 1.4826f * snapMedianOf(devs));
    m.grad_noise = grads.empty() ? 0.0f : snapMedianOf(grads);

    const float intensity_scale = std::max(80.0f, std::abs(m.median_val));
    float eth = params.min_edge_strength;
    if (params.adaptive_noise) {
        eth = std::max(eth, params.noise_mult * m.grad_noise);
    }
    if (params.input_mode == EdgeInputMode::RawIntensity) {
        eth = std::max(eth, params.intensity_edge_frac * intensity_scale);
    }
    m.eff_edge_thresh = eth;

    m.eff_step_thresh = (params.input_mode == EdgeInputMode::RawIntensity)
                            ? std::max({params.min_step_contrast,
                                        params.intensity_step_frac * intensity_scale,
                                        2.2f * m.sigma_val})
                            : 0.0f;
    m.region_tol = std::max(m.eff_step_thresh * 1.15f, params.region_sigma_mult * m.sigma_val);
    return m;
}

} // namespace

float snapMedianOf(std::vector<float> v) {
    if (v.empty()) return 0.0f;
    const size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + static_cast<ptrdiff_t>(mid), v.end());
    return v[mid];
}

float snapSoftSaturate(float x, float e_sat) {
    if (x <= 0.0f) return 0.0f;
    if (e_sat <= 1e-4f) return x;
    const float r = x / e_sat;
    return x / std::sqrt(1.0f + r * r);
}

float snapProjectPolarity(float signed_migration_grad, EdgePolarity polarity) {
    switch (polarity) {
        case EdgePolarity::StartAny:   return std::abs(signed_migration_grad);
        case EdgePolarity::StartLight: return std::max(0.0f, -signed_migration_grad); // light -> darker
        case EdgePolarity::StartDark:  return std::max(0.0f,  signed_migration_grad); // dark -> lighter
    }
    return std::abs(signed_migration_grad);
}

float snapRobustWeight(float r, RobustWeightMode mode, float delta, float power_p) {
    const float d = std::max(1e-4f, delta);
    const float ar = std::abs(r);
    const float u = ar / d;
    switch (mode) {
        case RobustWeightMode::Huber:
            return (ar <= d) ? 1.0f : (d / ar);
        case RobustWeightMode::Cauchy:
            return 1.0f / (1.0f + u * u);
        case RobustWeightMode::GeneralizedPower: {
            const float p = std::max(0.5f, power_p);
            return 1.0f / (1.0f + std::pow(u, p));
        }
        case RobustWeightMode::TukeyBiweight: {
            if (u >= 1.0f) return 0.0f;
            const float t = 1.0f - u * u;
            return t * t;
        }
    }
    return 1.0f;
}

void snapEvalCatmullRom1D(const std::vector<float>& arr, float idx,
                          float& val, float& d1, float& d2) {
    const int n = static_cast<int>(arr.size());
    if (n <= 0) { val = d1 = d2 = 0.0f; return; }
    if (n == 1) { val = arr[0]; d1 = d2 = 0.0f; return; }
    const float x = clampf(idx, 0.0f, static_cast<float>(n - 1));
    const int i1 = std::min(n - 2, std::max(0, static_cast<int>(std::floor(x))));
    const int i0 = std::max(0, i1 - 1);
    const int i2 = i1 + 1;
    const int i3 = std::min(n - 1, i1 + 2);
    const float t = x - static_cast<float>(i1);
    const float p0 = arr[static_cast<size_t>(i0)];
    const float p1 = arr[static_cast<size_t>(i1)];
    const float p2 = arr[static_cast<size_t>(i2)];
    const float p3 = arr[static_cast<size_t>(i3)];
    const float a0 = -0.5f * p0 + 1.5f * p1 - 1.5f * p2 + 0.5f * p3;
    const float a1 =  1.0f * p0 - 2.5f * p1 + 2.0f * p2 - 0.5f * p3;
    const float a2 = -0.5f * p0 + 0.5f * p2;
    const float a3 =  p1;
    val = ((a0 * t + a1) * t + a2) * t + a3;
    d1  = (3.0f * a0 * t + 2.0f * a1) * t + a2;
    d2  = 6.0f * a0 * t + 2.0f * a1;
}

float snapEvalLinear1D(const std::vector<float>& arr, float idx) {
    const int n = static_cast<int>(arr.size());
    if (n <= 0) return 0.0f;
    const float x = clampf(idx, 0.0f, static_cast<float>(n - 1));
    const int i0 = static_cast<int>(std::floor(x));
    const int i1 = std::min(n - 1, i0 + 1);
    const float t = x - static_cast<float>(i0);
    return arr[static_cast<size_t>(i0)] * (1.0f - t) + arr[static_cast<size_t>(i1)] * t;
}

float sampleFieldNormalGradRect(const GradientField2D& field,
                                Point2f p_rect,
                                Point2f unit_normal_rect,
                                const Homography3x3* H) {
    if (!H || !H->valid) {
        return field.sampleNormalGrad(p_rect.x, p_rect.y, unit_normal_rect);
    }
    const Point2f p_img = H->map(p_rect);
    const Point2f g_img = field.sampleGrad(p_img.x, p_img.y);
    float j00, j01, j10, j11;
    homographyJacobian(*H, p_rect, j00, j01, j10, j11);
    // Push rectified normal forward to image space and normalize so gradient stays in intensity / image_px
    const float vx = j00 * unit_normal_rect.x + j01 * unit_normal_rect.y;
    const float vy = j10 * unit_normal_rect.x + j11 * unit_normal_rect.y;
    const float vlen = std::hypot(vx, vy);
    if (vlen <= 1e-6f) return 0.0f;
    return (g_img.x * vx + g_img.y * vy) / vlen;
}

Point2f sampleFieldGradRect(const GradientField2D& field,
                            Point2f p_rect,
                            const Homography3x3* H) {
    if (!H || !H->valid) {
        return field.sampleGrad(p_rect.x, p_rect.y);
    }
    const Point2f p_img = H->map(p_rect);
    const Point2f g_img = field.sampleGrad(p_img.x, p_img.y);
    float j00, j01, j10, j11;
    homographyJacobian(*H, p_rect, j00, j01, j10, j11);
    const float det = std::abs(j00 * j11 - j01 * j10);
    const float inv_scale = (det > 1e-10f) ? (1.0f / std::sqrt(det)) : 1.0f;
    return {
        (j00 * g_img.x + j10 * g_img.y) * inv_scale,
        (j01 * g_img.x + j11 * g_img.y) * inv_scale
    };
}

float sampleFieldSmoothRect(const GradientField2D& field,
                            Point2f p_rect,
                            const Homography3x3* H) {
    const Point2f p_img = mapRectToImg(p_rect, H);
    return field.sampleSmooth(p_img.x, p_img.y);
}

Rect computePaddedCircleROI(const ImageF32& img,
                            Point2f center_rect,
                            float radius_rect,
                            float margin_px,
                            const Homography3x3* H) {
    if (img.empty()) return {};
    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float max_x = -std::numeric_limits<float>::max();
    float max_y = -std::numeric_limits<float>::max();

    const int n_pts = (H && H->valid) ? 16 : 4;
    for (int i = 0; i < n_pts; ++i) {
        const float th = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(n_pts);
        const Point2f p = mapRectToImg({center_rect.x + radius_rect * std::cos(th),
                                        center_rect.y + radius_rect * std::sin(th)}, H);
        min_x = std::min(min_x, p.x);
        min_y = std::min(min_y, p.y);
        max_x = std::max(max_x, p.x);
        max_y = std::max(max_y, p.y);
    }
    const int x0 = clampi(static_cast<int>(std::floor(min_x - margin_px)), 0, img.width - 1);
    const int y0 = clampi(static_cast<int>(std::floor(min_y - margin_px)), 0, img.height - 1);
    const int x1 = clampi(static_cast<int>(std::ceil(max_x + margin_px)) + 1, x0 + 1, img.width);
    const int y1 = clampi(static_cast<int>(std::ceil(max_y + margin_px)) + 1, y0 + 1, img.height);
    return {x0, y0, x1 - x0, y1 - y0};
}

Rect computePaddedPolygonROI(const ImageF32& img,
                             const std::vector<Point2f>& poly_rect,
                             float margin_rect,
                             float margin_px,
                             const Homography3x3* H) {
    if (img.empty() || poly_rect.empty()) return {};
    float r_min_x = std::numeric_limits<float>::max();
    float r_min_y = std::numeric_limits<float>::max();
    float r_max_x = -std::numeric_limits<float>::max();
    float r_max_y = -std::numeric_limits<float>::max();
    for (const auto& p : poly_rect) {
        r_min_x = std::min(r_min_x, p.x);
        r_min_y = std::min(r_min_y, p.y);
        r_max_x = std::max(r_max_x, p.x);
        r_max_y = std::max(r_max_y, p.y);
    }
    const Point2f corners[4] = {
        {r_min_x - margin_rect, r_min_y - margin_rect},
        {r_max_x + margin_rect, r_min_y - margin_rect},
        {r_max_x + margin_rect, r_max_y + margin_rect},
        {r_min_x - margin_rect, r_max_y + margin_rect}
    };
    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float max_x = -std::numeric_limits<float>::max();
    float max_y = -std::numeric_limits<float>::max();
    for (const auto& c : corners) {
        const Point2f p = mapRectToImg(c, H);
        min_x = std::min(min_x, p.x);
        min_y = std::min(min_y, p.y);
        max_x = std::max(max_x, p.x);
        max_y = std::max(max_y, p.y);
    }
    const int x0 = clampi(static_cast<int>(std::floor(min_x - margin_px)), 0, img.width - 1);
    const int y0 = clampi(static_cast<int>(std::floor(min_y - margin_px)), 0, img.height - 1);
    const int x1 = clampi(static_cast<int>(std::ceil(max_x + margin_px)) + 1, x0 + 1, img.width);
    const int y1 = clampi(static_cast<int>(std::ceil(max_y + margin_px)) + 1, y0 + 1, img.height);
    return {x0, y0, x1 - x0, y1 - y0};
}

SnapRegionModel estimateDiskRegionModel(const GradientField2D& field,
                                        Point2f center_rect,
                                        float disk_radius,
                                        const SnapEngineParams& params,
                                        const Homography3x3* H) {
    const float rad = std::max(1.5f, disk_radius);
    const float step = std::max(0.5f, std::min(1.0f, rad * 0.25f));
    const int ng = std::max(2, static_cast<int>(std::ceil(rad / step)));

    std::vector<float> vals;
    std::vector<float> grads;
    vals.reserve(static_cast<size_t>((2 * ng + 1) * (2 * ng + 1)));
    grads.reserve(vals.capacity());

    for (int dy = -ng; dy <= ng; ++dy) {
        for (int dx = -ng; dx <= ng; ++dx) {
            const float ox = static_cast<float>(dx) * step;
            const float oy = static_cast<float>(dy) * step;
            if (ox * ox + oy * oy > rad * rad) continue;
            const Point2f p = {center_rect.x + ox, center_rect.y + oy};
            const float sv = sampleFieldSmoothRect(field, p, H);
            vals.push_back(sv);
            if (params.input_mode == EdgeInputMode::RawIntensity) {
                const Point2f g = sampleFieldGradRect(field, p, H);
                grads.push_back(std::hypot(g.x, g.y));
            } else {
                grads.push_back(std::max(0.0f, sv));
            }
        }
    }
    return finalizeRegionModel(vals, grads, params);
}

SnapRegionModel estimateRingRegionModel(const GradientField2D& field,
                                        Point2f center_rect,
                                        float outer_radius,
                                        float ring_width,
                                        const SnapEngineParams& params,
                                        const Homography3x3* H) {
    const float r_hi = std::max(2.0f, outer_radius);
    const float rw = clampf(ring_width, 1.0f, 0.35f * r_hi);
    const int n_ang = 48;
    const int n_rad = 3;

    std::vector<float> vals;
    std::vector<float> grads;
    vals.reserve(static_cast<size_t>(n_ang * n_rad));
    grads.reserve(vals.capacity());

    for (int m = 0; m < n_ang; ++m) {
        const float th = (2.0f * kPi * static_cast<float>(m)) / static_cast<float>(n_ang);
        const float ct = std::cos(th), st = std::sin(th);
        for (int ir = 0; ir < n_rad; ++ir) {
            const float frac = static_cast<float>(ir) / static_cast<float>(std::max(1, n_rad - 1));
            const float r = r_hi - frac * rw;
            const Point2f p = {center_rect.x + r * ct, center_rect.y + r * st};
            const float sv = sampleFieldSmoothRect(field, p, H);
            vals.push_back(sv);
            if (params.input_mode == EdgeInputMode::RawIntensity) {
                const Point2f g = sampleFieldGradRect(field, p, H);
                grads.push_back(std::hypot(g.x, g.y));
            } else {
                grads.push_back(std::max(0.0f, sv));
            }
        }
    }
    return finalizeRegionModel(vals, grads, params);
}

SnapRegionModel estimatePerimeterRegionModel(const GradientField2D& field,
                                             const std::vector<Point2f>& poly_rect,
                                             const SnapEngineParams& params,
                                             const Homography3x3* H) {
    std::vector<float> vals;
    std::vector<float> grads;
    const int n = static_cast<int>(poly_rect.size());
    if (n < 3) return {};
    vals.reserve(static_cast<size_t>(n * 2));
    grads.reserve(vals.capacity());
    for (int i = 0; i < n; ++i) {
        const Point2f& a = poly_rect[static_cast<size_t>(i)];
        const Point2f& b = poly_rect[static_cast<size_t>((i + 1) % n)];
        for (int s = 0; s < 2; ++s) {
            const float t = (s == 0) ? 0.0f : 0.5f;
            const Point2f p = {a.x * (1.0f - t) + b.x * t, a.y * (1.0f - t) + b.y * t};
            const float sv = sampleFieldSmoothRect(field, p, H);
            vals.push_back(sv);
            if (params.input_mode == EdgeInputMode::RawIntensity) {
                const Point2f g = sampleFieldGradRect(field, p, H);
                grads.push_back(std::hypot(g.x, g.y));
            } else {
                grads.push_back(std::max(0.0f, sv));
            }
        }
    }
    return finalizeRegionModel(vals, grads, params);
}

std::vector<uint8_t> precomputeSustainedStepMask1D(const std::vector<float>& smooth_prof,
                                                   float step_v,
                                                   const SnapEngineParams& params,
                                                   const SnapRegionModel& model,
                                                   bool outward) {
    const int n = static_cast<int>(smooth_prof.size());
    if (params.input_mode == EdgeInputMode::PreFilteredEdge) {
        return std::vector<uint8_t>(static_cast<size_t>(n), 1u);
    }
    std::vector<uint8_t> ok(static_cast<size_t>(n), 0u);
    if (n <= 2) return ok;

    std::vector<float> pref(static_cast<size_t>(n + 1), 0.0f);
    for (int i = 0; i < n; ++i) {
        pref[static_cast<size_t>(i + 1)] = pref[static_cast<size_t>(i)] + smooth_prof[static_cast<size_t>(i)];
    }

    const int lo = std::max(1, static_cast<int>(std::round(params.outer_step_lo / step_v)));
    const int hi = std::max(lo + 1, static_cast<int>(std::round(params.outer_step_hi / step_v)));

    for (int i = 0; i < n; ++i) {
        const int in_a = std::max(0, i - hi);
        const int in_b = std::min(n - 1, i - lo);
        const int out_a = std::max(0, i + lo);
        const int out_b = std::min(n - 1, i + hi);
        if (in_b < in_a || out_b < out_a) continue;

        const float inner_val = (pref[static_cast<size_t>(in_b + 1)] - pref[static_cast<size_t>(in_a)]) /
                                static_cast<float>(in_b - in_a + 1);
        const float outer_val = (pref[static_cast<size_t>(out_b + 1)] - pref[static_cast<size_t>(out_a)]) /
                                static_cast<float>(out_b - out_a + 1);
        // Intensity change moving along the migration direction (start -> target)
        const float diff_mig = outward ? (outer_val - inner_val) : (inner_val - outer_val);
        float signed_step = 0.0f;
        switch (params.polarity) {
            case EdgePolarity::StartAny:   signed_step = std::abs(diff_mig); break;
            case EdgePolarity::StartLight: signed_step = -diff_mig; break; // started light -> target darker
            case EdgePolarity::StartDark:  signed_step =  diff_mig; break; // started dark  -> target lighter
        }
        if (signed_step >= model.eff_step_thresh) ok[static_cast<size_t>(i)] = 1u;
    }
    return ok;
}

RadonRidgeHit scanCyclicLocalRadonRidge(const std::vector<std::vector<float>>& e_raw,
                                        const std::vector<std::vector<float>>& e_sat,
                                        const std::vector<std::vector<uint8_t>>& step_ok,
                                        int center_station,
                                        int win_half,
                                        const float* slopes,
                                        int num_slopes,
                                        int iv_start,
                                        int iv_end,
                                        int sweep_dir,
                                        float step_v,
                                        float sat_thresh,
                                        const SnapEngineParams& params,
                                        const SnapRegionModel& model) {
    RadonRidgeHit hit;
    const int M = static_cast<int>(e_raw.size());
    if (M <= 0 || e_raw[0].size() < 3) return hit;
    const int n_v = static_cast<int>(e_raw[0].size());
    const int dir = (sweep_dir >= 0) ? 1 : -1;
    const int look_steps = std::max(3, static_cast<int>(std::ceil(2.2f / std::max(0.1f, step_v))));

    auto evalAt = [&](int iv, float& out_u, int& out_st) -> float {
        float best_sc = 0.0f;
        float best_u = 0.0f;
        int best_st = 0;
        for (int si = 0; si < num_slopes; ++si) {
            const float sl = slopes[si];
            float acc = 0.0f;
            float wsum = 0.0f;
            int sup = 0;
            int step_sup = 0;
            int vcnt = 0;
            for (int o = -win_half; o <= win_half; ++o) {
                const int jm = wrapIdx(center_station + o, M);
                const float vi = static_cast<float>(iv) + sl * static_cast<float>(o);
                if (vi < 1.0f || vi > static_cast<float>(n_v - 2)) continue;
                const float wn = 0.30f + 0.70f * std::cos(0.5f * kPi * static_cast<float>(o) /
                                                          static_cast<float>(win_half + 1));
                const float er = snapEvalLinear1D(e_raw[static_cast<size_t>(jm)], vi);
                const float es = snapEvalLinear1D(e_sat[static_cast<size_t>(jm)], vi);
                acc += wn * es;
                wsum += wn;
                ++vcnt;
                if (er >= model.eff_edge_thresh) ++sup;
                const int vi_i = clampi(static_cast<int>(std::round(vi)), 0, n_v - 1);
                if (step_ok[static_cast<size_t>(jm)][static_cast<size_t>(vi_i)]) ++step_sup;
            }
            if (vcnt == 0 || wsum <= 0.0f) continue;
            const float u = static_cast<float>(sup) / static_cast<float>(vcnt);
            const float sf = static_cast<float>(step_sup) / static_cast<float>(vcnt);
            const float sc = (acc / wsum) * (0.35f + 0.65f * u);
            if (sc > best_sc) {
                best_sc = sc;
                best_u = u;
                best_st = (sf >= params.min_uniformity) ? 1 : 0;
            }
        }
        out_u = best_u;
        out_st = best_st;
        return best_sc;
    };

    hit.best_iv_seen = iv_start;
    for (int iv = iv_start; (dir > 0) ? (iv <= iv_end) : (iv >= iv_end); iv += dir) {
        if (iv < 1 || iv >= n_v - 1) continue;
        float u = 0.0f;
        int st = 0;
        const float sc = evalAt(iv, u, st);
        if (sc > hit.max_env_seen) {
            hit.max_env_seen = sc;
            hit.best_iv_seen = iv;
        }
        if (u >= params.min_uniformity && st && sc >= sat_thresh) {
            int peak = iv;
            float best_sc = sc;
            float best_u = u;
            for (int step = 1; step <= look_steps; ++step) {
                const int t = iv + dir * step;
                if ((dir > 0 && t > iv_end) || (dir < 0 && t < iv_end)) break;
                if (t < 1 || t >= n_v - 1) break;
                float tu = 0.0f;
                int tst = 0;
                const float tsc = evalAt(t, tu, tst);
                if (tsc > best_sc) {
                    best_sc = tsc;
                    best_u = tu;
                    peak = t;
                } else if (tsc < 0.75f * best_sc) {
                    break;
                }
            }
            float du = 0.0f;
            int ds = 0;
            const float y0 = (peak > 1) ? evalAt(peak - 1, du, ds) : best_sc;
            const float y1 = best_sc;
            const float y2 = (peak + 1 < n_v - 1) ? evalAt(peak + 1, du, ds) : best_sc;
            float sub_i = static_cast<float>(peak);
            const float denom = y0 - 2.0f * y1 + y2;
            if (denom < -1e-6f) sub_i += clampf(0.5f * (y0 - y2) / denom, -0.5f, 0.5f);

            hit.found = true;
            hit.sub_idx = sub_i;
            hit.score = best_sc;
            hit.uniformity = best_u;
            return hit;
        }
    }
    return hit;
}

std::vector<StationNewtonTerm> buildStationNewtonTerms(const std::vector<std::vector<float>>& e_sat,
                                                       float v_min,
                                                       float step_v,
                                                       float idx_zero_f,
                                                       float search_half_band,
                                                       float ridge_sigma,
                                                       float sat_thresh,
                                                       const SnapEngineParams& params,
                                                       float* out_median_e) {
    const int M = static_cast<int>(e_sat.size());
    std::vector<StationNewtonTerm> terms(static_cast<size_t>(M));
    if (M <= 0 || e_sat[0].size() < 3) return terms;

    const int n_v = static_cast<int>(e_sat[0].size());
    const int idx_zero = clampi(static_cast<int>(std::round(idx_zero_f)), 2, n_v - 3);
    const int search_r = std::max(2, static_cast<int>(std::ceil(search_half_band / std::max(0.1f, step_v))));

    std::vector<float> st_d1(static_cast<size_t>(M), 0.0f);
    std::vector<float> st_d2(static_cast<size_t>(M), 0.0f);
    std::vector<float> valid_e;
    valid_e.reserve(static_cast<size_t>(M));

    for (int j = 0; j < M; ++j) {
        float e0 = 0.0f, d1_idx = 0.0f, d2_idx = 0.0f;
        snapEvalCatmullRom1D(e_sat[static_cast<size_t>(j)], idx_zero_f, e0, d1_idx, d2_idx);
        st_d1[static_cast<size_t>(j)] = d1_idx / step_v;
        st_d2[static_cast<size_t>(j)] = d2_idx / (step_v * step_v);

        const int lo = std::max(1, idx_zero - search_r);
        const int hi = std::min(n_v - 2, idx_zero + search_r);
        int best_i = idx_zero;
        float best_val = e_sat[static_cast<size_t>(j)][static_cast<size_t>(idx_zero)];
        for (int iv = lo; iv <= hi; ++iv) {
            const float v = e_sat[static_cast<size_t>(j)][static_cast<size_t>(iv)];
            if (v > best_val) {
                best_val = v;
                best_i = iv;
            }
        }
        float sub_i = static_cast<float>(best_i);
        if (best_i > 1 && best_i + 1 < n_v) {
            const float y0 = e_sat[static_cast<size_t>(j)][static_cast<size_t>(best_i - 1)];
            const float y1 = e_sat[static_cast<size_t>(j)][static_cast<size_t>(best_i)];
            const float y2 = e_sat[static_cast<size_t>(j)][static_cast<size_t>(best_i + 1)];
            const float den = y0 - 2.0f * y1 + y2;
            if (den < -1e-6f) sub_i += clampf(0.5f * (y0 - y2) / den, -0.5f, 0.5f);
        }
        terms[static_cast<size_t>(j)].peak_v = v_min + sub_i * step_v;
        terms[static_cast<size_t>(j)].peak_e = best_val;
        if (best_val > 0.5f * sat_thresh) valid_e.push_back(best_val);
    }

    const float med_e = valid_e.empty() ? std::max(1.0f, sat_thresh) : snapMedianOf(valid_e);
    if (out_median_e) *out_median_e = med_e;

    float mad_e = 0.25f * med_e;
    if (!valid_e.empty()) {
        std::vector<float> de(valid_e.size());
        for (size_t i = 0; i < valid_e.size(); ++i) de[i] = std::abs(valid_e[i] - med_e);
        mad_e = std::max(0.18f * med_e, 1.4826f * snapMedianOf(de));
    }

    const float sigma_r = std::max(0.6f, ridge_sigma);
    const float inv_sigma2 = 1.0f / (sigma_r * sigma_r);

    for (int j = 0; j < M; ++j) {
        auto& tm = terms[static_cast<size_t>(j)];
        const float w_rob = snapRobustWeight(tm.peak_v, params.robust_mode, params.robust_delta, params.robust_power_p);
        float w_cons = 1.0f;
        if (params.consistency_weighting) {
            const float z = std::abs(tm.peak_e - med_e) / (2.0f * mad_e);
            w_cons = clampf(1.0f / (1.0f + z * z), 0.15f, 1.0f);
        }
        const float support_gate = (tm.peak_e >= 0.40f * sat_thresh) ? 1.0f : 0.08f;
        const double wj = static_cast<double>(w_rob * w_cons * support_gate);

        const float d2 = st_d2[static_cast<size_t>(j)];
        const float d1 = st_d1[static_cast<size_t>(j)];
        if (d2 < -0.25f * med_e * inv_sigma2 && std::abs(tm.peak_v) <= 1.25f) {
            tm.weight_c = wj * static_cast<double>(-d2);
            tm.grad_g = wj * static_cast<double>(d1);
        } else {
            tm.weight_c = wj * static_cast<double>(std::max(1.0f, tm.peak_e) * inv_sigma2);
            tm.grad_g = tm.weight_c * static_cast<double>(tm.peak_v);
        }
    }
    return terms;
}

} // namespace tools
} // namespace fia
