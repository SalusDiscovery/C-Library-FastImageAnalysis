#include "fia/tools/color_calib.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace fia {
namespace tools {

namespace {

inline float clampf(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

bool solveLinearDouble(std::vector<std::vector<double>>& A, std::vector<double>& b, std::vector<double>& x) {
    const size_t n = b.size();
    x.assign(n, 0.0);
    for (size_t col = 0; col < n; ++col) {
        size_t piv = col;
        double max_abs = std::abs(A[col][col]);
        for (size_t r = col + 1; r < n; ++r) {
            const double v = std::abs(A[r][col]);
            if (v > max_abs) {
                max_abs = v;
                piv = r;
            }
        }
        if (max_abs < 1e-13) return false;
        if (piv != col) {
            std::swap(A[col], A[piv]);
            std::swap(b[col], b[piv]);
        }
        const double diag = A[col][col];
        for (size_t r = col + 1; r < n; ++r) {
            const double fac = A[r][col] / diag;
            for (size_t c = col; c < n; ++c) {
                A[r][c] -= fac * A[col][c];
            }
            b[r] -= fac * b[col];
        }
    }
    for (size_t i = n; i-- > 0;) {
        double s = b[i];
        for (size_t c = i + 1; c < n; ++c) {
            s -= A[i][c] * x[c];
        }
        x[i] = s / A[i][i];
    }
    return true;
}

std::array<float, 3> sampleBilinearRGB(const ImageView& frame, float fx, float fy) {
    if (frame.data == nullptr || frame.width <= 0 || frame.height <= 0) return {0.0f, 0.0f, 0.0f};
    const float x = clampf(fx, 0.0f, static_cast<float>(frame.width - 1));
    const float y = clampf(fy, 0.0f, static_cast<float>(frame.height - 1));
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, frame.width - 1);
    const int y1 = std::min(y0 + 1, frame.height - 1);
    const float ax = x - static_cast<float>(x0);
    const float ay = y - static_cast<float>(y0);

    auto readPx = [&](int px, int py) -> std::array<float, 3> {
        if (frame.format == PixelFormat::Gray8) {
            const float g = static_cast<float>(frame.data[static_cast<size_t>(py) * frame.stride_bytes + static_cast<size_t>(px)]);
            return {g, g, g};
        }
        if (frame.format == PixelFormat::GrayF32) {
            const auto* row = reinterpret_cast<const float*>(frame.data + static_cast<size_t>(py) * frame.stride_bytes);
            const float g = row[px];
            return {g, g, g};
        }
        const int bpp = (frame.format == PixelFormat::RGB8) ? 3 : 4;
        const int r_i = (frame.format == PixelFormat::BGRA8) ? 2 : 0;
        const int g_i = 1;
        const int b_i = (frame.format == PixelFormat::BGRA8) ? 0 : 2;
        const uint8_t* ptr = frame.data + static_cast<size_t>(py) * frame.stride_bytes + static_cast<size_t>(px) * bpp;
        return {static_cast<float>(ptr[r_i]), static_cast<float>(ptr[g_i]), static_cast<float>(ptr[b_i])};
    };

    const auto c00 = readPx(x0, y0);
    const auto c10 = readPx(x1, y0);
    const auto c01 = readPx(x0, y1);
    const auto c11 = readPx(x1, y1);

    std::array<float, 3> out = {0.0f, 0.0f, 0.0f};
    const float w00 = (1.0f - ax) * (1.0f - ay);
    const float w10 = ax * (1.0f - ay);
    const float w01 = (1.0f - ax) * ay;
    const float w11 = ax * ay;
    for (int ch = 0; ch < 3; ++ch) {
        out[ch] = w00 * c00[ch] + w10 * c10[ch] + w01 * c01[ch] + w11 * c11[ch];
    }
    return out;
}

inline float rgbLuma(const std::array<float, 3>& rgb) {
    return 0.2126f * rgb[0] + 0.7152f * rgb[1] + 0.0722f * rgb[2];
}

// Trimmed median over eroded interior of a metric rectangle [x0..x1] x [y0..y1] (mm)
// mapped through Homography3x3.
std::array<float, 3> samplePatchMedianRGB(const ImageView& frame,
                                          const Homography3x3& H,
                                          float x0_mm, float y0_mm,
                                          float x1_mm, float y1_mm,
                                          int grid_n = 7) {
    const float margin = 0.24f;
    const float dx = x1_mm - x0_mm;
    const float dy = y1_mm - y0_mm;
    const float ax0 = x0_mm + margin * dx;
    const float ax1 = x1_mm - margin * dx;
    const float ay0 = y0_mm + margin * dy;
    const float ay1 = y1_mm - margin * dy;

    std::vector<float> rs, gs, bs;
    rs.reserve(static_cast<size_t>(grid_n * grid_n));
    gs.reserve(static_cast<size_t>(grid_n * grid_n));
    bs.reserve(static_cast<size_t>(grid_n * grid_n));

    for (int iy = 0; iy < grid_n; ++iy) {
        const float ty = (grid_n > 1) ? static_cast<float>(iy) / static_cast<float>(grid_n - 1) : 0.5f;
        const float my = ay0 + ty * (ay1 - ay0);
        for (int ix = 0; ix < grid_n; ++ix) {
            const float tx = (grid_n > 1) ? static_cast<float>(ix) / static_cast<float>(grid_n - 1) : 0.5f;
            const float mx = ax0 + tx * (ax1 - ax0);
            const Point2f p = H.map({mx, my});
            const auto rgb = sampleBilinearRGB(frame, p.x, p.y);
            rs.push_back(rgb[0]);
            gs.push_back(rgb[1]);
            bs.push_back(rgb[2]);
        }
    }

    auto trimmedMedian = [](std::vector<float>& v) -> float {
        if (v.empty()) return 0.0f;
        std::sort(v.begin(), v.end());
        const size_t n = v.size();
        const size_t lo = n / 4;
        const size_t hi = std::max(lo + 1, n - n / 4);
        double s = 0.0;
        for (size_t i = lo; i < hi; ++i) s += static_cast<double>(v[i]);
        return static_cast<float>(s / static_cast<double>(hi - lo));
    };

    return {trimmedMedian(rs), trimmedMedian(gs), trimmedMedian(bs)};
}

// Measure Gaussian PSF sigma (mm) across a corner's 5-deg slanted K/W edge
// by estimating the 10%->90% linear-luma Edge Spread Function width!
// For a Gaussian LSF of std sigma, erf((x)/(sqrt(2)*sigma)) rises from 10% to 90% over 2.5631 * sigma.
float estimateCornerSlantedEdgePsfMm(const ImageView& frame,
                                     const Homography3x3& H,
                                     float cx_mm, float cy_mm,
                                     float tile_mm) {
    // Edge runs vertically from (cx + dx_s, cy - tile) to (cx - dx_s, cy) where dx_s = 0.5 * tile * tan(5 deg)
    const float tan5 = 0.08748866f;
    const int n_rows = 7;
    const int n_cols = 41;
    const float half_span = 0.65f * tile_mm;
    std::vector<float> esf(static_cast<size_t>(n_cols), 0.0f);

    for (int r = 0; r < n_rows; ++r) {
        const float frac = 0.18f + 0.64f * (static_cast<float>(r) / static_cast<float>(n_rows - 1));
        const float y_mm = cy_mm - tile_mm + frac * tile_mm;
        const float edge_x_mm = cx_mm + (0.5f - frac) * tile_mm * tan5;
        for (int c = 0; c < n_cols; ++c) {
            const float off = -half_span + (2.0f * half_span) * (static_cast<float>(c) / static_cast<float>(n_cols - 1));
            const Point2f p = H.map({edge_x_mm + off, y_mm});
            const auto rgb = sampleBilinearRGB(frame, p.x, p.y);
            // Compute in linear luma space (exact optical radiance domain!)
            const float lin_l = 0.2126f * srgbByteToLinear01(rgb[0]) +
                                0.7152f * srgbByteToLinear01(rgb[1]) +
                                0.0722f * srgbByteToLinear01(rgb[2]);
            esf[static_cast<size_t>(c)] += lin_l;
        }
    }
    for (float& v : esf) v /= static_cast<float>(n_rows);

    const float lo_val = 0.25f * (esf[0] + esf[1] + esf[2] + esf[3]);
    const float hi_val = 0.25f * (esf[n_cols - 4] + esf[n_cols - 3] + esf[n_cols - 2] + esf[n_cols - 1]);
    const float span = hi_val - lo_val;
    if (span < 0.15f) return -1.0f;

    auto findCrossing = [&](float target) -> float {
        for (int c = 1; c < n_cols; ++c) {
            if (esf[static_cast<size_t>(c - 1)] <= target && esf[static_cast<size_t>(c)] >= target) {
                const float denom = std::max(1e-6f, esf[static_cast<size_t>(c)] - esf[static_cast<size_t>(c - 1)]);
                const float t = (target - esf[static_cast<size_t>(c - 1)]) / denom;
                const float idx = static_cast<float>(c - 1) + t;
                return -half_span + (2.0f * half_span) * (idx / static_cast<float>(n_cols - 1));
            }
        }
        return -999.0f;
    };

    const float x10 = findCrossing(lo_val + 0.10f * span);
    const float x90 = findCrossing(lo_val + 0.90f * span);
    if (x10 < -900.0f || x90 < -900.0f || x90 <= x10) return -1.0f;
    const float rise_10_90_mm = x90 - x10;
    return std::max(0.02f, rise_10_90_mm / 2.5631f);
}

} // namespace

float srgbToLinear01(float y_01) {
    const float y = clampf(y_01, 0.0f, 1.0f);
    if (y <= 0.04045f) return y / 12.92f;
    return std::pow((y + 0.055f) / 1.055f, 2.4f);
}

float srgbByteToLinear01(float y_255) {
    return srgbToLinear01(y_255 * (1.0f / 255.0f));
}

bool MonotonePchip1D::fit(const std::vector<float>& x_obs, const std::vector<float>& y_true) {
    valid_ = false;
    if (x_obs.size() != y_true.size() || x_obs.size() < 2) return false;

    std::vector<std::pair<float, float>> pts;
    pts.reserve(x_obs.size());
    for (size_t i = 0; i < x_obs.size(); ++i) {
        pts.emplace_back(x_obs[i], y_true[i]);
    }
    std::sort(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

    // Merge/reject non-distinct x values
    xs_.clear();
    ys_.clear();
    for (const auto& p : pts) {
        if (!xs_.empty() && std::abs(p.first - xs_.back()) < 1e-5f) {
            ys_.back() = 0.5f * (ys_.back() + p.second);
        } else {
            xs_.push_back(p.first);
            ys_.push_back(p.second);
        }
    }
    const size_t n = xs_.size();
    if (n < 2) return false;

    // Verify monotonically non-decreasing y
    for (size_t i = 1; i < n; ++i) {
        if (ys_[i] < ys_[i - 1] - 1e-4f) return false;
    }

    std::vector<float> h(n - 1);
    std::vector<float> delta(n - 1);
    for (size_t i = 0; i + 1 < n; ++i) {
        h[i] = std::max(1e-6f, xs_[i + 1] - xs_[i]);
        delta[i] = (ys_[i + 1] - ys_[i]) / h[i];
    }

    m_.assign(n, 0.0f);
    if (n == 2) {
        m_[0] = delta[0];
        m_[1] = delta[0];
        valid_ = true;
        return true;
    }

    for (size_t i = 1; i + 1 < n; ++i) {
        if (delta[i - 1] * delta[i] > 0.0f) {
            const float w1 = 2.0f * h[i] + h[i - 1];
            const float w2 = h[i] + 2.0f * h[i - 1];
            m_[i] = (w1 + w2) / (w1 / delta[i - 1] + w2 / delta[i]);
        } else {
            m_[i] = 0.0f;
        }
    }

    // Shape-preserving endpoint slopes
    m_[0] = ((2.0f * h[0] + h[1]) * delta[0] - h[0] * delta[1]) / std::max(1e-6f, h[0] + h[1]);
    if (m_[0] * delta[0] <= 0.0f) m_[0] = 0.0f;
    else if (std::abs(m_[0]) > 3.0f * std::abs(delta[0])) m_[0] = 3.0f * delta[0];

    m_[n - 1] = ((2.0f * h[n - 2] + h[n - 3]) * delta[n - 2] - h[n - 2] * delta[n - 3]) /
                std::max(1e-6f, h[n - 2] + h[n - 3]);
    if (m_[n - 1] * delta[n - 2] <= 0.0f) m_[n - 1] = 0.0f;
    else if (std::abs(m_[n - 1]) > 3.0f * std::abs(delta[n - 2])) m_[n - 1] = 3.0f * delta[n - 2];

    valid_ = true;
    return true;
}

float MonotonePchip1D::eval(float x_val, float y_min, float y_max) const {
    if (!valid_ || xs_.size() < 2) return clampf(srgbToLinear01(x_val), y_min, y_max);
    if (x_val <= xs_.front()) {
        return clampf(ys_.front() + m_.front() * (x_val - xs_.front()), y_min, y_max);
    }
    if (x_val >= xs_.back()) {
        return clampf(ys_.back() + m_.back() * (x_val - xs_.back()), y_min, y_max);
    }
    auto it = std::upper_bound(xs_.begin(), xs_.end(), x_val);
    const size_t i = (it == xs_.begin()) ? 0 : static_cast<size_t>((it - xs_.begin()) - 1);
    const float h = std::max(1e-6f, xs_[i + 1] - xs_[i]);
    const float t = (x_val - xs_[i]) / h;
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
    const float h10 = t3 - 2.0f * t2 + t;
    const float h01 = -2.0f * t3 + 3.0f * t2;
    const float h11 = t3 - t2;
    const float val = h00 * ys_[i] + h10 * h * m_[i] + h01 * ys_[i + 1] + h11 * h * m_[i + 1];
    return clampf(val, y_min, y_max);
}

bool RootPolyCCM::fit(const std::vector<std::array<float, 3>>& src_lin,
                      const std::vector<std::array<float, 3>>& dst_d65,
                      float ridge_lambda) {
    valid_ = false;
    fit_rmse_ = 0.0f;
    if (src_lin.size() != dst_d65.size() || src_lin.size() < 4) return false;

    const size_t N = src_lin.size();
    std::vector<std::array<double, 6>> X(N);
    for (size_t k = 0; k < N; ++k) {
        const double r = std::max(1e-6, static_cast<double>(src_lin[k][0]));
        const double g = std::max(1e-6, static_cast<double>(src_lin[k][1]));
        const double b = std::max(1e-6, static_cast<double>(src_lin[k][2]));
        X[k] = {r, g, b, std::sqrt(r * g), std::sqrt(g * b), std::sqrt(r * b)};
    }

    std::vector<std::vector<double>> XtX_base(6, std::vector<double>(6, 0.0));
    for (size_t i = 0; i < 6; ++i) {
        for (size_t j = 0; j < 6; ++j) {
            double s = 0.0;
            for (size_t k = 0; k < N; ++k) s += X[k][i] * X[k][j];
            XtX_base[i][j] = s;
        }
        XtX_base[i][i] += static_cast<double>(ridge_lambda);
    }

    for (int ch = 0; ch < 3; ++ch) {
        auto A = XtX_base;
        std::vector<double> Xty(6, 0.0);
        for (size_t i = 0; i < 6; ++i) {
            double s = 0.0;
            for (size_t k = 0; k < N; ++k) s += X[k][i] * static_cast<double>(dst_d65[k][ch]);
            Xty[i] = s;
        }
        std::vector<double> sol;
        if (!solveLinearDouble(A, Xty, sol)) return false;
        for (size_t i = 0; i < 6; ++i) w_[i][ch] = sol[i];
    }

    valid_ = true;
    double ss = 0.0;
    for (size_t k = 0; k < N; ++k) {
        const auto pred = apply(src_lin[k]);
        for (int ch = 0; ch < 3; ++ch) {
            const double d = static_cast<double>(pred[ch]) - static_cast<double>(dst_d65[k][ch]);
            ss += d * d;
        }
    }
    fit_rmse_ = static_cast<float>(std::sqrt(ss / static_cast<double>(3 * N)));
    return true;
}

std::array<float, 3> RootPolyCCM::apply(const std::array<float, 3>& rgb_lin) const {
    if (!valid_) return rgb_lin;
    const double r = std::max(1e-6, static_cast<double>(rgb_lin[0]));
    const double g = std::max(1e-6, static_cast<double>(rgb_lin[1]));
    const double b = std::max(1e-6, static_cast<double>(rgb_lin[2]));
    const double f[6] = {r, g, b, std::sqrt(r * g), std::sqrt(g * b), std::sqrt(r * b)};
    std::array<float, 3> out = {0.0f, 0.0f, 0.0f};
    for (int ch = 0; ch < 3; ++ch) {
        double s = 0.0;
        for (int i = 0; i < 6; ++i) s += f[i] * w_[i][ch];
        out[ch] = clampf(static_cast<float>(s), 0.002f, 1.25f);
    }
    return out;
}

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
    if (!solveLinearDouble(A, rhs, sol)) return false;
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

std::array<float, 3> SmartFiducialModel::calibrateByteRGB(float r_255, float g_255, float b_255) const {
    if (!valid) {
        return {srgbByteToLinear01(r_255), srgbByteToLinear01(g_255), srgbByteToLinear01(b_255)};
    }
    const std::array<float, 3> lin = {
        crf_inv[0].eval(r_255 * (1.0f / 255.0f)),
        crf_inv[1].eval(g_255 * (1.0f / 255.0f)),
        crf_inv[2].eval(b_255 * (1.0f / 255.0f))
    };
    return ccm.apply(lin);
}

float VisualScoreCard::mapLinearDropToScore(float dg_lin) const {
    if (scores.size() < 2 || scores.size() != dg_lin_knots.size()) return 0.0f;
    if (dg_lin <= dg_lin_knots.front()) return scores.front();
    if (dg_lin >= dg_lin_knots.back()) return scores.back();
    MonotonePchip1D pchip;
    if (!pchip.fit(dg_lin_knots, scores)) return 0.0f;
    return pchip.eval(dg_lin, scores.front(), scores.back());
}

float VisualScoreCard::mapSrgbDropToScore(float dg_srgb) const {
    if (scores.size() < 2 || scores.size() != dg_srgb_knots.size()) return 0.0f;
    if (dg_srgb <= dg_srgb_knots.front()) return scores.front();
    if (dg_srgb >= dg_srgb_knots.back()) return scores.back();
    MonotonePchip1D pchip;
    if (!pchip.fit(dg_srgb_knots, scores)) return 0.0f;
    return pchip.eval(dg_srgb, scores.front(), scores.back());
}

bool fitSmartFiducialColorModel(const std::array<std::array<float, 3>, 6>& obs_neutrals_01,
                                const std::array<std::array<float, 3>, 3>& obs_reds_01,
                                const SmartFiducialConfig& cfg,
                                SmartFiducialModel& out_model) {
    out_model.valid = false;

    // 1. Fit per-channel monotone PCHIP inverse CRF from the 6 neutral knots [W90..K05]
    std::vector<float> ref_R(cfg.neutral_reflectances.begin(), cfg.neutral_reflectances.end());
    for (int ch = 0; ch < 3; ++ch) {
        std::vector<float> obs_ch(6);
        for (int i = 0; i < 6; ++i) obs_ch[static_cast<size_t>(i)] = obs_neutrals_01[static_cast<size_t>(i)][ch];
        if (!out_model.crf_inv[ch].fit(obs_ch, ref_R)) return false;
    }

    // 2. Linearize all 9 patches (6 neutrals + 3 crimson reds) and fit 2-Ink Finlayson Root-Poly CCM
    std::vector<std::array<float, 3>> src_lin;
    std::vector<std::array<float, 3>> dst_d65;
    src_lin.reserve(9);
    dst_d65.reserve(9);

    for (int i = 0; i < 6; ++i) {
        const float r_true = cfg.neutral_reflectances[static_cast<size_t>(i)];
        src_lin.push_back({
            out_model.crf_inv[0].eval(obs_neutrals_01[static_cast<size_t>(i)][0]),
            out_model.crf_inv[1].eval(obs_neutrals_01[static_cast<size_t>(i)][1]),
            out_model.crf_inv[2].eval(obs_neutrals_01[static_cast<size_t>(i)][2])
        });
        dst_d65.push_back({r_true, r_true, r_true});
    }
    for (int i = 0; i < 3; ++i) {
        src_lin.push_back({
            out_model.crf_inv[0].eval(obs_reds_01[static_cast<size_t>(i)][0]),
            out_model.crf_inv[1].eval(obs_reds_01[static_cast<size_t>(i)][1]),
            out_model.crf_inv[2].eval(obs_reds_01[static_cast<size_t>(i)][2])
        });
        dst_d65.push_back(cfg.red_d65_srgb[static_cast<size_t>(i)]);
    }

    if (!out_model.ccm.fit(src_lin, dst_d65, cfg.ridge_lambda)) return false;
    out_model.ccm_fit_rmse = out_model.ccm.fitRmse();
    out_model.valid = true;
    return true;
}

std::string decodeCode128FromProfile(const std::vector<float>& luma_profile) {
    static constexpr const char* kPatterns[107] = {
        "212222","222122","222221","121223","121322","131222","122213","122312","132212","221213",
        "221312","231212","112232","122132","122231","113222","123122","123221","223211","221132",
        "221231","213212","223112","312131","311222","321122","321221","312212","322112","322211",
        "212123","212321","232121","111323","131123","131321","112313","132113","132311","211313",
        "231113","231311","112133","112331","132131","113123","113321","133121","313121","211331",
        "231131","213113","213311","213131","311123","311321","331121","312113","312311","332111",
        "314111","221411","431111","111224","111422","121124","121421","141122","141221","112214",
        "112412","122114","122411","142112","142211","241211","221114","413111","241112","134111",
        "111242","121142","121241","114212","124112","124211","411212","421112","421211","212141",
        "214121","412121","111143","111341","131141","114113","114311","411113","411311","113141",
        "114131","311141","411131","211412","211214","211232","2331112"
    };

    const int n = static_cast<int>(luma_profile.size());
    if (n < 120) return "";

    // Estimate smooth linear background connecting left & right quiet zones (cancels lighting ramps!)
    const int qn = std::max(6, n / 14);
    auto medianSlice = [&](int lo, int hi) -> float {
        std::vector<float> tmp(luma_profile.begin() + lo, luma_profile.begin() + hi);
        std::sort(tmp.begin(), tmp.end());
        return tmp[tmp.size() / 2];
    };
    const float bg_l = medianSlice(0, qn);
    const float bg_r = medianSlice(n - qn, n);

    std::vector<float> drop(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n - 1);
        const float bg = bg_l * (1.0f - t) + bg_r * t;
        drop[static_cast<size_t>(i)] = bg - luma_profile[static_cast<size_t>(i)];
    }

    std::vector<float> drop_sorted = drop;
    std::sort(drop_sorted.begin(), drop_sorted.end());
    const float p95 = drop_sorted[static_cast<size_t>(0.95 * static_cast<double>(n - 1))];
    if (p95 < 25.0f) return ""; // Flat gray / no dark bars present

    auto matchSymbol11 = [&](const float* w6, float& out_err) -> int {
        const float sum = w6[0] + w6[1] + w6[2] + w6[3] + w6[4] + w6[5];
        if (sum <= 1e-4f) { out_err = 99.0f; return -1; }
        float u[6];
        for (int k = 0; k < 6; ++k) u[k] = 11.0f * w6[k] / sum;
        const float e[4] = {u[0] + u[1], u[1] + u[2], u[2] + u[3], u[3] + u[4]};

        int best_v = -1;
        float best_cost = 1e9f;
        for (int v = 0; v < 106; ++v) {
            const char* p = kPatterns[v];
            const float pv[6] = {
                static_cast<float>(p[0] - '0'), static_cast<float>(p[1] - '0'),
                static_cast<float>(p[2] - '0'), static_cast<float>(p[3] - '0'),
                static_cast<float>(p[4] - '0'), static_cast<float>(p[5] - '0')
            };
            // ISO/IEC 15417 edge-to-similar-edge error (cancels uniform ink gain / threshold shift!)
            const float edge_err =
                std::abs(e[0] - (pv[0] + pv[1])) +
                std::abs(e[1] - (pv[1] + pv[2])) +
                std::abs(e[2] - (pv[2] + pv[3])) +
                std::abs(e[3] - (pv[3] + pv[4]));
            float run_err = 0.0f;
            for (int k = 0; k < 6; ++k) run_err += std::abs(u[k] - pv[k]);
            const float cost = edge_err + 0.35f * run_err;
            if (cost < best_cost) {
                best_cost = cost;
                best_v = v;
            }
        }
        out_err = best_cost;
        return best_v;
    };

    auto matchStop13 = [&](const float* w7) -> bool {
        const float sum = w7[0] + w7[1] + w7[2] + w7[3] + w7[4] + w7[5] + w7[6];
        if (sum <= 1e-4f) return false;
        static constexpr float kStop[7] = {2.0f, 3.0f, 3.0f, 1.0f, 1.0f, 1.0f, 2.0f};
        float u[7];
        for (int k = 0; k < 7; ++k) u[k] = 13.0f * w7[k] / sum;
        float edge_err = 0.0f;
        for (int k = 0; k < 5; ++k) {
            edge_err += std::abs((u[k] + u[k + 1]) - (kStop[k] + kStop[k + 1]));
        }
        return edge_err < 1.85f;
    };

    auto tryDecodeRuns = [&](const std::vector<float>& runs) -> std::string {
        const int nr = static_cast<int>(runs.size());
        // Runs alternate bar(0), space(1), bar(2), ...; valid Code 128 starts on an even bar index
        for (int s = 0; s + 25 <= nr; s += 2) {
            float err_start = 99.0f;
            const int start_sym = matchSymbol11(&runs[static_cast<size_t>(s)], err_start);
            if ((start_sym != 103 && start_sym != 104 && start_sym != 105) || err_start > 1.65f) {
                continue;
            }
            std::vector<int> syms;
            syms.push_back(start_sym);
            int pos = s + 6;
            bool found_stop = false;
            while (pos + 7 <= nr) {
                if (syms.size() >= 3 && matchStop13(&runs[static_cast<size_t>(pos)])) {
                    found_stop = true;
                    break;
                }
                if (pos + 6 > nr) break;
                float err_c = 99.0f;
                const int sym = matchSymbol11(&runs[static_cast<size_t>(pos)], err_c);
                if (sym < 0 || err_c > 2.20f) break;
                syms.push_back(sym);
                pos += 6;
                if (syms.size() > 24) break;
            }
            if (!found_stop || syms.size() < 3) continue;

            // Strict ISO/IEC 15417 Modulo-103 checksum verification (eliminates false positives!)
            const int expected_chk = syms.back();
            int chk = syms[0];
            for (size_t j = 1; j + 1 < syms.size(); ++j) {
                chk = (chk + static_cast<int>(j) * syms[j]) % 103;
            }
            if (chk != expected_chk) continue;

            // Decode payload (Code 128C numeric pairs + Code 128B ASCII + dynamic switching)
            int mode = syms[0]; // 103=A, 104=B, 105=C
            std::string out;
            bool ok = true;
            for (size_t j = 1; j + 1 < syms.size(); ++j) {
                const int v = syms[j];
                if (mode == 105) {
                    if (v >= 0 && v <= 99) {
                        out.push_back(static_cast<char>('0' + (v / 10)));
                        out.push_back(static_cast<char>('0' + (v % 10)));
                    } else if (v == 100) {
                        mode = 104;
                    } else if (v == 101) {
                        mode = 103;
                    } else if (v == 102) {
                        // FNC1 ignored
                    } else {
                        ok = false;
                        break;
                    }
                } else if (mode == 104) {
                    if (v >= 0 && v <= 94) {
                        out.push_back(static_cast<char>(32 + v));
                    } else if (v == 99) {
                        mode = 105;
                    } else if (v == 101) {
                        mode = 103;
                    } else if (v == 102) {
                        // FNC1
                    } else {
                        ok = false;
                        break;
                    }
                } else {
                    if (v >= 0 && v <= 63) {
                        out.push_back(static_cast<char>(32 + v));
                    } else if (v == 99) {
                        mode = 105;
                    } else if (v == 100) {
                        mode = 104;
                    } else {
                        ok = false;
                        break;
                    }
                }
            }
            if (ok && !out.empty()) return out;
        }
        return "";
    };

    auto tryDecodeDropVector = [&](const std::vector<float>& dvec) -> std::string {
        std::vector<float> ds = dvec;
        std::sort(ds.begin(), ds.end());
        const float dp95 = ds[static_cast<size_t>(0.95 * static_cast<double>(n - 1))];
        const float dp05 = ds[static_cast<size_t>(0.05 * static_cast<double>(n - 1))];
        const float span = dp95 - dp05;
        if (span < 18.0f) return "";

        auto runThresholdProfile = [&](const std::vector<float>& thr_vec) -> std::string {
            std::vector<float> crossings;
            crossings.reserve(64);
            bool in_bar = (dvec[0] >= thr_vec[0]);
            if (in_bar) crossings.push_back(0.0f);
            for (int i = 1; i < n; ++i) {
                const float v0 = dvec[static_cast<size_t>(i - 1)] - thr_vec[static_cast<size_t>(i - 1)];
                const float v1 = dvec[static_cast<size_t>(i)] - thr_vec[static_cast<size_t>(i)];
                const bool now_bar = (v1 >= 0.0f);
                if (now_bar != in_bar) {
                    const float denom = std::abs(v1 - v0);
                    const float frac = (denom > 1e-6f) ? clampf(-v0 / (v1 - v0), 0.0f, 1.0f) : 0.5f;
                    crossings.push_back(static_cast<float>(i - 1) + frac);
                    in_bar = now_bar;
                }
            }
            if (crossings.size() < 26) return "";
            std::vector<float> runs;
            runs.reserve(crossings.size());
            for (size_t k = 0; k + 1 < crossings.size(); ++k) {
                runs.push_back(crossings[k + 1] - crossings[k]);
            }
            if (runs.size() < 25) return "";

            std::string res = tryDecodeRuns(runs);
            if (!res.empty()) return res;

            // Also try reversed scan order (if sticker barcode was printed upside-down)
            std::vector<float> rev(runs.rbegin(), runs.rend());
            if (rev.size() % 2 == 0) rev.erase(rev.begin());
            if (rev.size() >= 25) {
                res = tryDecodeRuns(rev);
                if (!res.empty()) return res;
            }
            return "";
        };

        // Pass A: Global thresholds across [30%..70%] of robust contrast span
        static constexpr float kAlphas[7] = {0.50f, 0.44f, 0.56f, 0.38f, 0.62f, 0.32f, 0.68f};
        std::vector<float> thr_vec(static_cast<size_t>(n), 0.0f);
        for (float alpha : kAlphas) {
            const float thr = dp05 + alpha * span;
            std::fill(thr_vec.begin(), thr_vec.end(), thr);
            std::string res = runThresholdProfile(thr_vec);
            if (!res.empty()) return res;
        }

        // Pass B: Local min/max envelope adaptive threshold (rescues narrow 1-module bars/spaces
        // attenuated by optical PSF blur, printer dot gain, or localized lighting gradients!)
        const int half_w = std::max(16, n / 12);
        std::vector<float> loc_min(static_cast<size_t>(n), 0.0f);
        std::vector<float> loc_max(static_cast<size_t>(n), 0.0f);
        for (int i = 0; i < n; ++i) {
            const int lo = std::max(0, i - half_w);
            const int hi = std::min(n - 1, i + half_w);
            float mn = dvec[static_cast<size_t>(lo)];
            float mx = mn;
            for (int j = lo + 1; j <= hi; ++j) {
                const float v = dvec[static_cast<size_t>(j)];
                if (v < mn) mn = v;
                if (v > mx) mx = v;
            }
            loc_min[static_cast<size_t>(i)] = mn;
            loc_max[static_cast<size_t>(i)] = mx;
        }
        static constexpr float kLocAlphas[3] = {0.50f, 0.42f, 0.58f};
        const float fallback_thr = dp05 + 0.50f * span;
        for (float alpha : kLocAlphas) {
            for (int i = 0; i < n; ++i) {
                const float lspan = loc_max[static_cast<size_t>(i)] - loc_min[static_cast<size_t>(i)];
                thr_vec[static_cast<size_t>(i)] = (lspan >= 0.30f * span)
                    ? (loc_min[static_cast<size_t>(i)] + alpha * lspan)
                    : fallback_thr;
            }
            std::string res = runThresholdProfile(thr_vec);
            if (!res.empty()) return res;
        }
        return "";
    };

    // 1. Try raw background-subtracted drop profile first
    {
        std::string res = tryDecodeDropVector(drop);
        if (!res.empty()) return res;
    }

    // 2. Try 1D unsharp-mask deconvolved profiles (restores 1-module narrow bars & spaces blurred by lens MTF!)
    auto makeSharpened = [&](float sigma_px, float gain) -> std::vector<float> {
        const int rad = std::max(2, static_cast<int>(std::ceil(2.5f * sigma_px)));
        std::vector<float> kern(static_cast<size_t>(2 * rad + 1), 0.0f);
        float ksum = 0.0f;
        const float inv2s2 = 0.5f / (sigma_px * sigma_px);
        for (int k = -rad; k <= rad; ++k) {
            const float w = std::exp(-static_cast<float>(k * k) * inv2s2);
            kern[static_cast<size_t>(k + rad)] = w;
            ksum += w;
        }
        for (float& w : kern) w /= ksum;
        std::vector<float> out(static_cast<size_t>(n), 0.0f);
        for (int i = 0; i < n; ++i) {
            float blur = 0.0f;
            for (int k = -rad; k <= rad; ++k) {
                const int idx = std::max(0, std::min(n - 1, i + k));
                blur += kern[static_cast<size_t>(k + rad)] * drop[static_cast<size_t>(idx)];
            }
            out[static_cast<size_t>(i)] = drop[static_cast<size_t>(i)] + gain * (drop[static_cast<size_t>(i)] - blur);
        }
        return out;
    };

    static constexpr float kSharpSigma[2] = {2.2f, 3.0f};
    static constexpr float kSharpGain[2]  = {1.0f, 1.85f};
    for (int si = 0; si < 2; ++si) {
        auto sharp = makeSharpened(kSharpSigma[si], kSharpGain[si]);
        std::string res = tryDecodeDropVector(sharp);
        if (!res.empty()) return res;
    }
    return "";
}

SmartFiducialModel detectSmartFiducialLabel(const ImageView& frame,
                                            const Pose2D& strip_pose,
                                            float px_per_mm,
                                            const SmartFiducialConfig& cfg) {
    SmartFiducialModel res;
    if (frame.data == nullptr || frame.width <= 0 || frame.height <= 0 || px_per_mm <= 2.0f) return res;

    // Metric corner center coordinates [TL, TR, BL, BR] relative to strip center (0, 0)
    // Length axis = along strip flow (+L toward Control); Width axis = perpendicular across strip
    const float hl = 0.5f * cfg.rect_l_mm;
    const float hw = 0.5f * cfg.rect_w_mm;
    const float sub_tile_mm = cfg.subTileMm();
    const std::array<Point2f, 4> metric_corners = {{
        {cfg.offset_l_mm - hl, cfg.offset_w_mm - hw},
        {cfg.offset_l_mm + hl, cfg.offset_w_mm - hw},
        {cfg.offset_l_mm - hl, cfg.offset_w_mm + hw},
        {cfg.offset_l_mm + hl, cfg.offset_w_mm + hw}
    }};

    const float rad = strip_pose.angle_deg * 0.017453292519943295f;
    const float ux = std::cos(rad), uy = std::sin(rad);
    const float vx = -uy, vy = ux;
    const float tile_px = sub_tile_mm * px_per_mm;
    const float d_off = 0.48f * tile_px; // Sample centers of the 4 sub-squares inside the tight-bordered outer square

    // Refine each corner X-junction by maximizing K/W contrast + vertical edge alignment
    // along local strip coordinates (u, v).
    auto refineCorner = [&](Point2f expected_mm, float sign_dir, Point2f& out_pt, float& out_kw) -> bool {
        const float cx0 = strip_pose.cx + (sign_dir * expected_mm.x * px_per_mm) * ux +
                          (sign_dir * expected_mm.y * px_per_mm) * vx;
        const float cy0 = strip_pose.cy + (sign_dir * expected_mm.x * px_per_mm) * uy +
                          (sign_dir * expected_mm.y * px_per_mm) * vy;

        const float max_safe_mm = 0.42f * std::min(cfg.rect_l_mm, cfg.rect_w_mm);
        const float sr_mm = (cfg.search_radius_mm > 0.1f)
            ? std::min(cfg.search_radius_mm, max_safe_mm)
            : std::min(std::max(3.0f, sub_tile_mm), max_safe_mm);
        const float search_r = std::max(6.0f, sr_mm * px_per_mm);
        const float margin = 1.05f * tile_px;
        if (cx0 < margin || cx0 > static_cast<float>(frame.width - 1) - margin ||
            cy0 < margin || cy0 > static_cast<float>(frame.height - 1) - margin) {
            return false;
        }

        const float dux = sign_dir * ux, duy = sign_dir * uy;
        const float dvx = sign_dir * vx, dvy = sign_dir * vy;

        // Evaluate saddle-point X-junction score at candidate (x, y):
        // Top-Left = K 5% (very dark), Top-Right = W 90% (very bright),
        // Bottom-Left = mid-gray (intermediate), Bottom-Right = red or gray52 (intermediate).
        // Exact X-junction maximizes sharp K->W horizontal step AND vertical K->mid-gray & W->color steps!
        auto scoreCorner = [&](float px, float py, float& kw_out) -> float {
            const float l_tl = rgbLuma(sampleBilinearRGB(frame, px - d_off * dux - d_off * dvx, py - d_off * duy - d_off * dvy));
            const float l_tr = rgbLuma(sampleBilinearRGB(frame, px + d_off * dux - d_off * dvx, py + d_off * duy - d_off * dvy));
            const float l_bl = rgbLuma(sampleBilinearRGB(frame, px - d_off * dux + d_off * dvx, py - d_off * duy + d_off * dvy));
            const float l_br = rgbLuma(sampleBilinearRGB(frame, px + d_off * dux + d_off * dvx, py + d_off * duy + d_off * dvy));
            kw_out = l_tr - l_tl;
            if (kw_out < cfg.min_kw_contrast) return -1e6f;
            // Also require edge sharpness right across the center cross (small +/-0.18*tile_px)
            const float s_off = 0.18f * tile_px;
            const float e_l = rgbLuma(sampleBilinearRGB(frame, px - s_off * dux - d_off * dvx, py - s_off * duy - d_off * dvy));
            const float e_r = rgbLuma(sampleBilinearRGB(frame, px + s_off * dux - d_off * dvx, py + s_off * duy - d_off * dvy));
            const float e_t = rgbLuma(sampleBilinearRGB(frame, px - d_off * dux - s_off * dvx, py - d_off * duy - s_off * dvy));
            const float e_b = rgbLuma(sampleBilinearRGB(frame, px - d_off * dux + s_off * dvx, py - d_off * duy + s_off * dvy));
            const float e_tr_t = rgbLuma(sampleBilinearRGB(frame, px + d_off * dux - s_off * dvx, py + d_off * duy - s_off * dvy));
            const float e_tr_b = rgbLuma(sampleBilinearRGB(frame, px + d_off * dux + s_off * dvx, py + d_off * duy + s_off * dvy));
            const float horiz_jump = e_r - e_l;
            const float vert_jump_l = e_b - e_t;         // K (top) -> gray (bot) is positive!
            const float vert_jump_r = e_tr_t - e_tr_b;   // W (top) -> red/gray52 (bot) is positive!
            if (horiz_jump < 0.55f * cfg.min_kw_contrast) return -1e6f;
            if (l_bl <= l_tl + 10.0f || l_br >= l_tr - 10.0f) return -1e6f;
            return horiz_jump + 0.7f * std::max(0.0f, vert_jump_l) + 0.7f * std::max(0.0f, vert_jump_r);
        };

        float best_score = -1e5f;
        float best_kw = 0.0f;
        float bx = cx0, by = cy0;
        const float coarse_step = std::max(1.5f, search_r / 7.0f);

        for (float dv = -search_r; dv <= search_r + 1e-3f; dv += coarse_step) {
            for (float du = -search_r; du <= search_r + 1e-3f; du += coarse_step) {
                const float px = cx0 + du * dux + dv * dvx;
                const float py = cy0 + du * duy + dv * dvy;
                float kw = 0.0f;
                const float sc = scoreCorner(px, py, kw);
                if (sc > best_score) {
                    best_score = sc;
                    best_kw = kw;
                    bx = px;
                    by = py;
                }
            }
        }
        if (best_score < 0.0f) return false;

        // Fine 0.5-px sub-pixel refinement around coarse optimum
        const float fine_r = coarse_step;
        float fx = bx, fy = by;
        for (float dv = -fine_r; dv <= fine_r + 1e-3f; dv += 0.5f) {
            for (float du = -fine_r; du <= fine_r + 1e-3f; du += 0.5f) {
                const float px = bx + du * dux + dv * dvx;
                const float py = by + du * duy + dv * dvy;
                float kw = 0.0f;
                const float sc = scoreCorner(px, py, kw);
                if (sc > best_score) {
                    best_score = sc;
                    best_kw = kw;
                    fx = px;
                    fy = py;
                }
            }
        }
        out_pt = {fx, fy};
        out_kw = best_kw;
        return best_kw >= cfg.min_kw_contrast;
    };

    // Try nominal orientation (+1) and 180-deg flipped (-1), selecting whichever detects all 4 corners
    // with the expected 3 Red corners + 1 Achromatic (BR) orientation anchor!
    for (int pass = 0; pass < 2; ++pass) {
        const float sign_dir = (pass == 0) ? 1.0f : -1.0f;
        std::array<Point2f, 4> found_pts = {};
        int found_cnt = 0;
        for (int i = 0; i < 4; ++i) {
            float kw = 0.0f;
            if (refineCorner(metric_corners[static_cast<size_t>(i)], sign_dir, found_pts[static_cast<size_t>(i)], kw)) {
                ++found_cnt;
            }
        }
        if (found_cnt > res.fiducials_found) {
            res.fiducials_found = found_cnt;
        }
        if (found_cnt < 4) continue;

        Homography3x3 H;
        if (!H.solveFrom4Points(metric_corners, found_pts)) continue;

        // Sample all 4 corners' 4 sub-squares: K05 (TL), W90 (TR), MidGray (BL), Color/Anchor (BR)
        std::array<std::array<float, 3>, 4> k_rgb, w_rgb, g_rgb, c_rgb;
        const float t = sub_tile_mm;
        for (int i = 0; i < 4; ++i) {
            const float cx = metric_corners[static_cast<size_t>(i)].x;
            const float cy = metric_corners[static_cast<size_t>(i)].y;
            k_rgb[static_cast<size_t>(i)] = samplePatchMedianRGB(frame, H, cx - t, cy - t, cx - 0.18f * t, cy);
            w_rgb[static_cast<size_t>(i)] = samplePatchMedianRGB(frame, H, cx + 0.18f * t, cy - t, cx + t, cy);
            g_rgb[static_cast<size_t>(i)] = samplePatchMedianRGB(frame, H, cx - t, cy, cx, cy + t);
            c_rgb[static_cast<size_t>(i)] = samplePatchMedianRGB(frame, H, cx, cy, cx + t, cy + t);
        }

        // Verify orientation signature: TL, TR, BL should have positive Red chroma (R - G > 14 DN),
        // while BR is the neutral Gray 52% anchor (|R - G| < 18 DN and strictly less red than TL/TR/BL).
        std::array<float, 4> red_chroma;
        for (int i = 0; i < 4; ++i) {
            red_chroma[static_cast<size_t>(i)] = c_rgb[static_cast<size_t>(i)][0] - c_rgb[static_cast<size_t>(i)][1];
        }
        const float min_red_c = std::min({red_chroma[0], red_chroma[1], red_chroma[2]});
        if (min_red_c < 14.0f || red_chroma[3] > 0.55f * min_red_c) {
            continue; // Wrong 180-deg flip or false detection
        }

        // Compute 4-corner shading & black-floor asymmetry diagnostics
        float w_min = 1e9f, w_max = -1e9f, w_sum = 0.0f;
        float k_min = 1e9f, k_max = -1e9f;
        std::array<float, 3> w_mean = {0, 0, 0};
        std::array<float, 3> k_mean = {0, 0, 0};
        for (int i = 0; i < 4; ++i) {
            const float wl = rgbLuma(w_rgb[static_cast<size_t>(i)]);
            const float kl = rgbLuma(k_rgb[static_cast<size_t>(i)]);
            w_min = std::min(w_min, wl);
            w_max = std::max(w_max, wl);
            w_sum += wl;
            k_min = std::min(k_min, kl);
            k_max = std::max(k_max, kl);
            for (int ch = 0; ch < 3; ++ch) {
                w_mean[ch] += 0.25f * w_rgb[static_cast<size_t>(i)][ch];
                k_mean[ch] += 0.25f * k_rgb[static_cast<size_t>(i)][ch];
            }
        }

        // Locally shading-normalize each corner's mid-gray & red tile relative to its own corner's W90
        // so spatial shading ramps across the 45 mm label don't distort the 6-knot CRF!
        std::array<std::array<float, 3>, 6> obs_neutrals_01;
        std::array<std::array<float, 3>, 3> obs_reds_01;
        for (int ch = 0; ch < 3; ++ch) {
            obs_neutrals_01[0][ch] = w_mean[ch] / 255.0f; // W90
            obs_neutrals_01[5][ch] = k_mean[ch] / 255.0f; // K05
            for (int i = 0; i < 4; ++i) {
                const float loc_scale = w_mean[ch] / std::max(10.0f, w_rgb[static_cast<size_t>(i)][ch]);
                obs_neutrals_01[static_cast<size_t>(i + 1)][ch] =
                    clampf((g_rgb[static_cast<size_t>(i)][ch] * loc_scale) / 255.0f, 0.0f, 1.0f);
                if (i < 3) {
                    obs_reds_01[static_cast<size_t>(i)][ch] =
                        clampf((c_rgb[static_cast<size_t>(i)][ch] * loc_scale) / 255.0f, 0.0f, 1.0f);
                }
            }
        }

        SmartFiducialModel candidate;
        if (!fitSmartFiducialColorModel(obs_neutrals_01, obs_reds_01, cfg, candidate)) {
            continue;
        }

        // Measure median 4-corner 5-deg slanted-edge PSF sigma (mm)
        std::vector<float> psfs;
        for (int i = 0; i < 4; ++i) {
            const float sig = estimateCornerSlantedEdgePsfMm(
                frame, H, metric_corners[static_cast<size_t>(i)].x, metric_corners[static_cast<size_t>(i)].y, sub_tile_mm);
            if (sig > 0.0f) psfs.push_back(sig);
        }
        if (!psfs.empty()) {
            std::sort(psfs.begin(), psfs.end());
            candidate.psf_sigma_mm = psfs[psfs.size() / 2];
        }

        candidate.fiducials_found = 4;
        candidate.flipped_180 = (pass == 1);
        candidate.corners_img = found_pts;
        candidate.metric_to_img = H;
        const float w_mean_luma = 0.25f * w_sum;
        const float k_mean_luma = 0.25f * (rgbLuma(k_rgb[0]) + rgbLuma(k_rgb[1]) + rgbLuma(k_rgb[2]) + rgbLuma(k_rgb[3]));
        candidate.shading_asymmetry = (w_mean_luma > 1e-3f) ? ((w_max - w_min) / w_mean_luma) : 0.0f;
        candidate.black_asymmetry = k_max - k_min;

        // Stationary glare & inter-fiducial self-consistency checks (camera- & lighting-invariant!)
        {
            std::array<float, 4> wl_arr = {
                rgbLuma(w_rgb[0]), rgbLuma(w_rgb[1]), rgbLuma(w_rgb[2]), rgbLuma(w_rgb[3])
            };
            std::array<float, 4> wl_sorted = wl_arr;
            std::sort(wl_sorted.begin(), wl_sorted.end());
            candidate.w90_median_luma = 0.5f * (wl_sorted[1] + wl_sorted[2]);

            float max_w_rgb = 0.0f;
            for (int i = 0; i < 4; ++i) {
                max_w_rgb = std::max({max_w_rgb, w_rgb[static_cast<size_t>(i)][0],
                                      w_rgb[static_cast<size_t>(i)][1], w_rgb[static_cast<size_t>(i)][2]});
            }
            candidate.w90_max_rgb = max_w_rgb;
            candidate.dynamic_range_dn = w_mean_luma - k_mean_luma;

            // 1. 4-corner W90 planar twist |(TL+BR) - (TR+BL)| / (2*W_mean) & K05 corner spread
            //    Smooth directional lighting ramps stay planar (twist ~ 0); punctate glare on 1 corner breaks planarity!
            candidate.w90_twist_frac = (w_mean_luma > 1.0f)
                ? (std::abs((wl_arr[0] + wl_arr[3]) - (wl_arr[1] + wl_arr[2])) / (2.0f * w_mean_luma))
                : 0.0f;
            candidate.k05_spread_frac = (w_mean_luma > 1.0f)
                ? ((k_max - k_min) / w_mean_luma)
                : 0.0f;

            // 2. 6-knot neutral curve strict monotonicity & leave-one-out smooth PCHIP residual
            bool neutral_mono_ok = true;
            const float min_step_01 = cfg.min_neutral_step_dn / 255.0f;
            std::array<float, 6> obs_luma_01;
            for (int k = 0; k < 6; ++k) {
                obs_luma_01[static_cast<size_t>(k)] =
                    0.2126f * obs_neutrals_01[static_cast<size_t>(k)][0] +
                    0.7152f * obs_neutrals_01[static_cast<size_t>(k)][1] +
                    0.0722f * obs_neutrals_01[static_cast<size_t>(k)][2];
                if (k > 0) {
                    for (int ch = 0; ch < 3; ++ch) {
                        if (obs_neutrals_01[static_cast<size_t>(k - 1)][ch] -
                            obs_neutrals_01[static_cast<size_t>(k)][ch] < min_step_01) {
                            neutral_mono_ok = false;
                        }
                    }
                }
            }
            const float luma_span = std::max(0.05f, obs_luma_01[0] - obs_luma_01[5]);
            float max_loo = 0.0f;
            for (int hold = 1; hold <= 4; ++hold) {
                std::vector<float> rx, ry;
                rx.reserve(5);
                ry.reserve(5);
                for (int k = 5; k >= 0; --k) {
                    if (k == hold) continue;
                    rx.push_back(cfg.neutral_reflectances[static_cast<size_t>(k)]);
                    ry.push_back(obs_luma_01[static_cast<size_t>(k)]);
                }
                MonotonePchip1D fwd_crf;
                if (fwd_crf.fit(rx, ry)) {
                    const float pred = fwd_crf.eval(cfg.neutral_reflectances[static_cast<size_t>(hold)], 0.0f, 1.0f);
                    const float err_frac = std::abs(obs_luma_01[static_cast<size_t>(hold)] - pred) / luma_span;
                    max_loo = std::max(max_loo, err_frac);
                } else {
                    max_loo = 1.0f;
                }
            }
            candidate.crf_loo_max_frac = max_loo;

            // 3. Neutral achromaticity consistency across the 5 non-black grays [W90..G18]
            //    Under any illuminant, neutral grays share the same (R/G, B/G) ratio!
            std::array<float, 5> rg_ratios, bg_ratios;
            for (int k = 0; k < 5; ++k) {
                const float g_safe = std::max(0.04f, obs_neutrals_01[static_cast<size_t>(k)][1]);
                rg_ratios[static_cast<size_t>(k)] = obs_neutrals_01[static_cast<size_t>(k)][0] / g_safe;
                bg_ratios[static_cast<size_t>(k)] = obs_neutrals_01[static_cast<size_t>(k)][2] / g_safe;
            }
            auto rg_s = rg_ratios;
            auto bg_s = bg_ratios;
            std::sort(rg_s.begin(), rg_s.end());
            std::sort(bg_s.begin(), bg_s.end());
            const float med_rg = std::max(0.05f, rg_s[2]);
            const float med_bg = std::max(0.05f, bg_s[2]);
            float max_cdev = 0.0f;
            for (int k = 0; k < 5; ++k) {
                max_cdev = std::max(max_cdev, std::abs(rg_ratios[static_cast<size_t>(k)] - med_rg) / med_rg);
                max_cdev = std::max(max_cdev, std::abs(bg_ratios[static_cast<size_t>(k)] - med_bg) / med_bg);
            }
            candidate.neutral_chroma_dev = max_cdev;

            // 4. 3-step crimson Green-absorption ordering after CRF linearization (Red-L > Red-M > Red-D in G)
            bool crimson_order_ok = true;
            std::array<float, 3> red_lin_r, red_lin_g;
            for (int i = 0; i < 3; ++i) {
                red_lin_r[static_cast<size_t>(i)] = candidate.crf_inv[0].eval(obs_reds_01[static_cast<size_t>(i)][0]);
                red_lin_g[static_cast<size_t>(i)] = candidate.crf_inv[1].eval(obs_reds_01[static_cast<size_t>(i)][1]);
                if (red_lin_r[static_cast<size_t>(i)] <= red_lin_g[static_cast<size_t>(i)]) {
                    crimson_order_ok = false;
                }
            }
            if (!(red_lin_g[0] > red_lin_g[1] && red_lin_g[1] > red_lin_g[2])) {
                crimson_order_ok = false;
            }

            // Evaluate priority warning flags
            candidate.consistency_ok = true;
            candidate.glare_warning = false;
            candidate.hard_clipped = false;
            if (candidate.w90_max_rgb >= cfg.hard_clip_dn) {
                candidate.hard_clipped = true;
                candidate.glare_warning = true;
                candidate.consistency_ok = false;
                candidate.warning_code = "FIDUCIAL_CLIPPED";
                candidate.warning_message = "Bright glare clipped on fiducial — shift phone angle slightly";
            } else if (candidate.w90_max_rgb >= cfg.warn_clip_dn) {
                candidate.glare_warning = true;
                candidate.consistency_ok = false;
                candidate.warning_code = "FIDUCIAL_APPROACHING_CLIP";
                candidate.warning_message = "Bright glare approaching clip — shift phone angle slightly";
            } else if (candidate.w90_twist_frac > cfg.max_w90_twist_frac ||
                       candidate.k05_spread_frac > cfg.max_k05_spread_frac ||
                       candidate.shading_asymmetry > cfg.max_w90_spread_frac) {
                candidate.glare_warning = true;
                candidate.consistency_ok = false;
                candidate.warning_code = "FIDUCIAL_GLARE_SKEW";
                candidate.warning_message = "Uneven glare on fiducials — shift phone angle slightly";
            } else if (!neutral_mono_ok ||
                       candidate.crf_loo_max_frac > cfg.max_crf_loo_frac ||
                       candidate.neutral_chroma_dev > cfg.max_neutral_chroma_dev ||
                       !crimson_order_ok ||
                       candidate.ccm_fit_rmse > cfg.max_ccm_fit_rmse) {
                candidate.glare_warning = true;
                candidate.consistency_ok = false;
                candidate.warning_code = "FIDUCIAL_COLOR_SKEW";
                candidate.warning_message = "Fiducial swatches look skewed — shift angle to avoid glare or shadow";
            } else if (candidate.dynamic_range_dn < cfg.min_dynamic_range_dn ||
                       candidate.w90_median_luma < cfg.min_w90_luma_dn) {
                candidate.glare_warning = true;
                candidate.consistency_ok = false;
                candidate.warning_code = "FIDUCIAL_LOW_CONTRAST";
                candidate.warning_message = "Too dark or hazy — move to brighter even light";
            }
        }
        {
            const Point2f pc = H.map({0.0f, 0.0f});
            const Point2f pp = H.map({10.0f, 0.0f});
            const Point2f pm = H.map({-10.0f, 0.0f});
            const Point2f pl0 = H.map({cfg.offset_l_mm - hl, cfg.offset_w_mm});
            const Point2f pl1 = H.map({cfg.offset_l_mm + hl, cfg.offset_w_mm});
            const Point2f pw0 = H.map({cfg.offset_l_mm, cfg.offset_w_mm - hw});
            const Point2f pw1 = H.map({cfg.offset_l_mm, cfg.offset_w_mm + hw});
            const float ppm_l = std::hypot(pl1.x - pl0.x, pl1.y - pl0.y) / std::max(1.0f, cfg.rect_l_mm);
            const float ppm_w = std::hypot(pw1.x - pw0.x, pw1.y - pw0.y) / std::max(1.0f, cfg.rect_w_mm);
            candidate.inferred_strip_pose.valid = true;
            candidate.inferred_strip_pose.cx = pc.x;
            candidate.inferred_strip_pose.cy = pc.y;
            candidate.inferred_strip_pose.angle_deg =
                std::atan2(pp.y - pm.y, pp.x - pm.x) * 57.29577951308232f;
            candidate.inferred_strip_pose.px_per_mm = 0.5f * (ppm_l + ppm_w);
        }

        // Decode optional 1D Code 128 barcode centered along the top fiducial corridor
        // (L = offset_l_mm - hl, scanning across W from +half_gap_w to -half_gap_w = Portrait left-to-right!).
        // Sample 7 individual scanlines and try narrow bands + single rows so residual paper curl,
        // homography skew, or partial glare never smears all 0.22 mm bars together.
        const float half_gap_w = hw - 0.5f * cfg.square_mm - 0.35f;
        if (half_gap_w >= 4.0f) {
            constexpr int kCols = 640;
            constexpr int kRows = 7;
            const float l_center = cfg.offset_l_mm - hl;
            const float half_h = 0.30f * cfg.square_mm;
            std::array<std::vector<float>, kRows> row_profs;
            for (int r = 0; r < kRows; ++r) {
                row_profs[static_cast<size_t>(r)].resize(static_cast<size_t>(kCols), 0.0f);
                const float frac_r = -1.0f + 2.0f * (static_cast<float>(r) / static_cast<float>(kRows - 1));
                const float l_mm = l_center + frac_r * half_h;
                for (int c = 0; c < kCols; ++c) {
                    const float frac_c = static_cast<float>(c) / static_cast<float>(kCols - 1);
                    const float w_mm = cfg.offset_w_mm + half_gap_w * (1.0f - 2.0f * frac_c);
                    const Point2f ip = H.map({l_mm, w_mm});
                    row_profs[static_cast<size_t>(r)][static_cast<size_t>(c)] =
                        rgbLuma(sampleBilinearRGB(frame, ip.x, ip.y));
                }
            }

            auto avgBand = [&](int r0, int r1) -> std::vector<float> {
                std::vector<float> out(static_cast<size_t>(kCols), 0.0f);
                const float inv = 1.0f / static_cast<float>(r1 - r0 + 1);
                for (int r = r0; r <= r1; ++r) {
                    const auto& rp = row_profs[static_cast<size_t>(r)];
                    for (int c = 0; c < kCols; ++c) out[static_cast<size_t>(c)] += rp[static_cast<size_t>(c)] * inv;
                }
                return out;
            };

            // Try order: center 3-row band -> full 7-row band -> upper/lower 3-row bands -> individual scanlines
            const int bands[4][2] = {{2, 4}, {0, 6}, {0, 2}, {4, 6}};
            for (int bi = 0; bi < 4 && candidate.device_id.empty(); ++bi) {
                candidate.device_id = decodeCode128FromProfile(avgBand(bands[bi][0], bands[bi][1]));
            }
            const int single_order[5] = {3, 2, 4, 1, 5};
            for (int si = 0; si < 5 && candidate.device_id.empty(); ++si) {
                candidate.device_id = decodeCode128FromProfile(row_profs[static_cast<size_t>(single_order[si])]);
            }
        }
        return candidate;
    }

    return res;
}

SmartFiducialModel detectSmartFiducialUpstream(const ImageView& frame,
                                               const SmartFiducialConfig& cfg,
                                               const std::array<Point2f, 4>* guide_corners_hint,
                                               float guide_square_px_hint) {
    SmartFiducialModel res;
    if (frame.data == nullptr || frame.width < 40 || frame.height < 40) return res;

    // 1. Build a fast ~320 px downsampled luma image for O(1) multi-scale X-junction saddle detection
    const int long_dim = std::max(frame.width, frame.height);
    const float ds_scale = (long_dim > 320) ? (320.0f / static_cast<float>(long_dim)) : 1.0f;
    const int dw = std::max(32, static_cast<int>(std::round(static_cast<float>(frame.width) * ds_scale)));
    const int dh = std::max(32, static_cast<int>(std::round(static_cast<float>(frame.height) * ds_scale)));
    const float sx_inv = static_cast<float>(frame.width) / static_cast<float>(dw);
    const float sy_inv = static_cast<float>(frame.height) / static_cast<float>(dh);

    const bool is_rgb = (frame.format == PixelFormat::RGBA8 || frame.format == PixelFormat::RGB8 ||
                         frame.format == PixelFormat::BGRA8);
    const int bpp = (frame.format == PixelFormat::RGB8) ? 3 : 4;
    const int r_idx = (frame.format == PixelFormat::BGRA8) ? 2 : 0;
    const int g_idx = 1;
    const int b_idx = (frame.format == PixelFormat::BGRA8) ? 0 : 2;

    std::vector<float> ds_luma(static_cast<size_t>(dw * dh), 0.0f);
    for (int y = 0; y < dh; ++y) {
        const int sy = std::min(frame.height - 1, static_cast<int>(std::floor((static_cast<float>(y) + 0.5f) * sy_inv)));
        const uint8_t* row = frame.data + static_cast<size_t>(sy) * static_cast<size_t>(frame.stride_bytes);
        for (int x = 0; x < dw; ++x) {
            const int sx = std::min(frame.width - 1, static_cast<int>(std::floor((static_cast<float>(x) + 0.5f) * sx_inv)));
            if (is_rgb) {
                const uint8_t* p = row + static_cast<size_t>(sx) * static_cast<size_t>(bpp);
                ds_luma[static_cast<size_t>(y * dw + x)] =
                    0.2126f * p[r_idx] + 0.7152f * p[g_idx] + 0.0722f * p[b_idx];
            } else if (frame.format == PixelFormat::Gray8) {
                ds_luma[static_cast<size_t>(y * dw + x)] = static_cast<float>(row[sx]);
            } else {
                const float* fp = reinterpret_cast<const float*>(row);
                ds_luma[static_cast<size_t>(y * dw + x)] = fp[sx];
            }
        }
    }

    // Rotation-invariant 4-quadrant X-junction score:
    // On ANY straight edge [A,A,B,B] or 2-color L-corner [A,A,A,B], the 3rd-largest adjacent quadrant
    // difference d[2] is identically 0! On our 3/4-tone [K, W, Gray, Red] fiducial X-junctions,
    // ALL 3 major transitions (K-W, K-Gray, W-Red) are strong -> d[2] lights up cleanly at any angle!
    auto evalXJunction4 = [&](float q0, float q1, float q2, float q3) -> float {
        const float vmin = std::min({q0, q1, q2, q3});
        const float vmax = std::max({q0, q1, q2, q3});
        const float span = vmax - vmin;
        if (span < cfg.min_kw_contrast) return 0.0f;
        float d[4] = {
            std::abs(q0 - q1),
            std::abs(q1 - q2),
            std::abs(q2 - q3),
            std::abs(q3 - q0)
        };
        std::sort(d, d + 4); // d[0] <= d[1] <= d[2] <= d[3]
        // d[1] is the 3rd-largest (2nd-smallest) adjacent quadrant difference!
        if (d[1] < 14.0f) return 0.0f;
        return d[1] * std::sqrt(span);
    };

    auto scoreDsPoint = [&](int x, int y, const int* radii, int n_radii) -> float {
        float best = 0.0f;
        for (int ri = 0; ri < n_radii; ++ri) {
            const int r = radii[ri];
            if (x < r || y < r || x + r >= dw || y + r >= dh) continue;
            // Axis-aligned diagonal quadrants
            const float s_diag = evalXJunction4(
                ds_luma[static_cast<size_t>((y - r) * dw + (x - r))],
                ds_luma[static_cast<size_t>((y - r) * dw + (x + r))],
                ds_luma[static_cast<size_t>((y + r) * dw + (x + r))],
                ds_luma[static_cast<size_t>((y + r) * dw + (x - r))]);
            // 45-deg rotated cardinal quadrants
            const float s_card = evalXJunction4(
                ds_luma[static_cast<size_t>((y - r) * dw + x)],
                ds_luma[static_cast<size_t>(y * dw + (x + r))],
                ds_luma[static_cast<size_t>((y + r) * dw + x)],
                ds_luma[static_cast<size_t>(y * dw + (x - r))]);
            best = std::max(best, std::max(s_diag, s_card));
        }
        return best;
    };

    // Shared validator: given 4 candidate X-junction points in image coordinates, order them clockwise,
    // test all 4 cyclic assignments to [TL, TR, BR, BL], refine sub-pixel X-junctions, decode the
    // 3-Red + 1-Gray orientation anchor, and fit the full homography + PCHIP CRF + Root-Poly CCM!
    const float hl = 0.5f * cfg.rect_l_mm;
    const float hw = 0.5f * cfg.rect_w_mm;
    const float sub_tile_mm = cfg.subTileMm();
    const std::array<Point2f, 4> metric_corners = {{
        {cfg.offset_l_mm - hl, cfg.offset_w_mm - hw},
        {cfg.offset_l_mm + hl, cfg.offset_w_mm - hw},
        {cfg.offset_l_mm - hl, cfg.offset_w_mm + hw},
        {cfg.offset_l_mm + hl, cfg.offset_w_mm + hw}
    }};
    const float target_aspect = cfg.rect_l_mm / std::max(1.0f, cfg.rect_w_mm);

    auto evaluateQuad = [&](std::array<Point2f, 4> raw_pts, SmartFiducialModel& out_model) -> bool {
        // Order 4 corners clockwise in image coords (+Y down -> ascending atan2(dy, dx))
        float mcx = 0.0f, mcy = 0.0f;
        for (const auto& p : raw_pts) { mcx += 0.25f * p.x; mcy += 0.25f * p.y; }
        std::sort(raw_pts.begin(), raw_pts.end(), [&](Point2f a, Point2f b) {
            return std::atan2(a.y - mcy, a.x - mcx) < std::atan2(b.y - mcy, b.x - mcx);
        });

        for (int shift = 0; shift < 4; ++shift) {
            // Clockwise cycle: Q0=TL, Q1=TR, Q2=BR, Q3=BL -> metric order is [TL, TR, BL, BR]
            const Point2f p_tl = raw_pts[static_cast<size_t>(shift)];
            const Point2f p_tr = raw_pts[static_cast<size_t>((shift + 1) % 4)];
            const Point2f p_br = raw_pts[static_cast<size_t>((shift + 2) % 4)];
            const Point2f p_bl = raw_pts[static_cast<size_t>((shift + 3) % 4)];

            const float len_l = 0.5f * (std::hypot(p_tr.x - p_tl.x, p_tr.y - p_tl.y) +
                                        std::hypot(p_br.x - p_bl.x, p_br.y - p_bl.y));
            const float len_w = 0.5f * (std::hypot(p_bl.x - p_tl.x, p_bl.y - p_tl.y) +
                                        std::hypot(p_br.x - p_tr.x, p_br.y - p_tr.y));
            if (len_l < 24.0f || len_w < 12.0f) continue;
            const float obs_aspect = len_l / len_w;
            if (obs_aspect < 0.65f * target_aspect || obs_aspect > 1.55f * target_aspect) continue;

            std::array<Point2f, 4> assigned = {p_tl, p_tr, p_bl, p_br};
            Homography3x3 H0;
            if (!H0.solveFrom4Points(metric_corners, assigned)) continue;

            // Compute local strip pose from coarse homography and run our exact sub-pixel X-junction refinement!
            const Point2f pc0 = H0.map({0.0f, 0.0f});
            const Point2f pp0 = H0.map({10.0f, 0.0f});
            const Point2f pm0 = H0.map({-10.0f, 0.0f});
            Pose2D rough_pose;
            rough_pose.valid = true;
            rough_pose.cx = pc0.x;
            rough_pose.cy = pc0.y;
            rough_pose.angle_deg = std::atan2(pp0.y - pm0.y, pp0.x - pm0.x) * 57.29577951308232f;
            rough_pose.px_per_mm = 0.5f * (len_l / std::max(1.0f, cfg.rect_l_mm) +
                                           len_w / std::max(1.0f, cfg.rect_w_mm));

            SmartFiducialConfig tight_cfg = cfg;
            tight_cfg.search_radius_mm = std::max(1.8f, 0.75f * sub_tile_mm);
            auto cand = detectSmartFiducialLabel(frame, rough_pose, rough_pose.px_per_mm, tight_cfg);
            if (cand.valid && cand.fiducials_found == 4) {
                cand.detected_upstream = true;
                out_model = std::move(cand);
                return true;
            }
        }
        return false;
    };

    // 2. Tier-1 Fast Guided 4-Corner Search (when live viewfinder 4-square guide hints are provided!)
    //    Strictly cap search_r < 0.38 * min(guide corner spacing) so the 4 search windows NEVER overlap
    //    even at compact half-size phone guides, and probe 3 scales around est_sub_ds to cover hand distance jitter!
    if (guide_corners_hint != nullptr) {
        const float est_sub_ds = (guide_square_px_hint > 4.0f)
            ? (0.5f * guide_square_px_hint * ds_scale)
            : (0.04f * static_cast<float>(std::min(dw, dh)));
        const int r1 = std::max(2, static_cast<int>(std::round(0.35f * est_sub_ds)));
        const int r2 = std::max(r1 + 1, static_cast<int>(std::round(0.58f * est_sub_ds)));
        const int r3 = std::max(r2 + 1, static_cast<int>(std::round(0.85f * est_sub_ds)));
        const int radii[3] = {r1, r2, r3};

        float min_corner_dist_ds = static_cast<float>(std::min(dw, dh));
        for (int a = 0; a < 4; ++a) {
            for (int b = a + 1; b < 4; ++b) {
                const float d = std::hypot(
                    ((*guide_corners_hint)[static_cast<size_t>(a)].x - (*guide_corners_hint)[static_cast<size_t>(b)].x) * ds_scale,
                    ((*guide_corners_hint)[static_cast<size_t>(a)].y - (*guide_corners_hint)[static_cast<size_t>(b)].y) * ds_scale);
                if (d > 4.0f) min_corner_dist_ds = std::min(min_corner_dist_ds, d);
            }
        }
        const int max_non_overlap = std::max(6, static_cast<int>(std::floor(0.38f * min_corner_dist_ds)));
        const int max_frame_r = std::max(10, static_cast<int>(std::round(0.22f * static_cast<float>(std::min(dw, dh)))));
        const int search_r = std::min(max_non_overlap, max_frame_r);

        std::array<Point2f, 4> t1_pts = {};
        int t1_found = 0;
        for (int i = 0; i < 4; ++i) {
            const int gx = static_cast<int>(std::round((*guide_corners_hint)[static_cast<size_t>(i)].x * ds_scale));
            const int gy = static_cast<int>(std::round((*guide_corners_hint)[static_cast<size_t>(i)].y * ds_scale));
            float best_s = 0.0f;
            int bx = gx, by = gy;
            const int y0 = std::max(r3, gy - search_r);
            const int y1 = std::min(dh - 1 - r3, gy + search_r);
            const int x0 = std::max(r3, gx - search_r);
            const int x1 = std::min(dw - 1 - r3, gx + search_r);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    const float sc = scoreDsPoint(x, y, radii, 3);
                    if (sc > best_s) {
                        best_s = sc;
                        bx = x;
                        by = y;
                    }
                }
            }
            if (best_s > 0.0f) {
                t1_pts[static_cast<size_t>(i)] = {(static_cast<float>(bx) + 0.5f) * sx_inv,
                                                  (static_cast<float>(by) + 0.5f) * sy_inv};
                ++t1_found;
            }
        }
        if (t1_found > res.fiducials_found) res.fiducials_found = t1_found;
        if (t1_found == 4 && evaluateQuad(t1_pts, res)) {
            return res;
        }
    }

    // 3. Tier-2 Full-Frame Rotation-Invariant X-Junction Quad Finder (works anywhere in frame at 0..360 deg!)
    //    Includes r=2 ds_px for comfortable distant handheld captures (6..9 px/mm) plus local 3x3 peak polish
    //    and center-proximity ranking so the centered cassette wins on multi-phantom bench sheets.
    const int full_radii[4] = {2, 4, 6, 9};
    std::vector<float> score_map(static_cast<size_t>(dw * dh), 0.0f);
    for (int y = 3; y < dh - 3; y += 2) {
        for (int x = 3; x < dw - 3; x += 2) {
            score_map[static_cast<size_t>(y * dw + x)] = scoreDsPoint(x, y, full_radii, 4);
        }
    }

    // Extract top 48 distinct non-max-suppressed X-junction peaks (refined to 1-ds-px peak)
    struct CandPt { float x; float y; float sc; };
    std::vector<CandPt> all_pts;
    all_pts.reserve(384);
    for (int y = 3; y < dh - 3; y += 2) {
        for (int x = 3; x < dw - 3; x += 2) {
            const float s = score_map[static_cast<size_t>(y * dw + x)];
            if (s > 110.0f) {
                all_pts.push_back({static_cast<float>(x), static_cast<float>(y), s});
            }
        }
    }
    std::sort(all_pts.begin(), all_pts.end(), [](const CandPt& a, const CandPt& b) { return a.sc > b.sc; });

    std::vector<CandPt> peaks;
    peaks.reserve(48);
    const float nms_r2 = 6.5f * 6.5f;
    for (const auto& c : all_pts) {
        bool near = false;
        for (const auto& p : peaks) {
            const float dx = c.x - p.x, dy = c.y - p.y;
            if (dx * dx + dy * dy < nms_r2) { near = true; break; }
        }
        if (!near) {
            // Refine stride-2 hit in its 3x3 ds-pixel neighborhood so r=2 peaks land on exact X-junction
            int bx = static_cast<int>(c.x);
            int by = static_cast<int>(c.y);
            float bs = c.sc;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = bx + dx;
                    const int ny = by + dy;
                    if (nx < 3 || ny < 3 || nx >= dw - 3 || ny >= dh - 3) continue;
                    const float ns = scoreDsPoint(nx, ny, full_radii, 4);
                    if (ns > bs) { bs = ns; bx = nx; by = ny; }
                }
            }
            peaks.push_back({static_cast<float>(bx), static_cast<float>(by), bs});
            if (peaks.size() >= 48) break;
        }
    }
    if (peaks.size() < 4) return res;

    // Fast parallelogram / rectangle completion search over top peaks, with center-proximity preference
    struct QuadCand { std::array<Point2f, 4> pts; float score; };
    std::vector<QuadCand> quads;
    const size_t K = peaks.size();
    const float ds_cx = 0.5f * static_cast<float>(dw);
    const float ds_cy = 0.5f * static_cast<float>(dh);
    const float ds_norm = std::max(1.0f, 0.5f * static_cast<float>(std::min(dw, dh)));
    for (size_t i = 0; i < K; ++i) {
        for (size_t j = i + 1; j < K; ++j) {
            const float vx1 = peaks[j].x - peaks[i].x;
            const float vy1 = peaks[j].y - peaks[i].y;
            const float l1 = std::hypot(vx1, vy1);
            if (l1 < 12.0f) continue;
            for (size_t k = i + 1; k < K; ++k) {
                if (k == j) continue;
                const float vx2 = peaks[k].x - peaks[i].x;
                const float vy2 = peaks[k].y - peaks[i].y;
                const float l2 = std::hypot(vx2, vy2);
                if (l2 < 12.0f) continue;
                // Require near-orthogonal adjacent sides (cos(theta) within +/-0.38 -> 90 +/- 22 deg)
                const float cos_t = std::abs(vx1 * vx2 + vy1 * vy2) / (l1 * l2);
                if (cos_t > 0.38f) continue;
                const float ratio = std::max(l1, l2) / std::min(l1, l2);
                const float exp_ratio = std::max(target_aspect, 1.0f / std::max(0.1f, target_aspect));
                if (ratio < 0.65f * exp_ratio || ratio > 1.55f * exp_ratio) continue;

                // Expected 4th corner by parallelogram completion: P3 = Pj + Pk - Pi
                const float ex = peaks[j].x + peaks[k].x - peaks[i].x;
                const float ey = peaks[j].y + peaks[k].y - peaks[i].y;
                const float tol = std::max(5.0f, 0.22f * std::min(l1, l2));
                int best_m = -1;
                float best_d = tol;
                for (size_t m = 0; m < K; ++m) {
                    if (m == i || m == j || m == k) continue;
                    const float dm = std::hypot(peaks[m].x - ex, peaks[m].y - ey);
                    if (dm < best_d) { best_d = dm; best_m = static_cast<int>(m); }
                }
                if (best_m >= 0) {
                    const size_t m = static_cast<size_t>(best_m);
                    std::array<Point2f, 4> qpts = {{
                        {(peaks[i].x + 0.5f) * sx_inv, (peaks[i].y + 0.5f) * sy_inv},
                        {(peaks[j].x + 0.5f) * sx_inv, (peaks[j].y + 0.5f) * sy_inv},
                        {(peaks[k].x + 0.5f) * sx_inv, (peaks[k].y + 0.5f) * sy_inv},
                        {(peaks[m].x + 0.5f) * sx_inv, (peaks[m].y + 0.5f) * sy_inv}
                    }};
                    const float qcx = 0.25f * (peaks[i].x + peaks[j].x + peaks[k].x + peaks[m].x);
                    const float qcy = 0.25f * (peaks[i].y + peaks[j].y + peaks[k].y + peaks[m].y);
                    const float cd = std::hypot(qcx - ds_cx, qcy - ds_cy) / ds_norm;
                    const float center_w = 1.0f / (1.0f + 1.25f * cd * cd);
                    const float qsc = center_w * (peaks[i].sc + peaks[j].sc + peaks[k].sc + peaks[m].sc) / (1.0f + 0.5f * cos_t);
                    quads.push_back({qpts, qsc});
                }
            }
        }
    }

    std::sort(quads.begin(), quads.end(), [](const QuadCand& a, const QuadCand& b) { return a.score > b.score; });
    const size_t max_try = std::min<size_t>(quads.size(), 20);
    for (size_t qi = 0; qi < max_try; ++qi) {
        if (evaluateQuad(quads[qi].pts, res)) {
            return res;
        }
    }

    return res;
}

} // namespace tools
} // namespace fia
