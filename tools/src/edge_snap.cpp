#include "fia/tools/edge_snap.hpp"
#include "fia/tools/signal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace fia {
namespace tools {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

inline float clampf(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int clampi(int v, int lo, int hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float sampleBilinearClamped(const ImageF32& img, float x, float y) {
    const float fx = clampf(x, 0.0f, static_cast<float>(img.width - 1));
    const float fy = clampf(y, 0.0f, static_cast<float>(img.height - 1));
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const int x1 = std::min(x0 + 1, img.width - 1);
    const int y1 = std::min(y0 + 1, img.height - 1);
    const float ax = fx - static_cast<float>(x0);
    const float ay = fy - static_cast<float>(y0);
    const float v00 = img.at(x0, y0);
    const float v10 = img.at(x1, y0);
    const float v01 = img.at(x0, y1);
    const float v11 = img.at(x1, y1);
    return (1.0f - ax) * (1.0f - ay) * v00 + ax * (1.0f - ay) * v10 +
           (1.0f - ax) * ay * v01 + ax * ay * v11;
}

inline float softSaturate(float x, float e_sat) {
    if (x <= 0.0f) return 0.0f;
    if (e_sat <= 1e-4f) return x;
    const float r = x / e_sat;
    return x / std::sqrt(1.0f + r * r);
}

// C1-continuous Catmull-Rom cubic interpolation returning value, 1st, and 2nd derivative wrt grid index.
inline void evalCatmullRom1D(const std::vector<float>& arr, float idx,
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

inline float evalLinear1D(const std::vector<float>& arr, float idx) {
    const int n = static_cast<int>(arr.size());
    if (n <= 0) return 0.0f;
    const float x = clampf(idx, 0.0f, static_cast<float>(n - 1));
    const int i0 = static_cast<int>(std::floor(x));
    const int i1 = std::min(n - 1, i0 + 1);
    const float t = x - static_cast<float>(i0);
    return arr[static_cast<size_t>(i0)] * (1.0f - t) + arr[static_cast<size_t>(i1)] * t;
}

float medianOf(std::vector<float> v) {
    if (v.empty()) return 0.0f;
    const size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + static_cast<ptrdiff_t>(mid), v.end());
    return v[mid];
}

std::vector<float> computeSpatialWeights(int n_u, const EdgeSnapConfig& cfg) {
    std::vector<float> w(static_cast<size_t>(std::max(1, n_u)), 1.0f);
    if (n_u <= 1) return w;
    const float floor_w = clampf(cfg.endpoint_floor, 0.0f, 1.0f);

    if (cfg.spatial_window == SpatialWindowMode::Custom && !cfg.custom_u_weights.empty()) {
        auto resampled = resampleLinear1D(cfg.custom_u_weights, n_u);
        float max_w = 0.0f;
        for (float v : resampled) max_w = std::max(max_w, v);
        if (max_w > 1e-6f) {
            for (int k = 0; k < n_u; ++k) {
                w[static_cast<size_t>(k)] = std::max(0.0f, resampled[static_cast<size_t>(k)] / max_w);
            }
            return w;
        }
    }

    if (cfg.spatial_window == SpatialWindowMode::Uniform) {
        return w;
    }

    if (cfg.spatial_window == SpatialWindowMode::Gaussian) {
        for (int k = 0; k < n_u; ++k) {
            const float t = -1.0f + 2.0f * static_cast<float>(k) / static_cast<float>(n_u - 1);
            const float g = std::exp(-0.5f * (t * t) / (0.65f * 0.65f));
            w[static_cast<size_t>(k)] = floor_w + (1.0f - floor_w) * g;
        }
        return w;
    }

    // TukeyTaper: flat 1.0 in inner (1 - alpha), raised-cosine taper on outer alpha/2 at each end
    const float alpha = clampf(cfg.tukey_taper_frac, 0.0f, 1.0f);
    if (alpha <= 1e-4f) return w;
    for (int k = 0; k < n_u; ++k) {
        const float x = static_cast<float>(k) / static_cast<float>(n_u - 1); // [0..1]
        float tw = 1.0f;
        if (x < 0.5f * alpha) {
            tw = 0.5f * (1.0f - std::cos(2.0f * kPi * x / alpha));
        } else if (x > 1.0f - 0.5f * alpha) {
            tw = 0.5f * (1.0f - std::cos(2.0f * kPi * (1.0f - x) / alpha));
        }
        w[static_cast<size_t>(k)] = floor_w + (1.0f - floor_w) * tw;
    }
    return w;
}

inline float evalRobustWeight(float abs_r, const EdgeSnapConfig& cfg) {
    const float delta = std::max(1e-4f, cfg.robust_delta);
    const float u = abs_r / delta;
    switch (cfg.robust_mode) {
        case RobustWeightMode::Huber:
            return (u <= 1.0f) ? 1.0f : (1.0f / u);
        case RobustWeightMode::GeneralizedPower:
            return 1.0f / (1.0f + std::pow(u, std::max(0.5f, cfg.robust_power_p)));
        case RobustWeightMode::TukeyBiweight: {
            if (u >= 1.0f) return 0.0f;
            const float t = 1.0f - u * u;
            return t * t;
        }
        case RobustWeightMode::Cauchy:
        default:
            return 1.0f / (1.0f + u * u);
    }
}

bool solve2x2(double h00, double h01, double h11, double b0, double b1, double& x0, double& x1) {
    const double det = h00 * h11 - h01 * h01;
    if (std::abs(det) < 1e-12) return false;
    x0 = (h11 * b0 - h01 * b1) / det;
    x1 = (-h01 * b0 + h00 * b1) / det;
    return std::isfinite(x0) && std::isfinite(x1);
}

// Solve symmetric 3x3 system with zero (0,1) coupling:
//   [ a00   0   a02 ] [ x0 ]   [ b0 ]
//   [  0   a11  a12 ] [ x1 ] = [ b1 ]
//   [ a02  a12  a22 ] [ x2 ]   [ b2 ]
bool solveSparseSym3x3(double a00, double a11, double a02, double a12, double a22,
                       double b0, double b1, double b2,
                       double& x0, double& x1, double& x2) {
    if (std::abs(a00) < 1e-10 || std::abs(a11) < 1e-10) return false;
    const double schur = a22 - (a02 * a02) / a00 - (a12 * a12) / a11;
    if (std::abs(schur) < 1e-12) return false;
    const double rhs2 = b2 - (a02 / a00) * b0 - (a12 / a11) * b1;
    x2 = rhs2 / schur;
    x0 = (b0 - a02 * x2) / a00;
    x1 = (b1 - a12 * x2) / a11;
    return std::isfinite(x0) && std::isfinite(x1) && std::isfinite(x2);
}

// Solve 5x5 symmetric arrowhead system (coupled 4 offsets + 1 shared slope m):
//   diag(d[0..3]) * x[0..3] + c[0..3] * xm = g[0..3]
//   dot(c, x[0..3]) + hmm * xm = gm
bool solveArrowhead5x5(const double d[4], const double c[4], double hmm,
                       const double g[4], double gm,
                       double out_x[4], double& out_xm) {
    double schur = hmm;
    double rhs_m = gm;
    for (int i = 0; i < 4; ++i) {
        if (std::abs(d[i]) < 1e-10) return false;
        schur -= (c[i] * c[i]) / d[i];
        rhs_m -= (c[i] / d[i]) * g[i];
    }
    if (std::abs(schur) < 1e-12) return false;
    out_xm = rhs_m / schur;
    if (!std::isfinite(out_xm)) return false;
    for (int i = 0; i < 4; ++i) {
        out_x[i] = (g[i] - c[i] * out_xm) / d[i];
        if (!std::isfinite(out_x[i])) return false;
    }
    return true;
}

bool intersectLines2D(Point2f a0, Point2f a1, Point2f b0, Point2f b1, Point2f& out) {
    const double dax = static_cast<double>(a1.x - a0.x);
    const double day = static_cast<double>(a1.y - a0.y);
    const double dbx = static_cast<double>(b1.x - b0.x);
    const double dby = static_cast<double>(b1.y - b0.y);
    const double denom = dax * dby - day * dbx;
    if (std::abs(denom) < 1e-9) return false;
    const double t = (static_cast<double>(b0.x - a0.x) * dby - static_cast<double>(b0.y - a0.y) * dbx) / denom;
    out = {
        static_cast<float>(static_cast<double>(a0.x) + t * dax),
        static_cast<float>(static_cast<double>(a0.y) + t * day)
    };
    return std::isfinite(out.x) && std::isfinite(out.y);
}

struct PreparedStrip {
    int n_u = 0;
    int n_v = 0;
    float u_span = 0.0f;
    float v_min = 0.0f;
    float step_v = 1.0f;
    float seed_v = 0.0f;
    int seed_i = 0;
    float max_slope = 0.18f;

    std::vector<float> u_coords;
    std::vector<float> w_spatial;
    std::vector<std::vector<float>> smooth;
    std::vector<std::vector<float>> grad;
    std::vector<std::vector<float>> neg_grad;

    // Saturated edge fields for each direction & polarity:
    //   dir = -1 dark_out: +grad; dir = +1 dark_out: -grad
    //   PreFilteredEdge: positive clamped smooth value directly
    std::vector<std::vector<float>> sat_pos_grad; // softSaturate(max(0, +grad))
    std::vector<std::vector<float>> sat_neg_grad; // softSaturate(max(0, -grad))

    float estimated_noise = 0.0f;
    float core_mean = 0.0f;
    float eff_g_thresh = 1.8f;
    float eff_step_thresh = 8.5f;

    const std::vector<std::vector<float>>& fieldFor(int dir, bool dark_out, const EdgeSnapConfig& cfg) const {
        if (cfg.input_mode == EdgeInputMode::PreFilteredEdge) return sat_pos_grad;
        const bool want_pos_grad = (dir < 0) ? dark_out : !dark_out;
        return want_pos_grad ? sat_pos_grad : sat_neg_grad;
    }

    float vToIdx(float v) const {
        return (v - v_min) / step_v;
    }
    float idxToV(float idx) const {
        return v_min + idx * step_v;
    }
};

PreparedStrip prepareStripFromPatch(const ImageF32& patch,
                                    float u_span,
                                    float v_min,
                                    float step_v,
                                    float seed_v,
                                    const EdgeSnapConfig& cfg) {
    PreparedStrip ps;
    ps.n_u = patch.width;
    ps.n_v = patch.height;
    ps.u_span = std::max(1e-3f, u_span);
    ps.v_min = v_min;
    ps.step_v = std::max(1e-4f, step_v);
    ps.seed_v = seed_v;
    ps.seed_i = clampi(static_cast<int>(std::round((seed_v - v_min) / ps.step_v)), 2, std::max(2, ps.n_v - 3));
    ps.max_slope = std::tan(clampf(cfg.max_angle_deg, 0.5f, 45.0f) * kDegToRad);

    ps.u_coords.resize(static_cast<size_t>(ps.n_u));
    for (int k = 0; k < ps.n_u; ++k) {
        const float frac = (ps.n_u > 1) ? (-0.5f + static_cast<float>(k) / static_cast<float>(ps.n_u - 1)) : 0.0f;
        ps.u_coords[static_cast<size_t>(k)] = frac * ps.u_span;
    }
    ps.w_spatial = computeSpatialWeights(ps.n_u, cfg);

    ps.smooth.resize(static_cast<size_t>(ps.n_u));
    ps.grad.resize(static_cast<size_t>(ps.n_u));
    ps.neg_grad.resize(static_cast<size_t>(ps.n_u));
    ps.sat_pos_grad.resize(static_cast<size_t>(ps.n_u));
    ps.sat_neg_grad.resize(static_cast<size_t>(ps.n_u));

    std::vector<float> col_raw(static_cast<size_t>(ps.n_v), 0.0f);
    for (int k = 0; k < ps.n_u; ++k) {
        for (int vi = 0; vi < ps.n_v; ++vi) {
            col_raw[static_cast<size_t>(vi)] = patch.at(k, vi);
        }
        auto& sm = ps.smooth[static_cast<size_t>(k)];
        if (cfg.smooth_sigma_steps > 0.15f) {
            sm = rollGaussian1D(col_raw, cfg.smooth_sigma_steps);
        } else {
            sm = col_raw;
        }
        auto& g = ps.grad[static_cast<size_t>(k)];
        auto& ng = ps.neg_grad[static_cast<size_t>(k)];
        auto& sp = ps.sat_pos_grad[static_cast<size_t>(k)];
        auto& sn = ps.sat_neg_grad[static_cast<size_t>(k)];
        sp.resize(static_cast<size_t>(ps.n_v), 0.0f);
        sn.resize(static_cast<size_t>(ps.n_v), 0.0f);

        if (cfg.input_mode == EdgeInputMode::PreFilteredEdge) {
            g = sm;
            ng.resize(static_cast<size_t>(ps.n_v), 0.0f);
            for (int vi = 0; vi < ps.n_v; ++vi) {
                const float v = std::max(0.0f, sm[static_cast<size_t>(vi)]);
                g[static_cast<size_t>(vi)] = v;
                ng[static_cast<size_t>(vi)] = -v;
                sp[static_cast<size_t>(vi)] = softSaturate(v, cfg.edge_saturation);
                sn[static_cast<size_t>(vi)] = sp[static_cast<size_t>(vi)];
            }
        } else {
            g = derivative1D(sm);
            ng.resize(static_cast<size_t>(ps.n_v), 0.0f);
            for (int vi = 0; vi < ps.n_v; ++vi) {
                const float gv = g[static_cast<size_t>(vi)];
                ng[static_cast<size_t>(vi)] = -gv;
                sp[static_cast<size_t>(vi)] = softSaturate(std::max(0.0f, gv), cfg.edge_saturation);
                sn[static_cast<size_t>(vi)] = softSaturate(std::max(0.0f, -gv), cfg.edge_saturation);
            }
        }
    }

    // Estimate interior core intensity and adaptive noise floor (median across u of local interior |grad|)
    const int noise_rad = std::max(1, static_cast<int>(std::round(0.45f * cfg.min_offset / ps.step_v)));
    std::vector<float> slice_noises;
    std::vector<float> core_vals;
    slice_noises.reserve(static_cast<size_t>(ps.n_u));
    core_vals.reserve(static_cast<size_t>(ps.n_u));
    for (int k = 0; k < ps.n_u; ++k) {
        const int a = clampi(ps.seed_i - noise_rad, 1, ps.n_v - 2);
        const int b = clampi(ps.seed_i + noise_rad, a, ps.n_v - 2);
        std::vector<float> loc;
        loc.reserve(static_cast<size_t>(b - a + 1));
        float m_s = 0.0f;
        for (int vi = a; vi <= b; ++vi) {
            m_s += ps.smooth[static_cast<size_t>(k)][static_cast<size_t>(vi)];
            loc.push_back(std::abs(ps.grad[static_cast<size_t>(k)][static_cast<size_t>(vi)]));
        }
        core_vals.push_back(m_s / static_cast<float>(std::max(1, b - a + 1)));
        slice_noises.push_back(1.4826f * medianOf(std::move(loc)));
    }
    ps.core_mean = medianOf(std::move(core_vals));
    ps.estimated_noise = medianOf(std::move(slice_noises));

    ps.eff_g_thresh = cfg.min_edge_strength;
    if (cfg.adaptive_noise) {
        ps.eff_g_thresh = std::max(ps.eff_g_thresh, cfg.noise_mult * ps.estimated_noise);
    }
    if (cfg.input_mode == EdgeInputMode::RawIntensity) {
        ps.eff_g_thresh = std::max(ps.eff_g_thresh, cfg.intensity_edge_frac * std::max(1.0f, ps.core_mean));
        ps.eff_step_thresh = std::max(cfg.min_step_contrast, cfg.intensity_step_frac * std::max(1.0f, ps.core_mean));
    } else {
        ps.eff_step_thresh = 0.0f;
    }

    return ps;
}

// Compute sustained step contrast across candidate line v(u) = a + m*u (RawIntensity mode).
float evaluateLineStepContrast(const PreparedStrip& ps, float a, float m, int dir, bool is_dark_out,
                               const EdgeSnapConfig& cfg) {
    if (cfg.input_mode == EdgeInputMode::PreFilteredEdge) return 0.0f;
    const int out_lo = std::max(1, static_cast<int>(std::round(cfg.outer_step_lo / ps.step_v)));
    const int out_hi = std::max(out_lo + 1, static_cast<int>(std::round(cfg.outer_step_hi / ps.step_v)));
    const int in_rad = std::max(1, static_cast<int>(std::round(0.45f * cfg.min_offset / ps.step_v)));
    double num = 0.0, den = 0.0;
    for (int k = 0; k < ps.n_u; ++k) {
        const float wk = ps.w_spatial[static_cast<size_t>(k)];
        if (wk <= 0.0f) continue;
        const auto& sm = ps.smooth[static_cast<size_t>(k)];
        const float vk = a + m * ps.u_coords[static_cast<size_t>(k)];
        const float e_idx = ps.vToIdx(vk);

        // Local interior mean near seed_v
        const int ca = clampi(ps.seed_i - in_rad, 0, ps.n_v - 1);
        const int cb = clampi(ps.seed_i + in_rad, ca, ps.n_v - 1);
        float c_sum = 0.0f;
        for (int vi = ca; vi <= cb; ++vi) c_sum += sm[static_cast<size_t>(vi)];
        const float c_mean = c_sum / static_cast<float>(std::max(1, cb - ca + 1));

        float ext_sum = 0.0f;
        int ext_cnt = 0;
        for (int s = out_lo; s <= out_hi; ++s) {
            ext_sum += evalLinear1D(sm, e_idx + static_cast<float>(dir * s));
            ++ext_cnt;
        }
        const float ext_mean = ext_sum / static_cast<float>(std::max(1, ext_cnt));
        const float step_h = is_dark_out ? (c_mean - ext_mean) : (ext_mean - c_mean);
        num += static_cast<double>(wk) * static_cast<double>(step_h);
        den += static_cast<double>(wk);
    }
    return (den > 1e-6) ? static_cast<float>(num / den) : 0.0f;
}

// Compute raw edge strength, uniformity, and geometric residual MAD along final line v(u) = a + m*u.
void populateEdgeMetrics(const PreparedStrip& ps, int dir, bool is_dark_out,
                         float a, float m, const EdgeSnapConfig& cfg,
                         SingleEdgeResult& out) {
    const auto& field = ps.fieldFor(dir, is_dark_out, cfg);
    const bool want_pos = (cfg.input_mode == EdgeInputMode::PreFilteredEdge) ||
                          ((dir < 0) ? is_dark_out : !is_dark_out);
    double sum_raw = 0.0, sum_w = 0.0;
    int support_cnt = 0;
    std::vector<float> res_list;
    res_list.reserve(static_cast<size_t>(ps.n_u));
    const float support_thr = 0.45f * softSaturate(ps.eff_g_thresh, cfg.edge_saturation);

    for (int k = 0; k < ps.n_u; ++k) {
        const float wk = ps.w_spatial[static_cast<size_t>(k)];
        const float idx = ps.vToIdx(a + m * ps.u_coords[static_cast<size_t>(k)]);
        float ev_val = 0.0f, d1 = 0.0f, d2 = 0.0f;
        evalCatmullRom1D(field[static_cast<size_t>(k)], idx, ev_val, d1, d2);
        const float raw_g = evalLinear1D(want_pos ? ps.grad[static_cast<size_t>(k)] : ps.neg_grad[static_cast<size_t>(k)], idx);
        sum_raw += static_cast<double>(wk) * static_cast<double>(std::max(0.0f, raw_g));
        sum_w += static_cast<double>(wk);
        if (ev_val >= support_thr) ++support_cnt;
        if (d2 < -1e-4f) {
            const float r_v = std::abs(-d1 / d2) * ps.step_v;
            res_list.push_back(std::min(r_v, 3.0f * ps.step_v));
        }
    }
    out.offset = a;
    out.slope = m;
    out.angle_deg = std::atan(m) * kRadToDeg;
    out.edge_strength = (sum_w > 1e-6) ? static_cast<float>(sum_raw / sum_w) : 0.0f;
    out.step_contrast = evaluateLineStepContrast(ps, a, m, dir, is_dark_out, cfg);
    out.uniformity = static_cast<float>(support_cnt) / static_cast<float>(std::max(1, ps.n_u));
    out.estimated_noise = ps.estimated_noise;
    out.inliers = support_cnt;
    out.residual_mad = res_list.empty() ? 0.0f : medianOf(std::move(res_list));
    out.is_dark_out = is_dark_out;
}

// ============================================================================
// SHARED CONTINUOUS SLICE-REWEIGHTED NEWTON POLISH (k = 0, beta = 0!)
// ============================================================================
void polishSingleContinuousNewton(const PreparedStrip& ps, int dir, bool is_dark_out,
                                  const EdgeSnapConfig& cfg, float& a, float& m) {
    const auto& field = ps.fieldFor(dir, is_dark_out, cfg);
    const float inv_step = 1.0f / ps.step_v;
    const float inv_step2 = inv_step * inv_step;
    const float min_e = 0.25f * softSaturate(ps.eff_g_thresh, cfg.edge_saturation);
    const float max_da = 0.85f * ps.step_v;
    const float max_dm = 2.0f * kDegToRad;

    auto evalObj = [&](float ca, float cm, const std::vector<float>& weights) -> double {
        double s = 0.0;
        for (int k = 0; k < ps.n_u; ++k) {
            if (weights[static_cast<size_t>(k)] <= 0.0f) continue;
            float val = 0.0f, d1 = 0.0f, d2 = 0.0f;
            evalCatmullRom1D(field[static_cast<size_t>(k)], ps.vToIdx(ca + cm * ps.u_coords[static_cast<size_t>(k)]), val, d1, d2);
            s += static_cast<double>(weights[static_cast<size_t>(k)]) * static_cast<double>(val);
        }
        return s;
    };

    for (int iter = 0; iter < 5; ++iter) {
        std::vector<float> e_vals(static_cast<size_t>(ps.n_u), 0.0f);
        std::vector<float> ev_vals(static_cast<size_t>(ps.n_u), 0.0f);
        std::vector<float> evv_vals(static_cast<size_t>(ps.n_u), 0.0f);
        std::vector<float> active_e;
        active_e.reserve(static_cast<size_t>(ps.n_u));

        for (int k = 0; k < ps.n_u; ++k) {
            float val = 0.0f, d1 = 0.0f, d2 = 0.0f;
            evalCatmullRom1D(field[static_cast<size_t>(k)], ps.vToIdx(a + m * ps.u_coords[static_cast<size_t>(k)]), val, d1, d2);
            e_vals[static_cast<size_t>(k)] = val;
            ev_vals[static_cast<size_t>(k)] = d1 * inv_step;
            evv_vals[static_cast<size_t>(k)] = d2 * inv_step2;
            if (val > min_e) active_e.push_back(val);
        }
        if (active_e.size() < 3) break;
        const float med_e = std::max(1e-3f, medianOf(active_e));

        std::vector<float> W(static_cast<size_t>(ps.n_u), 0.0f);
        double h00 = 0.0, h01 = 0.0, h11 = 0.0, g0 = 0.0, g1 = 0.0;
        int n_active = 0;
        for (int k = 0; k < ps.n_u; ++k) {
            const float ek = e_vals[static_cast<size_t>(k)];
            const float evk = ev_vals[static_cast<size_t>(k)];
            const float evvk = evv_vals[static_cast<size_t>(k)];
            if (ek < min_e || evvk >= -1e-4f) continue;

            // Implicit geometric distance from current line to local slice ridge peak
            const float r_k = clampf(std::abs(-evk / evvk), 0.0f, 4.0f * ps.step_v);
            const float w_rob = evalRobustWeight(r_k, cfg);
            float w_cons = 1.0f;
            if (cfg.consistency_weighting) {
                const float de = (ek - med_e) / std::max(0.50f * med_e, 1.0f);
                w_cons = 1.0f / (1.0f + de * de);
            }
            const float wk = ps.w_spatial[static_cast<size_t>(k)] * w_rob * w_cons;
            if (wk <= 1e-6f) continue;
            W[static_cast<size_t>(k)] = wk;
            ++n_active;

            const double uk = static_cast<double>(ps.u_coords[static_cast<size_t>(k)]);
            const double neg_curv = static_cast<double>(wk) * static_cast<double>(-evvk);
            h00 += neg_curv;
            h01 += neg_curv * uk;
            h11 += neg_curv * uk * uk;
            g0  += static_cast<double>(wk) * static_cast<double>(evk);
            g1  += static_cast<double>(wk) * static_cast<double>(evk) * uk;
        }
        if (n_active < 3) break;

        // Mild Levenberg damping for numerical conditioning
        const double damp = 1e-3 * std::max(1.0, h00);
        double da = 0.0, dm = 0.0;
        if (!solve2x2(h00 + damp, h01, h11 + damp * 0.25 * ps.u_span * ps.u_span, g0, g1, da, dm)) break;

        da = clampf(static_cast<float>(da), -max_da, max_da);
        dm = clampf(static_cast<float>(dm), -max_dm, max_dm);
        const double f0 = evalObj(a, m, W);
        float scale = 1.0f;
        bool accepted = false;
        for (int bt = 0; bt < 4; ++bt) {
            const float na = a + scale * static_cast<float>(da);
            const float nm = clampf(m + scale * static_cast<float>(dm), -ps.max_slope, ps.max_slope);
            if (evalObj(na, nm, W) >= f0 - 1e-7) {
                a = na;
                m = nm;
                accepted = true;
                break;
            }
            scale *= 0.5f;
        }
        if (!accepted || (std::abs(scale * da) < 1e-4 && std::abs(scale * dm) < 1e-5)) break;
    }
}

void polishParallelContinuousNewton(const PreparedStrip& ps,
                                    bool dark_L, bool dark_R,
                                    const EdgeSnapConfig& cfg,
                                    float& aL, float& aR, float& m) {
    const auto& fL = ps.fieldFor(-1, dark_L, cfg);
    const auto& fR = ps.fieldFor(+1, dark_R, cfg);
    const float inv_step = 1.0f / ps.step_v;
    const float inv_step2 = inv_step * inv_step;
    const float min_e = 0.25f * softSaturate(ps.eff_g_thresh, cfg.edge_saturation);
    const float max_da = 0.85f * ps.step_v;
    const float max_dm = 2.0f * kDegToRad;

    auto evalJoint = [&](float caL, float caR, float cm,
                         const std::vector<float>& wL, const std::vector<float>& wR) -> double {
        double s = 0.0;
        for (int k = 0; k < ps.n_u; ++k) {
            float v = 0.0f, d1 = 0.0f, d2 = 0.0f;
            if (wL[static_cast<size_t>(k)] > 0.0f) {
                evalCatmullRom1D(fL[static_cast<size_t>(k)], ps.vToIdx(caL + cm * ps.u_coords[static_cast<size_t>(k)]), v, d1, d2);
                s += static_cast<double>(wL[static_cast<size_t>(k)]) * static_cast<double>(v);
            }
            if (wR[static_cast<size_t>(k)] > 0.0f) {
                evalCatmullRom1D(fR[static_cast<size_t>(k)], ps.vToIdx(caR + cm * ps.u_coords[static_cast<size_t>(k)]), v, d1, d2);
                s += static_cast<double>(wR[static_cast<size_t>(k)]) * static_cast<double>(v);
            }
        }
        return s;
    };

    for (int iter = 0; iter < 5; ++iter) {
        auto accumSide = [&](const std::vector<std::vector<float>>& fld, float ca,
                             std::vector<float>& W,
                             double& haa, double& ham, double& hmm, double& ga, double& gm) -> int {
            std::vector<float> e_v(static_cast<size_t>(ps.n_u), 0.0f);
            std::vector<float> ev_v(static_cast<size_t>(ps.n_u), 0.0f);
            std::vector<float> evv_v(static_cast<size_t>(ps.n_u), 0.0f);
            std::vector<float> act;
            for (int k = 0; k < ps.n_u; ++k) {
                float val = 0.0f, d1 = 0.0f, d2 = 0.0f;
                evalCatmullRom1D(fld[static_cast<size_t>(k)], ps.vToIdx(ca + m * ps.u_coords[static_cast<size_t>(k)]), val, d1, d2);
                e_v[static_cast<size_t>(k)] = val;
                ev_v[static_cast<size_t>(k)] = d1 * inv_step;
                evv_v[static_cast<size_t>(k)] = d2 * inv_step2;
                if (val > min_e) act.push_back(val);
            }
            W.assign(static_cast<size_t>(ps.n_u), 0.0f);
            if (act.size() < 2) return 0;
            const float med_e = std::max(1e-3f, medianOf(act));
            int n_act = 0;
            for (int k = 0; k < ps.n_u; ++k) {
                const float ek = e_v[static_cast<size_t>(k)];
                const float evk = ev_v[static_cast<size_t>(k)];
                const float evvk = evv_v[static_cast<size_t>(k)];
                if (ek < min_e || evvk >= -1e-4f) continue;
                const float r_k = clampf(std::abs(-evk / evvk), 0.0f, 4.0f * ps.step_v);
                const float w_rob = evalRobustWeight(r_k, cfg);
                float w_cons = 1.0f;
                if (cfg.consistency_weighting) {
                    const float de = (ek - med_e) / std::max(0.50f * med_e, 1.0f);
                    w_cons = 1.0f / (1.0f + de * de);
                }
                const float wk = ps.w_spatial[static_cast<size_t>(k)] * w_rob * w_cons;
                if (wk <= 1e-6f) continue;
                W[static_cast<size_t>(k)] = wk;
                ++n_act;
                const double uk = static_cast<double>(ps.u_coords[static_cast<size_t>(k)]);
                const double nc = static_cast<double>(wk) * static_cast<double>(-evvk);
                haa += nc;
                ham += nc * uk;
                hmm += nc * uk * uk;
                ga  += static_cast<double>(wk) * static_cast<double>(evk);
                gm  += static_cast<double>(wk) * static_cast<double>(evk) * uk;
            }
            return n_act;
        };

        std::vector<float> wL, wR;
        double hLL = 0.0, hLm = 0.0, hRR = 0.0, hRm = 0.0, hmm = 0.0;
        double gL = 0.0, gR = 0.0, gm = 0.0;
        const int nL = accumSide(fL, aL, wL, hLL, hLm, hmm, gL, gm);
        const int nR = accumSide(fR, aR, wR, hRR, hRm, hmm, gR, gm);
        if (nL < 2 || nR < 2) break;

        const double damp = 1e-3 * std::max({1.0, hLL, hRR});
        double daL = 0.0, daR = 0.0, dm = 0.0;
        if (!solveSparseSym3x3(hLL + damp, hRR + damp, hLm, hRm,
                               hmm + damp * 0.25 * ps.u_span * ps.u_span,
                               gL, gR, gm, daL, daR, dm)) {
            break;
        }
        daL = clampf(static_cast<float>(daL), -max_da, max_da);
        daR = clampf(static_cast<float>(daR), -max_da, max_da);
        dm  = clampf(static_cast<float>(dm),  -max_dm, max_dm);

        const double f0 = evalJoint(aL, aR, m, wL, wR);
        float scale = 1.0f;
        bool accepted = false;
        for (int bt = 0; bt < 4; ++bt) {
            const float naL = aL + scale * static_cast<float>(daL);
            const float naR = aR + scale * static_cast<float>(daR);
            const float nm  = clampf(m + scale * static_cast<float>(dm), -ps.max_slope, ps.max_slope);
            if (evalJoint(naL, naR, nm, wL, wR) >= f0 - 1e-7) {
                aL = naL;
                aR = naR;
                m  = nm;
                accepted = true;
                break;
            }
            scale *= 0.5f;
        }
        if (!accepted || (std::abs(scale * daL) < 1e-4 && std::abs(scale * daR) < 1e-4 && std::abs(scale * dm) < 1e-5)) {
            break;
        }
    }
}

// ============================================================================
// ENGINE 1: OutwardPoints (1D Outward First-Edge Peaks + MSAC + Weighted IRLS)
// ============================================================================
struct SliceEdgePt {
    int k = 0;
    float u = 0.0f;
    float v = 0.0f;
    float w_spatial = 1.0f;
    bool is_dark_out = true;
};

std::vector<SliceEdgePt> extractOutwardSlicePoints(const PreparedStrip& ps,
                                                   int dir,
                                                   const EdgeSnapConfig& cfg,
                                                   bool use_line_seed = false,
                                                   float seed_a = 0.0f,
                                                   float seed_m = 0.0f) {
    std::vector<SliceEdgePt> pts;
    pts.reserve(static_cast<size_t>(ps.n_u));
    const int min_d = std::max(1, static_cast<int>(std::round(cfg.min_offset / ps.step_v)));
    const int max_d = std::max(min_d + 2, static_cast<int>(std::round(cfg.max_offset / ps.step_v)));
    const int out_lo = std::max(1, static_cast<int>(std::round(cfg.outer_step_lo / ps.step_v)));
    const int out_hi = std::max(out_lo + 1, static_cast<int>(std::round(cfg.outer_step_hi / ps.step_v)));
    const int in_rad = std::max(1, static_cast<int>(std::round(0.45f * cfg.min_offset / ps.step_v)));

    for (int k = 0; k < ps.n_u; ++k) {
        const auto& sm = ps.smooth[static_cast<size_t>(k)];
        const auto& g = ps.grad[static_cast<size_t>(k)];
        const auto& ng = ps.neg_grad[static_cast<size_t>(k)];
        const float uk = ps.u_coords[static_cast<size_t>(k)];
        const int s_i = use_line_seed
            ? clampi(static_cast<int>(std::round(ps.vToIdx(seed_a + seed_m * uk))), 2, ps.n_v - 3)
            : ps.seed_i;

        // Local core mean near s_i
        const int ca = clampi(s_i - in_rad, 0, ps.n_v - 1);
        const int cb = clampi(s_i + in_rad, ca, ps.n_v - 1);
        float c_sum = 0.0f;
        for (int vi = ca; vi <= cb; ++vi) c_sum += sm[static_cast<size_t>(vi)];
        const float c_mean = c_sum / static_cast<float>(std::max(1, cb - ca + 1));

        int best_i = -1;
        float best_g = -1.0f;
        bool best_dark = true;

        for (int d = min_d; d <= max_d; ++d) {
            const int i = s_i + dir * d;
            if (i < 2 || i > ps.n_v - 3) break;
            const float g_raw = g[static_cast<size_t>(i)];
            const float g_abs = std::abs(g_raw);
            if (g_abs < ps.eff_g_thresh) continue;
            if (g_abs < std::abs(g[static_cast<size_t>(i - 1)]) ||
                g_abs < std::abs(g[static_cast<size_t>(i + 1)])) {
                continue;
            }

            bool is_dark = true;
            if (cfg.input_mode == EdgeInputMode::RawIntensity) {
                is_dark = (dir < 0) ? (g_raw > 0.0f) : (g_raw < 0.0f);
                if (cfg.polarity == EdgePolarity::StartLight && !is_dark) continue;
                if (cfg.polarity == EdgePolarity::StartDark && is_dark) continue;

                float ext_sum = 0.0f;
                int ext_cnt = 0;
                for (int s = out_lo; s <= out_hi; ++s) {
                    const int j = clampi(i + dir * s, 0, ps.n_v - 1);
                    ext_sum += sm[static_cast<size_t>(j)];
                    ++ext_cnt;
                }
                const float ext_mean = ext_sum / static_cast<float>(std::max(1, ext_cnt));
                const float step_h = is_dark ? (c_mean - ext_mean) : (ext_mean - c_mean);
                if (step_h < ps.eff_step_thresh) continue;
            }

            if (cfg.nearest_edge) {
                best_i = i;
                best_g = g_abs;
                best_dark = is_dark;
                break;
            } else if (g_abs > best_g) {
                best_i = i;
                best_g = g_abs;
                best_dark = is_dark;
            }
        }

        if (best_i >= 0) {
            const bool pos_pk = (cfg.input_mode == EdgeInputMode::PreFilteredEdge) || (g[static_cast<size_t>(best_i)] >= 0.0f);
            auto pk = refinePeakParabolic1D(pos_pk ? g : ng, best_i);
            pts.push_back({k, uk, ps.idxToV(pk.sub_index), ps.w_spatial[static_cast<size_t>(k)], best_dark});
        }
    }
    return pts;
}

bool fitSinglePointsMSAC_IRLS(const std::vector<SliceEdgePt>& pts, float max_slope,
                              const EdgeSnapConfig& cfg,
                              float& out_a, float& out_m, int& out_inl, float& out_mad, bool& out_dark) {
    const size_t n = pts.size();
    if (n < 3) return false;
    const double tol = std::max(1e-3, static_cast<double>(cfg.msac_inlier_tol));
    const double tol2 = tol * tol;

    double best_a = 0.0, best_m = 0.0;
    double best_loss = 1e18;
    int best_inl = -1;

    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            const double du = static_cast<double>(pts[j].u) - static_cast<double>(pts[i].u);
            if (std::abs(du) < 1e-3) continue;
            const double m = (static_cast<double>(pts[j].v) - static_cast<double>(pts[i].v)) / du;
            if (std::abs(m) > static_cast<double>(max_slope)) continue;
            const double a = static_cast<double>(pts[i].v) - m * static_cast<double>(pts[i].u);
            int inl = 0;
            double loss = 0.0;
            for (size_t k = 0; k < n; ++k) {
                const double r = static_cast<double>(pts[k].v) - (a + m * static_cast<double>(pts[k].u));
                const double r2 = r * r;
                const double wk = std::max(0.05, static_cast<double>(pts[k].w_spatial));
                if (r2 <= tol2) {
                    ++inl;
                    loss += wk * r2;
                } else {
                    loss += wk * tol2;
                }
            }
            if (inl > best_inl || (inl == best_inl && loss < best_loss)) {
                best_inl = inl;
                best_loss = loss;
                best_a = a;
                best_m = m;
            }
        }
    }
    if (best_inl < 3) return false;

    double a = best_a, m = best_m;
    for (int iter = 0; iter < 4; ++iter) {
        double sw = 0.0, su = 0.0, sv = 0.0, suu = 0.0, suv = 0.0;
        for (const auto& p : pts) {
            const double r = std::abs(static_cast<double>(p.v) - (a + m * static_cast<double>(p.u)));
            if (r > 3.5 * tol) continue;
            const double w = static_cast<double>(p.w_spatial) * static_cast<double>(evalRobustWeight(static_cast<float>(r), cfg));
            if (w <= 1e-8) continue;
            const double u = static_cast<double>(p.u);
            const double v = static_cast<double>(p.v);
            sw += w; su += w * u; sv += w * v; suu += w * u * u; suv += w * u * v;
        }
        double na = 0.0, nm = 0.0;
        if (!solve2x2(sw, su, suu, sv, suv, na, nm)) break;
        if (std::abs(nm) > static_cast<double>(max_slope)) break;
        a = na;
        m = nm;
    }

    std::vector<float> res;
    res.reserve(n);
    int inl = 0, dark_cnt = 0;
    for (const auto& p : pts) {
        const float r = std::abs(p.v - static_cast<float>(a + m * static_cast<double>(p.u)));
        res.push_back(r);
        if (r <= static_cast<float>(tol)) {
            ++inl;
            if (p.is_dark_out) ++dark_cnt;
        }
    }
    if (inl < 3) return false;
    out_a = static_cast<float>(a);
    out_m = static_cast<float>(m);
    out_inl = inl;
    out_mad = medianOf(std::move(res));
    out_dark = (dark_cnt * 2 >= inl);
    return true;
}

bool fitParallelPointsMSAC_IRLS(const std::vector<SliceEdgePt>& ptsL,
                                const std::vector<SliceEdgePt>& ptsR,
                                float max_slope,
                                const EdgeSnapConfig& cfg,
                                float& out_aL, float& out_aR, float& out_m) {
    if (ptsL.size() < 2 || ptsR.size() < 2) return false;
    const double tol = std::max(1e-3, static_cast<double>(cfg.msac_inlier_tol));
    const double tol2 = tol * tol;

    // Collect candidate shared slopes from pairs on Left and pairs on Right (plus m = 0)
    std::vector<double> cand_m = {0.0};
    auto addPairs = [&](const std::vector<SliceEdgePt>& pts) {
        for (size_t i = 0; i < pts.size(); ++i) {
            for (size_t j = i + 1; j < pts.size(); ++j) {
                const double du = static_cast<double>(pts[j].u) - static_cast<double>(pts[i].u);
                if (std::abs(du) < 1e-3) continue;
                const double m = (static_cast<double>(pts[j].v) - static_cast<double>(pts[i].v)) / du;
                if (std::abs(m) <= static_cast<double>(max_slope)) cand_m.push_back(m);
            }
        }
    };
    addPairs(ptsL);
    addPairs(ptsR);

    double best_aL = 0.0, best_aR = 0.0, best_m = 0.0;
    int best_inl = -1;
    double best_loss = 1e18;

    auto medianOffset = [](const std::vector<SliceEdgePt>& pts, double m) -> double {
        std::vector<float> offs;
        offs.reserve(pts.size());
        for (const auto& p : pts) offs.push_back(p.v - static_cast<float>(m) * p.u);
        return static_cast<double>(medianOf(std::move(offs)));
    };

    for (double m : cand_m) {
        const double aL = medianOffset(ptsL, m);
        const double aR = medianOffset(ptsR, m);
        int inl = 0;
        double loss = 0.0;
        for (const auto& p : ptsL) {
            const double r = static_cast<double>(p.v) - (aL + m * static_cast<double>(p.u));
            const double r2 = r * r;
            const double wk = std::max(0.05, static_cast<double>(p.w_spatial));
            if (r2 <= tol2) { ++inl; loss += wk * r2; } else { loss += wk * tol2; }
        }
        for (const auto& p : ptsR) {
            const double r = static_cast<double>(p.v) - (aR + m * static_cast<double>(p.u));
            const double r2 = r * r;
            const double wk = std::max(0.05, static_cast<double>(p.w_spatial));
            if (r2 <= tol2) { ++inl; loss += wk * r2; } else { loss += wk * tol2; }
        }
        if (inl > best_inl || (inl == best_inl && loss < best_loss)) {
            best_inl = inl;
            best_loss = loss;
            best_aL = aL;
            best_aR = aR;
            best_m = m;
        }
    }
    if (best_inl < 5) return false;

    // Coupled 3x3 weighted IRLS: exact shared slope m, free independent offsets (aL, aR)!
    double aL = best_aL, aR = best_aR, m = best_m;
    for (int iter = 0; iter < 5; ++iter) {
        double swL = 0.0, suL = 0.0, svL = 0.0, suu = 0.0, suv = 0.0;
        double swR = 0.0, suR = 0.0, svR = 0.0;
        for (const auto& p : ptsL) {
            const double r = std::abs(static_cast<double>(p.v) - (aL + m * static_cast<double>(p.u)));
            if (r > 3.5 * tol) continue;
            const double w = static_cast<double>(p.w_spatial) * static_cast<double>(evalRobustWeight(static_cast<float>(r), cfg));
            if (w <= 1e-8) continue;
            const double u = static_cast<double>(p.u), v = static_cast<double>(p.v);
            swL += w; suL += w * u; svL += w * v; suu += w * u * u; suv += w * u * v;
        }
        for (const auto& p : ptsR) {
            const double r = std::abs(static_cast<double>(p.v) - (aR + m * static_cast<double>(p.u)));
            if (r > 3.5 * tol) continue;
            const double w = static_cast<double>(p.w_spatial) * static_cast<double>(evalRobustWeight(static_cast<float>(r), cfg));
            if (w <= 1e-8) continue;
            const double u = static_cast<double>(p.u), v = static_cast<double>(p.v);
            swR += w; suR += w * u; svR += w * v; suu += w * u * u; suv += w * u * v;
        }
        double naL = 0.0, naR = 0.0, nm = 0.0;
        if (!solveSparseSym3x3(swL, swR, suL, suR, suu, svL, svR, suv, naL, naR, nm)) break;
        if (std::abs(nm) > static_cast<double>(max_slope)) break;
        aL = naL; aR = naR; m = nm;
    }

    out_aL = static_cast<float>(aL);
    out_aR = static_cast<float>(aR);
    out_m  = static_cast<float>(m);
    return true;
}

// ============================================================================
// ENGINE 2: ContinuousRadonNewton (Saturated Local Radon First-Ridge + Newton)
// ============================================================================
struct RadonCandidate {
    bool valid = false;
    float a = 0.0f;
    float m = 0.0f;
    float score = 0.0f;
    bool is_dark_out = true;
};

RadonCandidate scanRadonForSlope(const PreparedStrip& ps, int dir, float m,
                                 const EdgeSnapConfig& cfg) {
    RadonCandidate best;
    const int min_d = std::max(1, static_cast<int>(std::round(cfg.min_offset / ps.step_v)));
    const int max_d = std::max(min_d + 2, static_cast<int>(std::round(cfg.max_offset / ps.step_v)));
    const int n_d = max_d - min_d + 1;
    if (n_d < 3) return best;

    const float sat_thr = softSaturate(ps.eff_g_thresh, cfg.edge_saturation);
    const float sup_thr = 0.45f * sat_thr;

    auto scanPolarity = [&](bool is_dark) -> RadonCandidate {
        RadonCandidate cand;
        const auto& fld = ps.fieldFor(dir, is_dark, cfg);
        std::vector<float> r_prof(static_cast<size_t>(n_d), 0.0f);
        std::vector<float> unif_prof(static_cast<size_t>(n_d), 0.0f);

        for (int di = 0; di < n_d; ++di) {
            const float a = ps.seed_v + static_cast<float>(dir * (min_d + di)) * ps.step_v;
            double num = 0.0, den = 0.0;
            int sup = 0;
            for (int k = 0; k < ps.n_u; ++k) {
                const float wk = ps.w_spatial[static_cast<size_t>(k)];
                const float v = a + m * ps.u_coords[static_cast<size_t>(k)];
                const float e = evalLinear1D(fld[static_cast<size_t>(k)], ps.vToIdx(v));
                num += static_cast<double>(wk) * static_cast<double>(e);
                den += static_cast<double>(wk);
                if (e >= sup_thr) ++sup;
            }
            r_prof[static_cast<size_t>(di)] = (den > 1e-6) ? static_cast<float>(num / den) : 0.0f;
            unif_prof[static_cast<size_t>(di)] = static_cast<float>(sup) / static_cast<float>(std::max(1, ps.n_u));
        }

        for (int di = 1; di + 1 < n_d; ++di) {
            const float rv = r_prof[static_cast<size_t>(di)];
            if (rv < sat_thr) continue;
            if (rv < r_prof[static_cast<size_t>(di - 1)] || rv < r_prof[static_cast<size_t>(di + 1)]) continue;
            if (unif_prof[static_cast<size_t>(di)] < cfg.min_uniformity) continue;

            const float a_cand = ps.seed_v + static_cast<float>(dir * (min_d + di)) * ps.step_v;
            if (cfg.input_mode == EdgeInputMode::RawIntensity) {
                const float step_h = evaluateLineStepContrast(ps, a_cand, m, dir, is_dark, cfg);
                if (step_h < ps.eff_step_thresh) continue;
            }

            if (cfg.nearest_edge) {
                cand.valid = true;
                cand.a = a_cand;
                cand.m = m;
                cand.score = rv;
                cand.is_dark_out = is_dark;
                return cand;
            } else if (!cand.valid || rv > cand.score) {
                cand.valid = true;
                cand.a = a_cand;
                cand.m = m;
                cand.score = rv;
                cand.is_dark_out = is_dark;
            }
        }
        return cand;
    };

    if (cfg.input_mode == EdgeInputMode::PreFilteredEdge || cfg.polarity == EdgePolarity::StartLight) {
        return scanPolarity(true);
    }
    if (cfg.polarity == EdgePolarity::StartDark) {
        return scanPolarity(false);
    }

    // EdgePolarity::StartAny: take whichever valid polarity appears FIRST (if nearest_edge) or strongest (if global)
    const auto c_dark = scanPolarity(true);
    const auto c_bright = scanPolarity(false);
    if (c_dark.valid && !c_bright.valid) return c_dark;
    if (!c_dark.valid && c_bright.valid) return c_bright;
    if (!c_dark.valid && !c_bright.valid) return best;
    if (cfg.nearest_edge) {
        const float d_dark = std::abs(c_dark.a - ps.seed_v);
        const float d_bright = std::abs(c_bright.a - ps.seed_v);
        // Prefer nearer edge; if nearly coincident, prefer dark-out
        return (d_dark <= d_bright + 1.5f * ps.step_v) ? c_dark : c_bright;
    }
    return (c_dark.score >= c_bright.score) ? c_dark : c_bright;
}

SingleEdgeResult runSingleRadonNewton(const PreparedStrip& ps, int dir, const EdgeSnapConfig& cfg) {
    SingleEdgeResult res;
    const int n_ang = std::max(3, (cfg.angle_steps % 2 == 1) ? cfg.angle_steps : (cfg.angle_steps + 1));
    const float k_scale = cfg.migration_slope_stiffness * std::max(softSaturate(ps.eff_g_thresh, cfg.edge_saturation) * 2.0f, 4.0f);

    // Phase 1: Outward Local Radon First-Ridge over coarse slope fan with migration slope stiffness k
    // When nearest_edge=true, evaluate each outward step `a` across all angles `m` simultaneously so
    // we stop at the VERY FIRST outward consensus ridge (even if tilted!).
    const int min_d = std::max(1, static_cast<int>(std::round(cfg.min_offset / ps.step_v)));
    const int max_d = std::max(min_d + 2, static_cast<int>(std::round(cfg.max_offset / ps.step_v)));
    const int n_d = max_d - min_d + 1;
    if (n_d < 3) return res;

    std::vector<float> slopes(static_cast<size_t>(n_ang));
    for (int ai = 0; ai < n_ang; ++ai) {
        const float f = -1.0f + 2.0f * static_cast<float>(ai) / static_cast<float>(n_ang - 1);
        slopes[static_cast<size_t>(ai)] = f * ps.max_slope;
    }

    const float sat_thr = softSaturate(ps.eff_g_thresh, cfg.edge_saturation);
    const float sup_thr = 0.45f * sat_thr;

    auto findFirstForPol = [&](bool is_dark) -> RadonCandidate {
        RadonCandidate cand;
        const auto& fld = ps.fieldFor(dir, is_dark, cfg);
        std::vector<float> best_r(static_cast<size_t>(n_d), 0.0f);
        std::vector<float> best_m(static_cast<size_t>(n_d), 0.0f);
        std::vector<float> best_unif(static_cast<size_t>(n_d), 0.0f);
        std::vector<float> best_pen(static_cast<size_t>(n_d), -1e9f);

        for (int di = 0; di < n_d; ++di) {
            const float a = ps.seed_v + static_cast<float>(dir * (min_d + di)) * ps.step_v;
            for (int ai = 0; ai < n_ang; ++ai) {
                const float m = slopes[static_cast<size_t>(ai)];
                const float m_norm = m / std::max(1e-4f, ps.max_slope);
                double num = 0.0, den = 0.0;
                int sup = 0;
                for (int k = 0; k < ps.n_u; ++k) {
                    const float wk = ps.w_spatial[static_cast<size_t>(k)];
                    const float e = evalLinear1D(fld[static_cast<size_t>(k)], ps.vToIdx(a + m * ps.u_coords[static_cast<size_t>(k)]));
                    num += static_cast<double>(wk) * static_cast<double>(e);
                    den += static_cast<double>(wk);
                    if (e >= sup_thr) ++sup;
                }
                const float rv = (den > 1e-6) ? static_cast<float>(num / den) : 0.0f;
                const float pen_sc = rv - 0.5f * k_scale * m_norm * m_norm;
                if (pen_sc > best_pen[static_cast<size_t>(di)]) {
                    best_pen[static_cast<size_t>(di)] = pen_sc;
                    best_r[static_cast<size_t>(di)] = rv;
                    best_m[static_cast<size_t>(di)] = m;
                    best_unif[static_cast<size_t>(di)] = static_cast<float>(sup) / static_cast<float>(std::max(1, ps.n_u));
                }
            }
        }

        for (int di = 1; di + 1 < n_d; ++di) {
            const float rv = best_r[static_cast<size_t>(di)];
            if (rv < sat_thr) continue;
            if (best_pen[static_cast<size_t>(di)] < best_pen[static_cast<size_t>(di - 1)] ||
                best_pen[static_cast<size_t>(di)] < best_pen[static_cast<size_t>(di + 1)]) {
                continue;
            }
            if (best_unif[static_cast<size_t>(di)] < cfg.min_uniformity) continue;

            const float a_cand = ps.seed_v + static_cast<float>(dir * (min_d + di)) * ps.step_v;
            const float m_cand = best_m[static_cast<size_t>(di)];
            if (cfg.input_mode == EdgeInputMode::RawIntensity) {
                const float step_h = evaluateLineStepContrast(ps, a_cand, m_cand, dir, is_dark, cfg);
                if (step_h < ps.eff_step_thresh) continue;
            }

            if (cfg.nearest_edge) {
                cand.valid = true;
                cand.a = a_cand;
                cand.m = m_cand;
                cand.score = rv;
                cand.is_dark_out = is_dark;
                return cand;
            } else if (!cand.valid || best_pen[static_cast<size_t>(di)] > cand.score) {
                cand.valid = true;
                cand.a = a_cand;
                cand.m = m_cand;
                cand.score = best_pen[static_cast<size_t>(di)];
                cand.is_dark_out = is_dark;
            }
        }
        return cand;
    };

    RadonCandidate win;
    if (cfg.input_mode == EdgeInputMode::PreFilteredEdge || cfg.polarity == EdgePolarity::StartLight) {
        win = findFirstForPol(true);
    } else if (cfg.polarity == EdgePolarity::StartDark) {
        win = findFirstForPol(false);
    } else {
        const auto cd = findFirstForPol(true);
        const auto cb = findFirstForPol(false);
        if (cd.valid && !cb.valid) win = cd;
        else if (!cd.valid && cb.valid) win = cb;
        else if (cd.valid && cb.valid) {
            if (cfg.nearest_edge) {
                win = (std::abs(cd.a - ps.seed_v) <= std::abs(cb.a - ps.seed_v) + 1.5f * ps.step_v) ? cd : cb;
            } else {
                win = (cd.score >= cb.score) ? cd : cb;
            }
        }
    }

    if (!win.valid) return res;

    // Phase 2: Release migration stiffness (k = 0) and polish continuously with 2x2 Newton!
    float a = win.a;
    float m = win.m;
    polishSingleContinuousNewton(ps, dir, win.is_dark_out, cfg, a, m);

    res.valid = true;
    populateEdgeMetrics(ps, dir, win.is_dark_out, a, m, cfg, res);
    return res;
}

// ============================================================================
// ENGINE 3: BalloonSnake (Physics Rigid Rod on Trough -E with beta->0, k->0)
// ============================================================================
RadonCandidate migrateBalloonRod(const PreparedStrip& ps, int dir, bool is_dark,
                                 const EdgeSnapConfig& cfg) {
    RadonCandidate out;
    const auto& fld = ps.fieldFor(dir, is_dark, cfg);
    const float inv_step = 1.0f / ps.step_v;
    const float sigma_v = std::max(0.75f, cfg.smooth_sigma_steps) * ps.step_v;
    const float sat_thr = softSaturate(ps.eff_g_thresh, cfg.edge_saturation);
    const float sup_thr = 0.45f * sat_thr;

    // Strictly LOCAL balloon pressure scaled from interior noise / edge threshold (never inflated by distant outer decoys!)
    const float local_edge_scale = std::max(sat_thr * 1.45f, 0.25f * cfg.edge_saturation);
    const float ref_wall_force = 0.606f * local_edge_scale / sigma_v;
    const float noise_force = (cfg.adaptive_noise ? (1.25f * ps.estimated_noise / sigma_v) : 0.0f);
    const float beta = std::max(cfg.balloon_force_mult * ref_wall_force, noise_force);

    // Adaptive overdamped mobility: glide quickly across empty interior, slow down on trough contact so
    // the leading end has ample time to torque the rod smoothly into alignment with tilted edges!
    const float glide_free = 0.50f * ps.step_v;
    const float glide_contact = 0.16f * ps.step_v;
    const float k_spring = cfg.migration_slope_stiffness * ref_wall_force * (0.12f * ps.u_span);
    const float dt_m = 0.045f / std::max(1e-4f, ref_wall_force * 0.25f * ps.u_span);
    const float half_L = 0.5f * ps.u_span;

    float a = ps.seed_v + static_cast<float>(dir) * cfg.min_offset;
    float m = 0.0f;
    float prev_da = 0.0f;
    const float max_a_dist = cfg.max_offset;
    int stall_cnt = 0;
    const int min_steps_needed = static_cast<int>(std::ceil(cfg.max_offset / std::max(1e-4f, glide_contact))) + 40;
    const int max_steps = std::max(cfg.max_migration_steps, std::min(360, min_steps_needed));

    for (int step = 0; step < max_steps; ++step) {
        if (static_cast<float>(dir) * (a - ps.seed_v) > max_a_dist) break;

        double sum_w = 0.0, sum_e = 0.0, sum_ev = 0.0, sum_tau = 0.0;
        int sup = 0;
        for (int k = 0; k < ps.n_u; ++k) {
            const float wk = ps.w_spatial[static_cast<size_t>(k)];
            const float uk = ps.u_coords[static_cast<size_t>(k)];
            float val = 0.0f, d1 = 0.0f, d2 = 0.0f;
            evalCatmullRom1D(fld[static_cast<size_t>(k)], ps.vToIdx(a + m * uk), val, d1, d2);
            const float ev = d1 * inv_step;
            const float lever = cfg.bounded_pivot_torque
                ? (half_L * std::tanh(uk / std::max(1e-3f, 0.25f * ps.u_span)))
                : uk;
            sum_w   += static_cast<double>(wk);
            sum_e   += static_cast<double>(wk) * static_cast<double>(val);
            sum_ev  += static_cast<double>(wk) * static_cast<double>(ev);
            sum_tau += static_cast<double>(wk) * static_cast<double>(lever) * static_cast<double>(ev);
            if (val >= sup_thr) ++sup;
        }
        const float inv_w = (sum_w > 1e-6) ? static_cast<float>(1.0 / sum_w) : 1.0f;
        const float mean_e = static_cast<float>(sum_e) * inv_w;
        const float F_edge = static_cast<float>(sum_ev) * inv_w;
        const float F_net  = static_cast<float>(dir) * beta + F_edge;
        const float tau_net = static_cast<float>(sum_tau) * inv_w - k_spring * m;
        const float unif = static_cast<float>(sup) / static_cast<float>(std::max(1, ps.n_u));

        const bool in_contact = (sup >= std::max(2, ps.n_u / 5));
        const float cur_glide = in_contact ? glide_contact : glide_free;
        const float dt_a = cur_glide / std::max(1e-4f, beta);
        float da = clampf(dt_a * F_net, -cur_glide, cur_glide);
        const float dm = clampf(dt_m * tau_net, -0.025f, 0.025f);
        const bool in_trough = (mean_e >= 0.70f * sat_thr) && (unif >= cfg.min_uniformity);
        const bool reversed = (in_trough && da * prev_da < 0.0f);
        if (reversed) da *= 0.25f; // Critically damp explicit-Euler bounce at the trough bottom!
        a += da;
        m = clampf(m + dm, -ps.max_slope, ps.max_slope);
        prev_da = da;

        const bool wall_holding = reversed || (static_cast<float>(dir) * F_net <= 0.15f * beta) || (std::abs(da) < 0.04f * ps.step_v);
        if (in_trough && wall_holding) {
            ++stall_cnt;
            if (stall_cnt >= 2) {
                bool step_ok = true;
                if (cfg.input_mode == EdgeInputMode::RawIntensity) {
                    const float sh = evaluateLineStepContrast(ps, a, m, dir, is_dark, cfg);
                    step_ok = (sh >= ps.eff_step_thresh);
                }
                if (step_ok) {
                    out.valid = true;
                    out.a = a;
                    out.m = m;
                    out.score = mean_e;
                    out.is_dark_out = is_dark;
                    return out;
                }
                a += static_cast<float>(dir) * 1.6f * sigma_v;
                prev_da = 0.0f;
                stall_cnt = 0;
            }
        } else {
            stall_cnt = 0;
        }
    }
    return out;
}

SingleEdgeResult runSingleBalloonSnake(const PreparedStrip& ps, int dir, const EdgeSnapConfig& cfg) {
    SingleEdgeResult res;
    RadonCandidate win;
    if (cfg.input_mode == EdgeInputMode::PreFilteredEdge || cfg.polarity == EdgePolarity::StartLight) {
        win = migrateBalloonRod(ps, dir, true, cfg);
    } else if (cfg.polarity == EdgePolarity::StartDark) {
        win = migrateBalloonRod(ps, dir, false, cfg);
    } else {
        const auto cd = migrateBalloonRod(ps, dir, true, cfg);
        const auto cb = migrateBalloonRod(ps, dir, false, cfg);
        if (cd.valid && !cb.valid) win = cd;
        else if (!cd.valid && cb.valid) win = cb;
        else if (cd.valid && cb.valid) {
            win = (std::abs(cd.a - ps.seed_v) <= std::abs(cb.a - ps.seed_v) + 1.5f * ps.step_v) ? cd : cb;
        }
    }
    if (!win.valid) return res;

    // Release balloon pressure (beta = 0) and torsional spring (k = 0) -> free continuous Newton settlement!
    float a = win.a;
    float m = win.m;
    polishSingleContinuousNewton(ps, dir, win.is_dark_out, cfg, a, m);

    res.valid = true;
    populateEdgeMetrics(ps, dir, win.is_dark_out, a, m, cfg, res);
    return res;
}

// ============================================================================
// CORE PATCH DISPATCHERS (SINGLE + CORRIDOR)
// ============================================================================
SingleEdgeResult solveSingleInPrepared(const PreparedStrip& ps, int dir, const EdgeSnapConfig& cfg) {
    SingleEdgeResult res;
    if (ps.n_u < 3 || ps.n_v < 7) return res;

    if (cfg.method == EdgeSnapMethod::OutwardPoints) {
        auto pts = extractOutwardSlicePoints(ps, dir, cfg);
        float a = 0.0f, m = 0.0f, mad = 0.0f;
        int inl = 0;
        bool is_dark = true;
        if (!fitSinglePointsMSAC_IRLS(pts, ps.max_slope, cfg, a, m, inl, mad, is_dark)) return res;
        res.valid = true;
        populateEdgeMetrics(ps, dir, is_dark, a, m, cfg, res);
        res.inliers = inl;
        res.residual_mad = mad;
        return res;
    }

    if (cfg.method == EdgeSnapMethod::BalloonSnake) {
        return runSingleBalloonSnake(ps, dir, cfg);
    }

    return runSingleRadonNewton(ps, dir, cfg);
}

CorridorEdgeResult solveCorridorInPrepared(const PreparedStrip& ps, const EdgeSnapConfig& cfg) {
    CorridorEdgeResult cor;
    if (ps.n_u < 3 || ps.n_v < 7) return cor;

    auto finalizeCorridor = [&](bool par_used) {
        const bool l_ok = cor.left.valid;
        const bool r_ok = cor.right.valid;
        if (l_ok && r_ok) {
            const float w = cor.right.offset - cor.left.offset;
            const bool w_ok = (w > 1e-3f) &&
                (cfg.min_corridor_width <= 0.0f || w >= cfg.min_corridor_width) &&
                (cfg.max_corridor_width <= 0.0f || w <= cfg.max_corridor_width);
            const bool slope_ok = par_used || (std::abs(cor.right.slope - cor.left.slope) <= cfg.max_non_parallel_slope);
            if (w_ok && slope_ok) {
                cor.valid = true;
                cor.mid_offset = 0.5f * (cor.left.offset + cor.right.offset);
                cor.mid_slope = 0.5f * (cor.left.slope + cor.right.slope);
                cor.mid_angle_deg = std::atan(cor.mid_slope) * kRadToDeg;
                cor.width = w;
                cor.parallel_constrained = par_used;
            }
        }
    };

    if (!cfg.parallel) {
        cor.left = solveSingleInPrepared(ps, -1, cfg);
        cor.right = solveSingleInPrepared(ps, +1, cfg);
        finalizeCorridor(false);
        return cor;
    }

    // Parallel-constrained 3-DOF co-optimization (free aL, free aR, shared m!)
    if (cfg.method == EdgeSnapMethod::OutwardPoints) {
        auto ptsL = extractOutwardSlicePoints(ps, -1, cfg);
        auto ptsR = extractOutwardSlicePoints(ps, +1, cfg);
        float aL = 0.0f, aR = 0.0f, m = 0.0f;
        if (fitParallelPointsMSAC_IRLS(ptsL, ptsR, ps.max_slope, cfg, aL, aR, m)) {
            // Pass 2: re-seed slices on rotated midline for zero skew bias!
            const float mid_a = 0.5f * (aL + aR);
            auto ptsL2 = extractOutwardSlicePoints(ps, -1, cfg, true, mid_a, m);
            auto ptsR2 = extractOutwardSlicePoints(ps, +1, cfg, true, mid_a, m);
            float aL2 = 0.0f, aR2 = 0.0f, m2 = 0.0f;
            if (fitParallelPointsMSAC_IRLS(ptsL2, ptsR2, ps.max_slope, cfg, aL2, aR2, m2)) {
                aL = aL2; aR = aR2; m = m2;
                ptsL = std::move(ptsL2);
                ptsR = std::move(ptsR2);
            }
            int darkL = 0, darkR = 0;
            for (const auto& p : ptsL) if (p.is_dark_out) ++darkL;
            for (const auto& p : ptsR) if (p.is_dark_out) ++darkR;
            const bool is_dL = (darkL * 2 >= static_cast<int>(ptsL.size()));
            const bool is_dR = (darkR * 2 >= static_cast<int>(ptsR.size()));
            cor.left.valid = true;
            cor.right.valid = true;
            populateEdgeMetrics(ps, -1, is_dL, aL, m, cfg, cor.left);
            populateEdgeMetrics(ps, +1, is_dR, aR, m, cfg, cor.right);
            finalizeCorridor(true);
        }
        return cor;
    }

    if (cfg.method == EdgeSnapMethod::ContinuousRadonNewton) {
        const int n_ang = std::max(3, (cfg.angle_steps % 2 == 1) ? cfg.angle_steps : (cfg.angle_steps + 1));
        const float k_scale = cfg.migration_slope_stiffness * std::max(softSaturate(ps.eff_g_thresh, cfg.edge_saturation) * 2.0f, 4.0f);
        bool found = false;
        float best_sc = -1e9f;
        float aL = 0.0f, aR = 0.0f, m_best = 0.0f;
        bool dL = true, dR = true;

        for (int ai = 0; ai < n_ang; ++ai) {
            const float f = -1.0f + 2.0f * static_cast<float>(ai) / static_cast<float>(n_ang - 1);
            const float m = f * ps.max_slope;
            const auto cL = scanRadonForSlope(ps, -1, m, cfg);
            const auto cR = scanRadonForSlope(ps, +1, m, cfg);
            if (!cL.valid || !cR.valid) continue;
            const float w = cR.a - cL.a;
            if (w <= 1e-3f) continue;
            if (cfg.min_corridor_width > 0.0f && w < cfg.min_corridor_width) continue;
            if (cfg.max_corridor_width > 0.0f && w > cfg.max_corridor_width) continue;
            const float sc = cL.score + cR.score - k_scale * f * f;
            if (sc > best_sc) {
                best_sc = sc;
                aL = cL.a; aR = cR.a; m_best = m;
                dL = cL.is_dark_out; dR = cR.is_dark_out;
                found = true;
            }
        }
        if (found) {
            // Release migration stiffness (k = 0) and polish jointly in 3x3 continuous Newton!
            polishParallelContinuousNewton(ps, dL, dR, cfg, aL, aR, m_best);
            cor.left.valid = true;
            cor.right.valid = true;
            populateEdgeMetrics(ps, -1, dL, aL, m_best, cfg, cor.left);
            populateEdgeMetrics(ps, +1, dR, aR, m_best, cfg, cor.right);
            finalizeCorridor(true);
        }
        return cor;
    }

    // BalloonSnake with parallel = true: migrate both rods outward, average initial slope,
    // then release (beta = 0, k = 0) into coupled 3x3 continuous Newton co-optimization!
    const auto rL = runSingleBalloonSnake(ps, -1, cfg);
    const auto rR = runSingleBalloonSnake(ps, +1, cfg);
    if (rL.valid && rR.valid) {
        float aL = rL.offset;
        float aR = rR.offset;
        float m = 0.5f * (rL.slope + rR.slope);
        polishParallelContinuousNewton(ps, rL.is_dark_out, rR.is_dark_out, cfg, aL, aR, m);
        cor.left.valid = true;
        cor.right.valid = true;
        populateEdgeMetrics(ps, -1, rL.is_dark_out, aL, m, cfg, cor.left);
        populateEdgeMetrics(ps, +1, rR.is_dark_out, aR, m, cfg, cor.right);
        finalizeCorridor(true);
    }
    return cor;
}

// Sample an oriented strip around segment (p0 -> p1) in search space (rectified via H if valid, else raw px).
struct SearchFrame {
    Point2f mid = {};
    float L = 0.0f;
    float ux = 1.0f, uy = 0.0f;
    float vx = 0.0f, vy = 1.0f;
    const Homography3x3* H = nullptr;

    Point2f rectPt(float u, float v) const {
        return {mid.x + u * ux + v * vx, mid.y + u * uy + v * vy};
    }
    Point2f imgPt(Point2f rpt) const {
        return (H != nullptr && H->valid) ? H->map(rpt) : rpt;
    }
};

bool buildSearchFrame(Point2f p0, Point2f p1, const Homography3x3* H, SearchFrame& sf) {
    const float dx = p1.x - p0.x;
    const float dy = p1.y - p0.y;
    const float L = std::hypot(dx, dy);
    if (L < 1e-3f) return false;
    sf.mid = {0.5f * (p0.x + p1.x), 0.5f * (p0.y + p1.y)};
    sf.L = L;
    sf.ux = dx / L;
    sf.uy = dy / L;
    sf.vx = -sf.uy;
    sf.vy = sf.ux;
    sf.H = H;
    return true;
}

ImageF32 sampleStripPatch(const ImageF32& img, const SearchFrame& sf, const EdgeSnapConfig& cfg,
                          float& out_v_min, float& out_step_v) {
    const int n_u = clampi(cfg.longitudinal_samples, 5, 65);
    const float max_slope = std::tan(clampf(cfg.max_angle_deg, 0.5f, 45.0f) * kDegToRad);
    const float step_v = std::max(1e-3f, cfg.step_v);
    const float half_scan = cfg.max_offset + cfg.outer_step_hi + 3.0f * step_v + 0.5f * sf.L * max_slope;
    const int n_v = clampi(static_cast<int>(std::round(2.0f * half_scan / step_v)) + 1, 19, 401);
    const float eff_step_v = (2.0f * half_scan) / static_cast<float>(n_v - 1);
    out_v_min = -half_scan;
    out_step_v = eff_step_v;

    ImageF32 patch(n_u, n_v, 0.0f);
    const float u_step = (n_u > 1) ? (sf.L / static_cast<float>(n_u - 1)) : 0.0f;
    const bool use_3tap = (cfg.longitudinal_avg_taps >= 3 && u_step > 1e-4f);
    const float tap_du = 0.20f * u_step;

    for (int k = 0; k < n_u; ++k) {
        const float uk = -0.5f * sf.L + static_cast<float>(k) * u_step;
        for (int vi = 0; vi < n_v; ++vi) {
            const float vm = out_v_min + static_cast<float>(vi) * eff_step_v;
            if (use_3tap) {
                const Point2f ip0 = sf.imgPt(sf.rectPt(uk - tap_du, vm));
                const Point2f ip1 = sf.imgPt(sf.rectPt(uk,          vm));
                const Point2f ip2 = sf.imgPt(sf.rectPt(uk + tap_du, vm));
                patch.at(k, vi) = (sampleBilinearClamped(img, ip0.x, ip0.y) +
                                   sampleBilinearClamped(img, ip1.x, ip1.y) +
                                   sampleBilinearClamped(img, ip2.x, ip2.y)) * (1.0f / 3.0f);
            } else {
                const Point2f ip = sf.imgPt(sf.rectPt(uk, vm));
                patch.at(k, vi) = sampleBilinearClamped(img, ip.x, ip.y);
            }
        }
    }
    return patch;
}

void projectSingleEndpoints(const SearchFrame& sf, SingleEdgeResult& r) {
    if (!r.valid) return;
    const float hl = 0.5f * sf.L;
    r.p0_rect = sf.rectPt(-hl, r.offset - hl * r.slope);
    r.p1_rect = sf.rectPt(+hl, r.offset + hl * r.slope);
    r.p0_img = sf.imgPt(r.p0_rect);
    r.p1_img = sf.imgPt(r.p1_rect);
}

} // namespace

SingleEdgeResult snapSingleEdgeInPatch(const ImageF32& patch,
                                       float u_span,
                                       float v_min,
                                       float step_v,
                                       float seed_v,
                                       int search_dir,
                                       const EdgeSnapConfig& cfg) {
    if (patch.empty()) return {};
    const int dir = (search_dir >= 0) ? +1 : -1;
    const auto ps = prepareStripFromPatch(patch, u_span, v_min, step_v, seed_v, cfg);
    auto r = solveSingleInPrepared(ps, dir, cfg);
    if (r.valid) {
        const float hl = 0.5f * ps.u_span;
        r.p0_rect = {-hl, r.offset - hl * r.slope};
        r.p1_rect = {+hl, r.offset + hl * r.slope};
        r.p0_img = r.p0_rect;
        r.p1_img = r.p1_rect;
    }
    return r;
}

CorridorEdgeResult snapCorridorEdgesInPatch(const ImageF32& patch,
                                            float u_span,
                                            float v_min,
                                            float step_v,
                                            float seed_v,
                                            const EdgeSnapConfig& cfg) {
    if (patch.empty()) return {};
    const auto ps = prepareStripFromPatch(patch, u_span, v_min, step_v, seed_v, cfg);
    auto cor = solveCorridorInPrepared(ps, cfg);
    const float hl = 0.5f * ps.u_span;
    if (cor.left.valid) {
        cor.left.p0_rect = {-hl, cor.left.offset - hl * cor.left.slope};
        cor.left.p1_rect = {+hl, cor.left.offset + hl * cor.left.slope};
        cor.left.p0_img = cor.left.p0_rect;
        cor.left.p1_img = cor.left.p1_rect;
    }
    if (cor.right.valid) {
        cor.right.p0_rect = {-hl, cor.right.offset - hl * cor.right.slope};
        cor.right.p1_rect = {+hl, cor.right.offset + hl * cor.right.slope};
        cor.right.p0_img = cor.right.p0_rect;
        cor.right.p1_img = cor.right.p1_rect;
    }
    if (cor.valid) {
        cor.mid_p0_rect = {-hl, cor.mid_offset - hl * cor.mid_slope};
        cor.mid_p1_rect = {+hl, cor.mid_offset + hl * cor.mid_slope};
        cor.mid_p0_img = cor.mid_p0_rect;
        cor.mid_p1_img = cor.mid_p1_rect;
    }
    return cor;
}

SingleEdgeResult snapSingleEdge(const ImageF32& img,
                                Point2f guess_p0,
                                Point2f guess_p1,
                                int search_dir,
                                const EdgeSnapConfig& cfg,
                                const Homography3x3* H) {
    SearchFrame sf;
    if (img.empty() || !buildSearchFrame(guess_p0, guess_p1, H, sf)) return {};
    float v_min = 0.0f, step_v = 1.0f;
    auto patch = sampleStripPatch(img, sf, cfg, v_min, step_v);
    const auto ps = prepareStripFromPatch(patch, sf.L, v_min, step_v, 0.0f, cfg);
    auto r = solveSingleInPrepared(ps, (search_dir >= 0) ? +1 : -1, cfg);
    projectSingleEndpoints(sf, r);
    return r;
}

CorridorEdgeResult snapCorridorEdges(const ImageF32& img,
                                     Point2f guess_p0,
                                     Point2f guess_p1,
                                     const EdgeSnapConfig& cfg,
                                     const Homography3x3* H) {
    SearchFrame sf;
    if (img.empty() || !buildSearchFrame(guess_p0, guess_p1, H, sf)) return {};
    float v_min = 0.0f, step_v = 1.0f;
    auto patch = sampleStripPatch(img, sf, cfg, v_min, step_v);
    const auto ps = prepareStripFromPatch(patch, sf.L, v_min, step_v, 0.0f, cfg);
    auto cor = solveCorridorInPrepared(ps, cfg);
    projectSingleEndpoints(sf, cor.left);
    projectSingleEndpoints(sf, cor.right);
    if (cor.valid) {
        const float hl = 0.5f * sf.L;
        cor.mid_p0_rect = sf.rectPt(-hl, cor.mid_offset - hl * cor.mid_slope);
        cor.mid_p1_rect = sf.rectPt(+hl, cor.mid_offset + hl * cor.mid_slope);
        cor.mid_p0_img = sf.imgPt(cor.mid_p0_rect);
        cor.mid_p1_img = sf.imgPt(cor.mid_p1_rect);
    }
    return cor;
}

SingleEdgeResult snapSingleEdgeInQuad(const ImageF32& img,
                                      const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                      Point2f guess_p0_rect,
                                      Point2f guess_p1_rect,
                                      int search_dir,
                                      const EdgeSnapConfig& cfg,
                                      float rect_w,
                                      float rect_h) {
    const Homography3x3 H = Homography3x3::fromRectToQuad(quad_tl_tr_bl_br, rect_w, rect_h);
    if (!H.valid) return {};
    return snapSingleEdge(img, guess_p0_rect, guess_p1_rect, search_dir, cfg, &H);
}

CorridorEdgeResult snapCorridorEdgesInQuad(const ImageF32& img,
                                           const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                           Point2f guess_p0_rect,
                                           Point2f guess_p1_rect,
                                           const EdgeSnapConfig& cfg,
                                           float rect_w,
                                           float rect_h) {
    const Homography3x3 H = Homography3x3::fromRectToQuad(quad_tl_tr_bl_br, rect_w, rect_h);
    if (!H.valid) return {};
    return snapCorridorEdges(img, guess_p0_rect, guess_p1_rect, cfg, &H);
}

namespace {

bool fitRectanglePointsMSAC_IRLS(const std::array<std::vector<SliceEdgePt>, 4>& pts,
                                 float max_slope,
                                 const EdgeSnapConfig& cfg1,
                                 const EdgeSnapConfig& cfg2,
                                 float out_a[4],
                                 float& out_m) {
    for (int s = 0; s < 4; ++s) {
        if (pts[static_cast<size_t>(s)].size() < 2) return false;
    }
    const double tol1 = std::max(1e-3, static_cast<double>(cfg1.msac_inlier_tol));
    const double tol2 = std::max(1e-3, static_cast<double>(cfg2.msac_inlier_tol));
    const double tols[4] = {tol1, tol1, tol2, tol2};

    std::vector<double> cand_m = {0.0};
    for (int s = 0; s < 4; ++s) {
        const auto& p = pts[static_cast<size_t>(s)];
        for (size_t i = 0; i < p.size(); ++i) {
            for (size_t j = i + 1; j < p.size(); ++j) {
                const double du = static_cast<double>(p[j].u) - static_cast<double>(p[i].u);
                if (std::abs(du) < 1e-3) continue;
                const double m = (static_cast<double>(p[j].v) - static_cast<double>(p[i].v)) / du;
                if (std::abs(m) <= static_cast<double>(max_slope)) cand_m.push_back(m);
            }
        }
    }

    auto medOff = [](const std::vector<SliceEdgePt>& p, double m) -> double {
        std::vector<float> offs;
        offs.reserve(p.size());
        for (const auto& pt : p) offs.push_back(pt.v - static_cast<float>(m) * pt.u);
        return static_cast<double>(medianOf(std::move(offs)));
    };

    double best_a[4] = {0, 0, 0, 0};
    double best_m = 0.0;
    int best_inl = -1;
    double best_loss = 1e18;

    for (double m : cand_m) {
        double cur_a[4];
        int inl = 0;
        double loss = 0.0;
        for (int s = 0; s < 4; ++s) {
            cur_a[s] = medOff(pts[static_cast<size_t>(s)], m);
            const double t2 = tols[s] * tols[s];
            for (const auto& pt : pts[static_cast<size_t>(s)]) {
                const double r = static_cast<double>(pt.v) - (cur_a[s] + m * static_cast<double>(pt.u));
                const double r2 = r * r;
                const double wk = std::max(0.05, static_cast<double>(pt.w_spatial));
                if (r2 <= t2) { ++inl; loss += wk * (r2 / t2); } else { loss += wk; }
            }
        }
        if (inl > best_inl || (inl == best_inl && loss < best_loss)) {
            best_inl = inl;
            best_loss = loss;
            for (int s = 0; s < 4; ++s) best_a[s] = cur_a[s];
            best_m = m;
        }
    }
    if (best_inl < 8) return false;

    double a[4] = {best_a[0], best_a[1], best_a[2], best_a[3]};
    double m = best_m;
    const EdgeSnapConfig* cfgs[4] = {&cfg1, &cfg1, &cfg2, &cfg2};

    for (int iter = 0; iter < 5; ++iter) {
        double d[4] = {0, 0, 0, 0};
        double c[4] = {0, 0, 0, 0};
        double g[4] = {0, 0, 0, 0};
        double hmm = 0.0, gm = 0.0;
        for (int s = 0; s < 4; ++s) {
            for (const auto& pt : pts[static_cast<size_t>(s)]) {
                const double r = std::abs(static_cast<double>(pt.v) - (a[s] + m * static_cast<double>(pt.u)));
                if (r > 3.5 * tols[s]) continue;
                const double w = static_cast<double>(pt.w_spatial) *
                                 static_cast<double>(evalRobustWeight(static_cast<float>(r), *cfgs[s]));
                if (w <= 1e-8) continue;
                const double u = static_cast<double>(pt.u), v = static_cast<double>(pt.v);
                d[s] += w;
                c[s] += w * u;
                g[s] += w * v;
                hmm  += w * u * u;
                gm   += w * u * v;
            }
        }
        double na[4], nm = 0.0;
        if (!solveArrowhead5x5(d, c, hmm, g, gm, na, nm)) break;
        if (std::abs(nm) > static_cast<double>(max_slope)) break;
        for (int s = 0; s < 4; ++s) a[s] = na[s];
        m = nm;
    }

    for (int s = 0; s < 4; ++s) out_a[s] = static_cast<float>(a[s]);
    out_m = static_cast<float>(m);
    return true;
}

void polishRectangleContinuousNewton(const PreparedStrip& ps1,
                                     const PreparedStrip& ps2,
                                     const bool dark[4],
                                     const EdgeSnapConfig& cfg1,
                                     const EdgeSnapConfig& cfg2,
                                     float a[4],
                                     float& m) {
    // 4 walls: 0 = ps1 dir -1 (top), 1 = ps1 dir +1 (bottom), 2 = ps2 dir -1 (right), 3 = ps2 dir +1 (left)
    const PreparedStrip* pss[4] = {&ps1, &ps1, &ps2, &ps2};
    const EdgeSnapConfig* cfgs[4] = {&cfg1, &cfg1, &cfg2, &cfg2};
    const int dirs[4] = {-1, +1, -1, +1};
    const float max_slope = std::min(ps1.max_slope, ps2.max_slope);
    const float max_dm = 2.0f * kDegToRad;

    auto evalJoint = [&](const float ca[4], float cm, const std::array<std::vector<float>, 4>& W) -> double {
        double tot = 0.0;
        for (int s = 0; s < 4; ++s) {
            const auto& ps = *pss[s];
            const auto& fld = ps.fieldFor(dirs[s], dark[s], *cfgs[s]);
            for (int k = 0; k < ps.n_u; ++k) {
                const float wk = W[static_cast<size_t>(s)][static_cast<size_t>(k)];
                if (wk <= 0.0f) continue;
                float val = 0.0f, d1 = 0.0f, d2 = 0.0f;
                evalCatmullRom1D(fld[static_cast<size_t>(k)], ps.vToIdx(ca[s] + cm * ps.u_coords[static_cast<size_t>(k)]), val, d1, d2);
                tot += static_cast<double>(wk) * static_cast<double>(val);
            }
        }
        return tot;
    };

    for (int iter = 0; iter < 5; ++iter) {
        std::array<std::vector<float>, 4> W;
        double d[4] = {0, 0, 0, 0};
        double c[4] = {0, 0, 0, 0};
        double g[4] = {0, 0, 0, 0};
        double hmm = 0.0, gm = 0.0;
        bool ok_all = true;

        for (int s = 0; s < 4; ++s) {
            const auto& ps = *pss[s];
            const auto& cfg = *cfgs[s];
            const auto& fld = ps.fieldFor(dirs[s], dark[s], cfg);
            const float inv_s = 1.0f / ps.step_v;
            const float inv_s2 = inv_s * inv_s;
            const float min_e = 0.25f * softSaturate(ps.eff_g_thresh, cfg.edge_saturation);

            std::vector<float> e_v(static_cast<size_t>(ps.n_u), 0.0f);
            std::vector<float> ev_v(static_cast<size_t>(ps.n_u), 0.0f);
            std::vector<float> evv_v(static_cast<size_t>(ps.n_u), 0.0f);
            std::vector<float> act;
            for (int k = 0; k < ps.n_u; ++k) {
                float val = 0.0f, d1 = 0.0f, d2 = 0.0f;
                evalCatmullRom1D(fld[static_cast<size_t>(k)], ps.vToIdx(a[s] + m * ps.u_coords[static_cast<size_t>(k)]), val, d1, d2);
                e_v[static_cast<size_t>(k)] = val;
                ev_v[static_cast<size_t>(k)] = d1 * inv_s;
                evv_v[static_cast<size_t>(k)] = d2 * inv_s2;
                if (val > min_e) act.push_back(val);
            }
            W[static_cast<size_t>(s)].assign(static_cast<size_t>(ps.n_u), 0.0f);
            if (act.size() < 2) { ok_all = false; break; }
            const float med_e = std::max(1e-3f, medianOf(act));
            int n_act = 0;
            for (int k = 0; k < ps.n_u; ++k) {
                const float ek = e_v[static_cast<size_t>(k)];
                const float evk = ev_v[static_cast<size_t>(k)];
                const float evvk = evv_v[static_cast<size_t>(k)];
                if (ek < min_e || evvk >= -1e-4f) continue;
                const float r_k = clampf(std::abs(-evk / evvk), 0.0f, 4.0f * ps.step_v);
                const float w_rob = evalRobustWeight(r_k, cfg);
                float w_cons = 1.0f;
                if (cfg.consistency_weighting) {
                    const float de = (ek - med_e) / std::max(0.50f * med_e, 1.0f);
                    w_cons = 1.0f / (1.0f + de * de);
                }
                const float wk = ps.w_spatial[static_cast<size_t>(k)] * w_rob * w_cons;
                if (wk <= 1e-6f) continue;
                W[static_cast<size_t>(s)][static_cast<size_t>(k)] = wk;
                ++n_act;
                const double uk = static_cast<double>(ps.u_coords[static_cast<size_t>(k)]);
                const double nc = static_cast<double>(wk) * static_cast<double>(-evvk);
                d[s] += nc;
                c[s] += nc * uk;
                hmm  += nc * uk * uk;
                g[s] += static_cast<double>(wk) * static_cast<double>(evk);
                gm   += static_cast<double>(wk) * static_cast<double>(evk) * uk;
            }
            if (n_act < 2) { ok_all = false; break; }
        }
        if (!ok_all) break;

        double max_d = 1.0;
        for (int s = 0; s < 4; ++s) max_d = std::max(max_d, d[s]);
        const double damp = 1e-3 * max_d;
        for (int s = 0; s < 4; ++s) d[s] += damp;
        const double u_ref = std::max(ps1.u_span, ps2.u_span);
        double da[4], dm = 0.0;
        if (!solveArrowhead5x5(d, c, hmm + damp * 0.25 * u_ref * u_ref, g, gm, da, dm)) break;

        for (int s = 0; s < 4; ++s) {
            const float md = 0.85f * pss[s]->step_v;
            da[s] = clampf(static_cast<float>(da[s]), -md, md);
        }
        dm = clampf(static_cast<float>(dm), -max_dm, max_dm);

        const double f0 = evalJoint(a, m, W);
        float scale = 1.0f;
        bool accepted = false;
        for (int bt = 0; bt < 4; ++bt) {
            float na[4];
            for (int s = 0; s < 4; ++s) na[s] = a[s] + scale * static_cast<float>(da[s]);
            const float nm = clampf(m + scale * static_cast<float>(dm), -max_slope, max_slope);
            if (evalJoint(na, nm, W) >= f0 - 1e-7) {
                for (int s = 0; s < 4; ++s) a[s] = na[s];
                m = nm;
                accepted = true;
                break;
            }
            scale *= 0.5f;
        }
        if (!accepted) break;
    }
}

void finalizeFourSideCorners(const SearchFrame& sf1, const SearchFrame& sf2,
                             FourSideEdgeResult& out) {
    if (!out.top.valid || !out.bottom.valid || !out.left.valid || !out.right.valid) return;
    projectSingleEndpoints(sf1, out.top);
    projectSingleEndpoints(sf1, out.bottom);
    projectSingleEndpoints(sf2, out.right);
    projectSingleEndpoints(sf2, out.left);

    Point2f tl, tr, bl, br;
    if (!intersectLines2D(out.top.p0_rect, out.top.p1_rect, out.left.p0_rect, out.left.p1_rect, tl) ||
        !intersectLines2D(out.top.p0_rect, out.top.p1_rect, out.right.p0_rect, out.right.p1_rect, tr) ||
        !intersectLines2D(out.bottom.p0_rect, out.bottom.p1_rect, out.left.p0_rect, out.left.p1_rect, bl) ||
        !intersectLines2D(out.bottom.p0_rect, out.bottom.p1_rect, out.right.p0_rect, out.right.p1_rect, br)) {
        return;
    }

    out.corners_rect = {tl, tr, bl, br};
    for (int i = 0; i < 4; ++i) {
        out.corners_img[static_cast<size_t>(i)] = sf1.imgPt(out.corners_rect[static_cast<size_t>(i)]);
    }
    out.center_rect = {
        0.25f * (tl.x + tr.x + bl.x + br.x),
        0.25f * (tl.y + tr.y + bl.y + br.y)
    };
    out.center_img = sf1.imgPt(out.center_rect);

    const float len_t = std::hypot(tr.x - tl.x, tr.y - tl.y);
    const float len_b = std::hypot(br.x - bl.x, br.y - bl.y);
    const float wid_l = std::hypot(bl.x - tl.x, bl.y - tl.y);
    const float wid_r = std::hypot(br.x - tr.x, br.y - tr.y);
    out.length_axis1 = 0.5f * (len_t + len_b);
    out.width_axis2 = 0.5f * (wid_l + wid_r);

    const float ax1_x = 0.5f * ((tr.x - tl.x) + (br.x - bl.x));
    const float ax1_y = 0.5f * ((tr.y - tl.y) + (br.y - bl.y));
    const float ax2_x = 0.5f * ((bl.x - tl.x) + (br.x - tr.x));
    const float ax2_y = 0.5f * ((bl.y - tl.y) + (br.y - tr.y));
    out.angle_axis1_deg = std::atan2(ax1_y, ax1_x) * kRadToDeg;
    out.angle_axis2_deg = std::atan2(ax2_y, ax2_x) * kRadToDeg;
    out.valid = (out.length_axis1 > 1e-3f && out.width_axis2 > 1e-3f);
}

} // namespace

FourSideEdgeResult snapFourSideEdges(const ImageF32& img,
                                     const BoxGuess& guess,
                                     FourSideConstraint constraint,
                                     const EdgeSnapConfig& cfg_axis1,
                                     const EdgeSnapConfig* cfg_axis2,
                                     const Homography3x3* H) {
    FourSideEdgeResult out;
    out.constraint = constraint;
    if (img.empty() || guess.span_1 < 1e-3f || guess.span_2 < 1e-3f) return out;

    const EdgeSnapConfig& cfg2 = (cfg_axis2 != nullptr) ? *cfg_axis2 : cfg_axis1;

    // Axis 1 centerline (through interior seed `guess.center` at `guess.angle_deg`)
    const float rad1 = guess.angle_deg * kDegToRad;
    const float c1 = std::cos(rad1), s1 = std::sin(rad1);
    const float h1 = 0.5f * guess.span_1;
    const Point2f a1_p0 = {guess.center.x - h1 * c1, guess.center.y - h1 * s1};
    const Point2f a1_p1 = {guess.center.x + h1 * c1, guess.center.y + h1 * s1};

    // Axis 2 centerline (orthogonal for Rectangle; optional skew_deg for FreeQuad / Parallelogram)
    const float eff_skew = (constraint == FourSideConstraint::Rectangle) ? 0.0f : guess.skew_deg;
    const float rad2 = (guess.angle_deg + 90.0f + eff_skew) * kDegToRad;
    const float c2 = std::cos(rad2), s2 = std::sin(rad2);
    const float h2 = 0.5f * guess.span_2;
    const Point2f a2_p0 = {guess.center.x - h2 * c2, guess.center.y - h2 * s2};
    const Point2f a2_p1 = {guess.center.x + h2 * c2, guess.center.y + h2 * s2};

    SearchFrame sf1, sf2;
    if (!buildSearchFrame(a1_p0, a1_p1, H, sf1) || !buildSearchFrame(a2_p0, a2_p1, H, sf2)) return out;

    float v_min1 = 0.0f, step_v1 = 1.0f, v_min2 = 0.0f, step_v2 = 1.0f;
    auto patch1 = sampleStripPatch(img, sf1, cfg_axis1, v_min1, step_v1);
    auto patch2 = sampleStripPatch(img, sf2, cfg2,      v_min2, step_v2);
    const auto ps1 = prepareStripFromPatch(patch1, sf1.L, v_min1, step_v1, 0.0f, cfg_axis1);
    const auto ps2 = prepareStripFromPatch(patch2, sf2.L, v_min2, step_v2, 0.0f, cfg2);

    if (constraint == FourSideConstraint::FreeQuad || constraint == FourSideConstraint::Parallelogram) {
        EdgeSnapConfig c_ax1 = cfg_axis1;
        EdgeSnapConfig c_ax2 = cfg2;
        c_ax1.parallel = (constraint == FourSideConstraint::Parallelogram);
        c_ax2.parallel = (constraint == FourSideConstraint::Parallelogram);
        if (constraint == FourSideConstraint::FreeQuad) {
            c_ax1.max_non_parallel_slope = 1e6f;
            c_ax2.max_non_parallel_slope = 1e6f;
        }
        const auto cor1 = solveCorridorInPrepared(ps1, c_ax1);
        const auto cor2 = solveCorridorInPrepared(ps2, c_ax2);
        out.top = cor1.left;
        out.bottom = cor1.right;
        out.right = cor2.left;  // Axis 2 dir = -1 points along +u1 (Right wall!)
        out.left = cor2.right;  // Axis 2 dir = +1 points along -u1 (Left wall!)
        finalizeFourSideCorners(sf1, sf2, out);
        return out;
    }

    // FourSideConstraint::Rectangle: 5-DOF coupled co-optimization (a_top, a_bot, a_right, a_left, shared m)!
    const float max_slope = std::min(ps1.max_slope, ps2.max_slope);
    float a[4] = {0, 0, 0, 0};
    float m_shared = 0.0f;
    bool dark[4] = {true, true, true, true};
    bool ok = false;

    if (cfg_axis1.method == EdgeSnapMethod::OutwardPoints) {
        std::array<std::vector<SliceEdgePt>, 4> pts;
        pts[0] = extractOutwardSlicePoints(ps1, -1, cfg_axis1);
        pts[1] = extractOutwardSlicePoints(ps1, +1, cfg_axis1);
        pts[2] = extractOutwardSlicePoints(ps2, -1, cfg2);
        pts[3] = extractOutwardSlicePoints(ps2, +1, cfg2);
        if (fitRectanglePointsMSAC_IRLS(pts, max_slope, cfg_axis1, cfg2, a, m_shared)) {
            for (int s = 0; s < 4; ++s) {
                int dk = 0;
                for (const auto& p : pts[static_cast<size_t>(s)]) if (p.is_dark_out) ++dk;
                dark[s] = (dk * 2 >= static_cast<int>(pts[static_cast<size_t>(s)].size()));
            }
            ok = true;
        }
    } else if (cfg_axis1.method == EdgeSnapMethod::BalloonSnake) {
        const auto r0 = runSingleBalloonSnake(ps1, -1, cfg_axis1);
        const auto r1 = runSingleBalloonSnake(ps1, +1, cfg_axis1);
        const auto r2 = runSingleBalloonSnake(ps2, -1, cfg2);
        const auto r3 = runSingleBalloonSnake(ps2, +1, cfg2);
        if (r0.valid && r1.valid && r2.valid && r3.valid) {
            a[0] = r0.offset; a[1] = r1.offset; a[2] = r2.offset; a[3] = r3.offset;
            m_shared = 0.25f * (r0.slope + r1.slope + r2.slope + r3.slope);
            dark[0] = r0.is_dark_out; dark[1] = r1.is_dark_out;
            dark[2] = r2.is_dark_out; dark[3] = r3.is_dark_out;
            polishRectangleContinuousNewton(ps1, ps2, dark, cfg_axis1, cfg2, a, m_shared);
            ok = true;
        }
    } else {
        // ContinuousRadonNewton 5-DOF joint slope sweep + 5x5 continuous Catmull-Rom Newton polish!
        const int n_ang = std::max(3, (cfg_axis1.angle_steps % 2 == 1) ? cfg_axis1.angle_steps : (cfg_axis1.angle_steps + 1));
        const float k_scale = cfg_axis1.migration_slope_stiffness *
            std::max(softSaturate(ps1.eff_g_thresh, cfg_axis1.edge_saturation) * 2.0f, 4.0f);
        float best_sc = -1e9f;
        for (int ai = 0; ai < n_ang; ++ai) {
            const float f = -1.0f + 2.0f * static_cast<float>(ai) / static_cast<float>(n_ang - 1);
            const float m = f * max_slope;
            const auto c0 = scanRadonForSlope(ps1, -1, m, cfg_axis1);
            const auto c1 = scanRadonForSlope(ps1, +1, m, cfg_axis1);
            const auto c2 = scanRadonForSlope(ps2, -1, m, cfg2);
            const auto c3 = scanRadonForSlope(ps2, +1, m, cfg2);
            if (!c0.valid || !c1.valid || !c2.valid || !c3.valid) continue;
            if (c1.a <= c0.a + 1e-3f || c3.a <= c2.a + 1e-3f) continue;
            const float sc = (c0.score + c1.score + c2.score + c3.score) - 2.0f * k_scale * f * f;
            if (sc > best_sc) {
                best_sc = sc;
                a[0] = c0.a; a[1] = c1.a; a[2] = c2.a; a[3] = c3.a;
                m_shared = m;
                dark[0] = c0.is_dark_out; dark[1] = c1.is_dark_out;
                dark[2] = c2.is_dark_out; dark[3] = c3.is_dark_out;
                ok = true;
            }
        }
        if (ok) {
            polishRectangleContinuousNewton(ps1, ps2, dark, cfg_axis1, cfg2, a, m_shared);
        }
    }

    if (ok) {
        out.top.valid = true;
        out.bottom.valid = true;
        out.right.valid = true;
        out.left.valid = true;
        populateEdgeMetrics(ps1, -1, dark[0], a[0], m_shared, cfg_axis1, out.top);
        populateEdgeMetrics(ps1, +1, dark[1], a[1], m_shared, cfg_axis1, out.bottom);
        populateEdgeMetrics(ps2, -1, dark[2], a[2], m_shared, cfg2,      out.right);
        populateEdgeMetrics(ps2, +1, dark[3], a[3], m_shared, cfg2,      out.left);
        finalizeFourSideCorners(sf1, sf2, out);
    }
    return out;
}

FourSideEdgeResult snapQuadEdges(const ImageF32& img,
                                 const BoxGuess& guess,
                                 const EdgeSnapConfig& cfg_axis1,
                                 const EdgeSnapConfig* cfg_axis2,
                                 const Homography3x3* H) {
    return snapFourSideEdges(img, guess, FourSideConstraint::FreeQuad, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapParallelogramEdges(const ImageF32& img,
                                          const BoxGuess& guess,
                                          const EdgeSnapConfig& cfg_axis1,
                                          const EdgeSnapConfig* cfg_axis2,
                                          const Homography3x3* H) {
    return snapFourSideEdges(img, guess, FourSideConstraint::Parallelogram, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapRectangleEdges(const ImageF32& img,
                                      const BoxGuess& guess,
                                      const EdgeSnapConfig& cfg_axis1,
                                      const EdgeSnapConfig* cfg_axis2,
                                      const Homography3x3* H) {
    return snapFourSideEdges(img, guess, FourSideConstraint::Rectangle, cfg_axis1, cfg_axis2, H);
}

BoxGuess BoxGuess::fromRect(const Rect& roi, float span_frac) {
    BoxGuess g;
    const float sf = clampf(span_frac, 0.20f, 0.98f);
    g.center = {
        static_cast<float>(roi.x) + 0.5f * static_cast<float>(roi.width),
        static_cast<float>(roi.y) + 0.5f * static_cast<float>(roi.height)
    };
    g.angle_deg = 0.0f;
    g.skew_deg = 0.0f;
    g.span_1 = std::max(0.0f, static_cast<float>(roi.width) * sf);
    g.span_2 = std::max(0.0f, static_cast<float>(roi.height) * sf);
    return g;
}

BoxGuess BoxGuess::fromQuad(const std::array<Point2f, 4>& quad_tl_tr_bl_br, float span_frac) {
    BoxGuess g;
    const float sf = clampf(span_frac, 0.20f, 0.98f);
    const auto& tl = quad_tl_tr_bl_br[0];
    const auto& tr = quad_tl_tr_bl_br[1];
    const auto& bl = quad_tl_tr_bl_br[2];
    const auto& br = quad_tl_tr_bl_br[3];

    g.center = {
        0.25f * (tl.x + tr.x + bl.x + br.x),
        0.25f * (tl.y + tr.y + bl.y + br.y)
    };

    // Axis 1: midpoint of Left edge -> midpoint of Right edge
    const float ax1_x = 0.5f * (tr.x + br.x) - 0.5f * (tl.x + bl.x);
    const float ax1_y = 0.5f * (tr.y + br.y) - 0.5f * (tl.y + bl.y);
    const float len1 = std::hypot(ax1_x, ax1_y);

    // Axis 2: midpoint of Top edge -> midpoint of Bottom edge
    const float ax2_x = 0.5f * (bl.x + br.x) - 0.5f * (tl.x + tr.x);
    const float ax2_y = 0.5f * (bl.y + br.y) - 0.5f * (tl.y + tr.y);
    const float len2 = std::hypot(ax2_x, ax2_y);

    g.angle_deg = (len1 > 1e-4f) ? (std::atan2(ax1_y, ax1_x) * kRadToDeg) : 0.0f;
    if (len1 > 1e-4f && len2 > 1e-4f) {
        const float ang2 = std::atan2(ax2_y, ax2_x) * kRadToDeg;
        float sk = ang2 - (g.angle_deg + 90.0f);
        while (sk > 180.0f) sk -= 360.0f;
        while (sk < -180.0f) sk += 360.0f;
        g.skew_deg = sk;
    } else {
        g.skew_deg = 0.0f;
    }
    g.span_1 = len1 * sf;
    g.span_2 = len2 * sf;
    return g;
}

BoxGuess BoxGuess::fromPolygonCW(const std::array<Point2f, 4>& poly_tl_tr_br_bl, float span_frac) {
    return fromQuad({poly_tl_tr_br_bl[0], poly_tl_tr_br_bl[1], poly_tl_tr_br_bl[3], poly_tl_tr_br_bl[2]}, span_frac);
}

FourSideEdgeResult snapFourSideEdges(const ImageF32& img,
                                     const Rect& roi_guess,
                                     FourSideConstraint constraint,
                                     const EdgeSnapConfig& cfg_axis1,
                                     const EdgeSnapConfig* cfg_axis2,
                                     const Homography3x3* H,
                                     float span_frac) {
    return snapFourSideEdges(img, BoxGuess::fromRect(roi_guess, span_frac), constraint, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapFourSideEdges(const ImageF32& img,
                                     const std::array<Point2f, 4>& quad_guess_tl_tr_bl_br,
                                     FourSideConstraint constraint,
                                     const EdgeSnapConfig& cfg_axis1,
                                     const EdgeSnapConfig* cfg_axis2,
                                     const Homography3x3* H,
                                     float span_frac) {
    return snapFourSideEdges(img, BoxGuess::fromQuad(quad_guess_tl_tr_bl_br, span_frac), constraint, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapQuadEdges(const ImageF32& img,
                                 const Rect& roi_guess,
                                 const EdgeSnapConfig& cfg_axis1,
                                 const EdgeSnapConfig* cfg_axis2,
                                 const Homography3x3* H,
                                 float span_frac) {
    return snapFourSideEdges(img, BoxGuess::fromRect(roi_guess, span_frac), FourSideConstraint::FreeQuad, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapQuadEdges(const ImageF32& img,
                                 const std::array<Point2f, 4>& quad_guess_tl_tr_bl_br,
                                 const EdgeSnapConfig& cfg_axis1,
                                 const EdgeSnapConfig* cfg_axis2,
                                 const Homography3x3* H,
                                 float span_frac) {
    return snapFourSideEdges(img, BoxGuess::fromQuad(quad_guess_tl_tr_bl_br, span_frac), FourSideConstraint::FreeQuad, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapParallelogramEdges(const ImageF32& img,
                                          const Rect& roi_guess,
                                          const EdgeSnapConfig& cfg_axis1,
                                          const EdgeSnapConfig* cfg_axis2,
                                          const Homography3x3* H,
                                          float span_frac) {
    return snapFourSideEdges(img, BoxGuess::fromRect(roi_guess, span_frac), FourSideConstraint::Parallelogram, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapParallelogramEdges(const ImageF32& img,
                                          const std::array<Point2f, 4>& quad_guess_tl_tr_bl_br,
                                          const EdgeSnapConfig& cfg_axis1,
                                          const EdgeSnapConfig* cfg_axis2,
                                          const Homography3x3* H,
                                          float span_frac) {
    return snapFourSideEdges(img, BoxGuess::fromQuad(quad_guess_tl_tr_bl_br, span_frac), FourSideConstraint::Parallelogram, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapRectangleEdges(const ImageF32& img,
                                      const Rect& roi_guess,
                                      const EdgeSnapConfig& cfg_axis1,
                                      const EdgeSnapConfig* cfg_axis2,
                                      const Homography3x3* H,
                                      float span_frac) {
    return snapFourSideEdges(img, BoxGuess::fromRect(roi_guess, span_frac), FourSideConstraint::Rectangle, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapRectangleEdges(const ImageF32& img,
                                      const std::array<Point2f, 4>& quad_guess_tl_tr_bl_br,
                                      const EdgeSnapConfig& cfg_axis1,
                                      const EdgeSnapConfig* cfg_axis2,
                                      const Homography3x3* H,
                                      float span_frac) {
    return snapFourSideEdges(img, BoxGuess::fromQuad(quad_guess_tl_tr_bl_br, span_frac), FourSideConstraint::Rectangle, cfg_axis1, cfg_axis2, H);
}

FourSideEdgeResult snapFourSideEdgesInQuad(const ImageF32& img,
                                           const std::array<Point2f, 4>& quad_tl_tr_bl_br,
                                           const BoxGuess& guess_rect,
                                           FourSideConstraint constraint,
                                           const EdgeSnapConfig& cfg_axis1,
                                           const EdgeSnapConfig* cfg_axis2,
                                           float rect_w,
                                           float rect_h) {
    const Homography3x3 H = Homography3x3::fromRectToQuad(quad_tl_tr_bl_br, rect_w, rect_h);
    if (!H.valid) return {};
    return snapFourSideEdges(img, guess_rect, constraint, cfg_axis1, cfg_axis2, &H);
}

} // namespace tools
} // namespace fia
