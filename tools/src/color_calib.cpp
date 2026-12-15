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
                                          int grid_n = 11) {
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

    // Identity-prior Tikhonov regularization:
    //   min ||X w - y||^2 + lambda_lin * ||w_{0..2} - e_ch||^2 + lambda_cross * ||w_{3..5}||^2
    // Because `src_lin` is already white-balanced & linearized per-channel by the 6-knot neutral PCHIP CRF,
    // shrinking toward the Identity CCM `e_ch` (with stronger damping on degree-2 root cross-terms) keeps
    // unexcited color directions (e.g. cool north-sky B - G) rock-solid against office-printer halftone noise
    // while still fitting genuine Red-Green dye cross-channel correction cleanly!
    const double lam_lin = std::max(0.025, static_cast<double>(ridge_lambda));
    const double lam_cross = std::max(0.10, 4.0 * static_cast<double>(ridge_lambda));

    std::vector<std::vector<double>> XtX_base(6, std::vector<double>(6, 0.0));
    for (size_t i = 0; i < 6; ++i) {
        for (size_t j = 0; j < 6; ++j) {
            double s = 0.0;
            for (size_t k = 0; k < N; ++k) s += X[k][i] * X[k][j];
            XtX_base[i][j] = s;
        }
        XtX_base[i][i] += (i < 3) ? lam_lin : lam_cross;
    }

    for (int ch = 0; ch < 3; ++ch) {
        auto A = XtX_base;
        std::vector<double> Xty(6, 0.0);
        for (size_t i = 0; i < 6; ++i) {
            double s = 0.0;
            for (size_t k = 0; k < N; ++k) s += X[k][i] * static_cast<double>(dst_d65[k][ch]);
            Xty[i] = s;
        }
        // Pull diagonal channel weight toward 1.0 (Identity prior!)
        Xty[static_cast<size_t>(ch)] += lam_lin;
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

    // 1. Fit per-channel monotone PCHIP inverse CRF from the 6 neutral knots [W90..K05].
    //    Sort knots in ascending reference reflectance [K05..W90] and apply gentle Pool-Adjacent-Violators
    //    (PAV) isotonic projection so tiny 1-2 DN office-printer/noise inversions between adjacent gray swatches
    //    never abort a geometrically exact 4-corner lock!
    std::array<int, 6> order = {0, 1, 2, 3, 4, 5};
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return cfg.neutral_reflectances[static_cast<size_t>(a)] <
               cfg.neutral_reflectances[static_cast<size_t>(b)];
    });
    std::vector<float> ref_asc(6);
    for (int i = 0; i < 6; ++i) {
        ref_asc[static_cast<size_t>(i)] = cfg.neutral_reflectances[static_cast<size_t>(order[static_cast<size_t>(i)])];
    }

    // Require genuine overall black-to-white dynamic range (>= 20 DN in luma, >= 12 DN per channel)
    float luma_lo = 0.0f, luma_hi = 0.0f;
    {
        const auto& c_lo = obs_neutrals_01[static_cast<size_t>(order[0])];
        const auto& c_hi = obs_neutrals_01[static_cast<size_t>(order[5])];
        luma_lo = 0.2126f * c_lo[0] + 0.7152f * c_lo[1] + 0.0722f * c_lo[2];
        luma_hi = 0.2126f * c_hi[0] + 0.7152f * c_hi[1] + 0.0722f * c_hi[2];
    }
    if (luma_hi - luma_lo < 0.075f) return false;

    for (int ch = 0; ch < 3; ++ch) {
        std::array<float, 6> vals;
        for (int i = 0; i < 6; ++i) {
            vals[static_cast<size_t>(i)] = clampf(
                obs_neutrals_01[static_cast<size_t>(order[static_cast<size_t>(i)])][ch], 0.0f, 1.0f);
        }
        if (vals[5] - vals[0] < 0.045f) return false;

        // Pool Adjacent Violators (PAV) non-decreasing isotonic regression
        struct Block { float sum; int count; };
        std::vector<Block> blocks;
        blocks.reserve(6);
        for (int i = 0; i < 6; ++i) {
            blocks.push_back({vals[static_cast<size_t>(i)], 1});
            while (blocks.size() >= 2) {
                const auto& b_prev = blocks[blocks.size() - 2];
                const auto& b_curr = blocks.back();
                if (b_prev.sum / static_cast<float>(b_prev.count) >
                    b_curr.sum / static_cast<float>(b_curr.count)) {
                    blocks[blocks.size() - 2].sum += b_curr.sum;
                    blocks[blocks.size() - 2].count += b_curr.count;
                    blocks.pop_back();
                } else {
                    break;
                }
            }
        }
        std::vector<float> obs_mono(6);
        int idx = 0;
        for (const auto& bl : blocks) {
            const float mean_v = bl.sum / static_cast<float>(bl.count);
            for (int k = 0; k < bl.count; ++k) {
                obs_mono[static_cast<size_t>(idx++)] = mean_v;
            }
        }
        // Gentle strictness nudge so PCHIP always has distinct strictly increasing x knots
        constexpr float kMinStep = 0.0015f;
        for (int i = 1; i < 6; ++i) {
            if (obs_mono[static_cast<size_t>(i)] <= obs_mono[static_cast<size_t>(i - 1)] + kMinStep) {
                obs_mono[static_cast<size_t>(i)] = obs_mono[static_cast<size_t>(i - 1)] + kMinStep;
            }
        }
        if (obs_mono[5] > 1.0f) {
            const float excess = obs_mono[5] - 1.0f;
            for (int i = 5; i >= 0; --i) {
                obs_mono[static_cast<size_t>(i)] = std::max(0.0f, obs_mono[static_cast<size_t>(i)] - excess);
                if (i < 5 && obs_mono[static_cast<size_t>(i)] >= obs_mono[static_cast<size_t>(i + 1)] - kMinStep) {
                    obs_mono[static_cast<size_t>(i)] = std::max(0.0f, obs_mono[static_cast<size_t>(i + 1)] - kMinStep);
                }
            }
        }

        if (!out_model.crf_inv[ch].fit(obs_mono, ref_asc)) return false;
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

namespace {

// Perspective-exact 4-corner Smart Fiducial refiner & full radiometric/barcode evaluator.
// Given 4 approximate corner image points ordered [TL, TR, BL, BR], solves initial Homography3x3 H0,
// extracts exact per-corner Jacobian tangent vectors (eu, ev) in image px/mm (handling 0..35+ deg
// out-of-plane perspective tilt & foreshortening cleanly!), refines each X-junction to 0.5 px,
// re-solves projective H, verifies the 3-Red + 1-Gray BR anchor, estimates out-of-plane tilt angle,
// fits PCHIP inverse CRF + Root-Poly CCM + slanted-edge PSF, runs glare/consistency gates,
// and decodes the optional top-corridor 1D Code 128C barcode.
bool refineAndEvaluateFrom4Points(const ImageView& frame,
                                  const std::array<Point2f, 4>& seed_pts,
                                  const SmartFiducialConfig& cfg,
                                  float search_radius_mm,
                                  bool flipped_180,
                                  SmartFiducialModel& out_model,
                                  int* out_found_cnt = nullptr) {
    if (out_found_cnt != nullptr) *out_found_cnt = 0;
    if (frame.data == nullptr || frame.width < 32 || frame.height < 32) return false;

    const float hl = 0.5f * cfg.rect_l_mm;
    const float hw = 0.5f * cfg.rect_w_mm;
    const float sub_tile_mm = cfg.subTileMm();
    const std::array<Point2f, 4> metric_corners = {{
        {cfg.offset_l_mm - hl, cfg.offset_w_mm - hw},
        {cfg.offset_l_mm + hl, cfg.offset_w_mm - hw},
        {cfg.offset_l_mm - hl, cfg.offset_w_mm + hw},
        {cfg.offset_l_mm + hl, cfg.offset_w_mm + hw}
    }};

    Homography3x3 H0;
    if (!H0.solveFrom4Points(metric_corners, seed_pts)) return false;

    const float max_safe_mm = 0.42f * std::min(cfg.rect_l_mm, cfg.rect_w_mm);
    const float sr_mm = clampf(search_radius_mm, 1.4f, max_safe_mm);
    const float d_mm = 0.48f * sub_tile_mm;

    std::array<Point2f, 4> found_pts = {};
    int found_cnt = 0;

    for (int i = 0; i < 4; ++i) {
        const float cx_m = metric_corners[static_cast<size_t>(i)].x;
        const float cy_m = metric_corners[static_cast<size_t>(i)].y;
        const Point2f p_u1 = H0.map({cx_m + 0.5f, cy_m});
        const Point2f p_u0 = H0.map({cx_m - 0.5f, cy_m});
        const Point2f p_v1 = H0.map({cx_m, cy_m + 0.5f});
        const Point2f p_v0 = H0.map({cx_m, cy_m - 0.5f});
        const float eux = p_u1.x - p_u0.x, euy = p_u1.y - p_u0.y;
        const float evx = p_v1.x - p_v0.x, evy = p_v1.y - p_v0.y;
        const float su = std::hypot(eux, euy);
        const float sv = std::hypot(evx, evy);
        if (su < 2.2f || sv < 2.2f || su > 120.0f || sv > 120.0f) continue;

        const float min_s = std::min(su, sv);
        const float s_mm = std::max(0.20f * sub_tile_mm, 1.0f / std::max(1.0f, min_s));
        const float margin_px = std::max(2.0f, 0.85f * sub_tile_mm * min_s);
        const float max_x = static_cast<float>(frame.width - 1) - margin_px;
        const float max_y = static_cast<float>(frame.height - 1) - margin_px;

        const float du_x = d_mm * eux, du_y = d_mm * euy;
        const float dv_x = d_mm * evx, dv_y = d_mm * evy;
        const float su_x = s_mm * eux, su_y = s_mm * euy;
        const float sv_x = s_mm * evx, sv_y = s_mm * evy;

        auto scoreCorner = [&](float px, float py, float& kw_out) -> float {
            if (px < margin_px || px > max_x || py < margin_px || py > max_y) return -1e6f;
            const float l_tl = rgbLuma(sampleBilinearRGB(frame, px - du_x - dv_x, py - du_y - dv_y));
            const float l_tr = rgbLuma(sampleBilinearRGB(frame, px + du_x - dv_x, py + du_y - dv_y));
            const float l_bl = rgbLuma(sampleBilinearRGB(frame, px - du_x + dv_x, py - du_y + dv_y));
            const float l_br = rgbLuma(sampleBilinearRGB(frame, px + du_x + dv_x, py + du_y + dv_y));
            kw_out = l_tr - l_tl;
            if (kw_out < cfg.min_kw_contrast) return -1e6f;

            const float e_l    = rgbLuma(sampleBilinearRGB(frame, px - su_x - dv_x, py - su_y - dv_y));
            const float e_r    = rgbLuma(sampleBilinearRGB(frame, px + su_x - dv_x, py + su_y - dv_y));
            const float e_t    = rgbLuma(sampleBilinearRGB(frame, px - du_x - sv_x, py - du_y - sv_y));
            const float e_b    = rgbLuma(sampleBilinearRGB(frame, px - du_x + sv_x, py - du_y + sv_y));
            const float e_tr_t = rgbLuma(sampleBilinearRGB(frame, px + du_x - sv_x, py + du_y - sv_y));
            const float e_tr_b = rgbLuma(sampleBilinearRGB(frame, px + du_x + sv_x, py + du_y + sv_y));
            const float horiz_jump  = e_r - e_l;
            const float vert_jump_l = e_b - e_t;       // K (top) -> mid-gray (bot)
            const float vert_jump_r = e_tr_t - e_tr_b; // W (top) -> red/gray52 (bot)
            if (horiz_jump < 0.45f * cfg.min_kw_contrast) return -1e6f;
            if (l_bl <= l_tl + 5.0f || l_br >= l_tr - 5.0f) return -1e6f;
            return horiz_jump + 0.7f * std::max(0.0f, vert_jump_l) + 0.7f * std::max(0.0f, vert_jump_r);
        };

        const float cx0 = seed_pts[static_cast<size_t>(i)].x;
        const float cy0 = seed_pts[static_cast<size_t>(i)].y;
        const int n_grid = std::max(6, std::min(12, static_cast<int>(std::ceil(sr_mm / std::max(0.32f, 0.36f * sub_tile_mm)))));
        const float coarse_mm = sr_mm / static_cast<float>(n_grid);

        float best_score = -1e5f;
        float best_kw = 0.0f;
        float bx = cx0, by = cy0;

        for (int iv = -n_grid; iv <= n_grid; ++iv) {
            const float dv = static_cast<float>(iv) * coarse_mm;
            for (int iu = -n_grid; iu <= n_grid; ++iu) {
                const float du = static_cast<float>(iu) * coarse_mm;
                const float px = cx0 + du * eux + dv * evx;
                const float py = cy0 + du * euy + dv * evy;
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
        if (best_score < 0.0f) continue;

        // 2-iteration exact 1D seam-gradient sub-pixel refinement along local Jacobian tangents (eu, ev):
        // Eliminates any flat-plateau bias and locks onto the exact X-junction intersection to < 0.1 px
        // even under lens blur, lighting ramps, or 35-deg out-of-plane perspective tilt!
        float fx = bx, fy = by;
        const float eps_u = std::max(0.04f * sub_tile_mm, 1.0f / std::max(1.0f, su));
        const float eps_v = std::max(0.04f * sub_tile_mm, 1.0f / std::max(1.0f, sv));
        const float step_u = std::max(0.02f, 0.5f / std::max(1.0f, su));
        const float step_v = std::max(0.02f, 0.5f / std::max(1.0f, sv));

        for (int iter = 0; iter < 2; ++iter) {
            const float span_mm = (iter == 0)
                ? std::min(0.55f * sub_tile_mm, std::max(0.42f * sub_tile_mm, 1.05f * coarse_mm))
                : (0.16f * sub_tile_mm);

            // (a) Refine horizontal seam (v = 0) using signed central gradient across K->Gray (-0.5t) and W->Color (+0.5t)
            const int nv = std::max(5, static_cast<int>(std::ceil(span_mm / step_v)));
            std::vector<float> gv(static_cast<size_t>(2 * nv + 1), -1e6f);
            int best_iv = nv;
            float max_gv = -1e6f;
            for (int iv = -nv; iv <= nv; ++iv) {
                const float dv = static_cast<float>(iv) * step_v;
                const float px_c = fx + dv * evx;
                const float py_c = fy + dv * evy;
                if (px_c < margin_px || px_c > max_x || py_c < margin_px || py_c > max_y) continue;
                float sum_g = 0.0f;
                for (float um_f : {-0.58f, -0.45f}) {
                    const float ux_o = um_f * sub_tile_mm * eux;
                    const float uy_o = um_f * sub_tile_mm * euy;
                    const float l_bot = rgbLuma(sampleBilinearRGB(frame, px_c + ux_o + eps_v * evx, py_c + uy_o + eps_v * evy));
                    const float l_top = rgbLuma(sampleBilinearRGB(frame, px_c + ux_o - eps_v * evx, py_c + uy_o - eps_v * evy));
                    sum_g += (l_bot - l_top); // K (top) -> mid-gray (bot)
                }
                for (float um_f : {0.45f, 0.58f}) {
                    const float ux_o = um_f * sub_tile_mm * eux;
                    const float uy_o = um_f * sub_tile_mm * euy;
                    const float l_top = rgbLuma(sampleBilinearRGB(frame, px_c + ux_o - eps_v * evx, py_c + uy_o - eps_v * evy));
                    const float l_bot = rgbLuma(sampleBilinearRGB(frame, px_c + ux_o + eps_v * evx, py_c + uy_o + eps_v * evy));
                    sum_g += (l_top - l_bot); // W (top) -> red/gray52 (bot)
                }
                const int idx = iv + nv;
                gv[static_cast<size_t>(idx)] = sum_g;
                if (sum_g > max_gv) { max_gv = sum_g; best_iv = idx; }
            }
            if (max_gv > 0.0f) {
                float sub_v = 0.0f;
                if (best_iv > 0 && best_iv < 2 * nv) {
                    const float gm = gv[static_cast<size_t>(best_iv - 1)];
                    const float g0 = gv[static_cast<size_t>(best_iv)];
                    const float gp = gv[static_cast<size_t>(best_iv + 1)];
                    const float denom = 2.0f * (gm - 2.0f * g0 + gp);
                    if (gm > -1e5f && gp > -1e5f && std::abs(denom) > 1e-4f) {
                        sub_v = clampf((gm - gp) / denom, -0.5f, 0.5f);
                    }
                }
                const float dv_star = (static_cast<float>(best_iv - nv) + sub_v) * step_v;
                fx += dv_star * evx;
                fy += dv_star * evy;
            }

            // (b) Refine vertical seam (u = 0) across K->W symmetrically around v = -0.50*t (where 5-deg slant crosses u=0!)
            const int nu = std::max(5, static_cast<int>(std::ceil(span_mm / step_u)));
            std::vector<float> gu(static_cast<size_t>(2 * nu + 1), -1e6f);
            int best_iu = nu;
            float max_gu = -1e6f;
            for (int iu = -nu; iu <= nu; ++iu) {
                const float du = static_cast<float>(iu) * step_u;
                const float px_c = fx + du * eux;
                const float py_c = fy + du * euy;
                if (px_c < margin_px || px_c > max_x || py_c < margin_px || py_c > max_y) continue;
                float sum_g = 0.0f;
                for (float vm_f : {-0.62f, -0.50f, -0.38f}) {
                    const float vx_o = vm_f * sub_tile_mm * evx;
                    const float vy_o = vm_f * sub_tile_mm * evy;
                    const float l_r = rgbLuma(sampleBilinearRGB(frame, px_c + vx_o + eps_u * eux, py_c + vy_o + eps_u * euy));
                    const float l_l = rgbLuma(sampleBilinearRGB(frame, px_c + vx_o - eps_u * eux, py_c + vy_o - eps_u * euy));
                    sum_g += (l_r - l_l); // K (left) -> W (right)
                }
                const int idx = iu + nu;
                gu[static_cast<size_t>(idx)] = sum_g;
                if (sum_g > max_gu) { max_gu = sum_g; best_iu = idx; }
            }
            if (max_gu > 0.0f) {
                float sub_u = 0.0f;
                if (best_iu > 0 && best_iu < 2 * nu) {
                    const float gm = gu[static_cast<size_t>(best_iu - 1)];
                    const float g0 = gu[static_cast<size_t>(best_iu)];
                    const float gp = gu[static_cast<size_t>(best_iu + 1)];
                    const float denom = 2.0f * (gm - 2.0f * g0 + gp);
                    if (gm > -1e5f && gp > -1e5f && std::abs(denom) > 1e-4f) {
                        sub_u = clampf((gm - gp) / denom, -0.5f, 0.5f);
                    }
                }
                const float du_star = (static_cast<float>(best_iu - nu) + sub_u) * step_u;
                fx += du_star * eux;
                fy += du_star * euy;
            }
        }

        float final_kw = 0.0f;
        const float final_sc = scoreCorner(fx, fy, final_kw);
        if (final_sc > 0.0f && final_kw >= cfg.min_kw_contrast) {
            found_pts[static_cast<size_t>(i)] = {fx, fy};
            ++found_cnt;
        } else if (best_kw >= cfg.min_kw_contrast) {
            found_pts[static_cast<size_t>(i)] = {bx, by};
            ++found_cnt;
        }
    }

    if (out_found_cnt != nullptr) *out_found_cnt = found_cnt;
    if (found_cnt < 4) return false;

    // Verify refined quad is convex and perspective-plausible (rejects collapsed or self-intersecting matches)
    {
        const Point2f ring[4] = {found_pts[0], found_pts[1], found_pts[3], found_pts[2]}; // CW: TL, TR, BR, BL
        for (int k = 0; k < 4; ++k) {
            const Point2f a = ring[k];
            const Point2f b = ring[(k + 1) % 4];
            const Point2f c = ring[(k + 2) % 4];
            const float cross = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
            if (cross <= 1.0f) return false; // Must be strictly CW convex in image coords (+Y down)
        }
        const float l_top = std::hypot(found_pts[1].x - found_pts[0].x, found_pts[1].y - found_pts[0].y);
        const float l_bot = std::hypot(found_pts[3].x - found_pts[2].x, found_pts[3].y - found_pts[2].y);
        const float w_lft = std::hypot(found_pts[2].x - found_pts[0].x, found_pts[2].y - found_pts[0].y);
        const float w_rgt = std::hypot(found_pts[3].x - found_pts[1].x, found_pts[3].y - found_pts[1].y);
        const float len_l = 0.5f * (l_top + l_bot);
        const float len_w = 0.5f * (w_lft + w_rgt);
        const float target_aspect = cfg.rect_l_mm / std::max(1.0f, cfg.rect_w_mm);
        if (len_l < 20.0f || len_w < 12.0f) return false;
        const float obs_aspect = len_l / len_w;
        if (obs_aspect < 0.45f * target_aspect || obs_aspect > 2.20f * target_aspect) return false;
    }

    Homography3x3 H;
    if (!H.solveFrom4Points(metric_corners, found_pts)) return false;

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

    // Verify orientation signature: TL, TR, BL have positive crimson-red chroma (R - G >= 10 DN),
    // while BR is the achromatic Gray 52% orientation anchor (strictly less red than TL/TR/BL).
    std::array<float, 4> red_chroma;
    for (int i = 0; i < 4; ++i) {
        red_chroma[static_cast<size_t>(i)] = c_rgb[static_cast<size_t>(i)][0] - c_rgb[static_cast<size_t>(i)][1];
    }
    const float min_red_c = std::min({red_chroma[0], red_chroma[1], red_chroma[2]});
    if (min_red_c < 10.0f || red_chroma[3] > 0.62f * min_red_c) {
        return false;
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
        return false;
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

    // Estimate 3D out-of-plane camera tilt (deg) from the 2x2 center Jacobian singular values:
    // for ANY tilt axis (pitch, roll, or diagonal), sigma_min / sigma_max = cos(tilt_deg)!
    {
        const Point2f pu1 = H.map({1.0f, 0.0f});
        const Point2f pu0 = H.map({-1.0f, 0.0f});
        const Point2f pv1 = H.map({0.0f, 1.0f});
        const Point2f pv0 = H.map({0.0f, -1.0f});
        const float eux = 0.5f * (pu1.x - pu0.x), euy = 0.5f * (pu1.y - pu0.y);
        const float evx = 0.5f * (pv1.x - pv0.x), evy = 0.5f * (pv1.y - pv0.y);
        const float a = eux * eux + euy * euy;
        const float b = eux * evx + euy * evy;
        const float c = evx * evx + evy * evy;
        const float tr = a + c;
        const float disc = std::sqrt(std::max(0.0f, (a - c) * (a - c) + 4.0f * b * b));
        const float s_max = std::sqrt(std::max(1e-6f, 0.5f * (tr + disc)));
        const float s_min = std::sqrt(std::max(0.0f, 0.5f * (tr - disc)));
        const float cos_tilt = clampf(s_min / s_max, 0.0f, 1.0f);
        candidate.perspective_tilt_deg = std::acos(cos_tilt) * 57.29577951308232f;
    }

    candidate.fiducials_found = 4;
    candidate.flipped_180 = flipped_180;
    candidate.corners_img = found_pts;
    candidate.metric_to_img = H;
    const float w_mean_luma = 0.25f * w_sum;
    const float k_mean_luma = 0.25f * (rgbLuma(k_rgb[0]) + rgbLuma(k_rgb[1]) + rgbLuma(k_rgb[2]) + rgbLuma(k_rgb[3]));
    candidate.shading_asymmetry = (w_mean_luma > 1e-3f) ? ((w_max - w_min) / w_mean_luma) : 0.0f;
    candidate.black_asymmetry = k_max - k_min;

    // Stationary glare & inter-fiducial self-consistency checks:
    //   - Optical lock-blockers (clipping, uneven specular glare, severe washout) set `glare_warning = true`.
    //   - Office-printer swatch residuals (`FIDUCIAL_COLOR_SKEW`) set `consistency_ok = false` as advisory telemetry
    //     WITHOUT blocking handheld lock!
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

        candidate.w90_twist_frac = (w_mean_luma > 1.0f)
            ? (std::abs((wl_arr[0] + wl_arr[3]) - (wl_arr[1] + wl_arr[2])) / (2.0f * w_mean_luma))
            : 0.0f;
        candidate.k05_spread_frac = (w_mean_luma > 1.0f)
            ? ((k_max - k_min) / w_mean_luma)
            : 0.0f;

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
        } else if (candidate.dynamic_range_dn < cfg.min_dynamic_range_dn ||
                   candidate.w90_median_luma < cfg.min_w90_luma_dn) {
            candidate.glare_warning = true;
            candidate.consistency_ok = false;
            candidate.warning_code = "FIDUCIAL_LOW_CONTRAST";
            candidate.warning_message = "Too dark or hazy — move to brighter even light";
        } else if (!neutral_mono_ok ||
                   candidate.crf_loo_max_frac > cfg.max_crf_loo_frac ||
                   candidate.neutral_chroma_dev > cfg.max_neutral_chroma_dev ||
                   !crimson_order_ok ||
                   candidate.ccm_fit_rmse > cfg.max_ccm_fit_rmse) {
            // Advisory printer/swatch tolerance diagnostic — does NOT block handheld locking!
            candidate.consistency_ok = false;
            candidate.warning_code = "FIDUCIAL_COLOR_SKEW";
            candidate.warning_message = "Swatch calibration residual elevated (office print or slight shading)";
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

        const int bands[4][2] = {{2, 4}, {0, 6}, {0, 2}, {4, 6}};
        for (int bi = 0; bi < 4 && candidate.device_id.empty(); ++bi) {
            candidate.device_id = decodeCode128FromProfile(avgBand(bands[bi][0], bands[bi][1]));
        }
        const int single_order[5] = {3, 2, 4, 1, 5};
        for (int si = 0; si < 5 && candidate.device_id.empty(); ++si) {
            candidate.device_id = decodeCode128FromProfile(row_profs[static_cast<size_t>(single_order[si])]);
        }
    }

    out_model = std::move(candidate);
    return true;
}

} // namespace

SmartFiducialModel detectSmartFiducialFromSeed(const ImageView& frame,
                                               const std::array<Point2f, 4>& seed_corners,
                                               const SmartFiducialConfig& cfg,
                                               float search_frac) {
    SmartFiducialModel res;
    if (frame.data == nullptr || frame.width < 32 || frame.height < 32) return res;
    const float min_span_mm = std::min(cfg.rect_l_mm, cfg.rect_w_mm);
    const float sr_mm = clampf(search_frac * min_span_mm, 2.2f, 0.42f * min_span_mm);
    int found_cnt = 0;
    if (refineAndEvaluateFrom4Points(frame, seed_corners, cfg, sr_mm, false, res, &found_cnt)) {
        res.detected_upstream = true;
    } else {
        res.fiducials_found = found_cnt;
    }
    return res;
}

SmartFiducialModel detectSmartFiducialLabel(const ImageView& frame,
                                            const Pose2D& strip_pose,
                                            float px_per_mm,
                                            const SmartFiducialConfig& cfg) {
    SmartFiducialModel res;
    if (frame.data == nullptr || frame.width <= 0 || frame.height <= 0 || px_per_mm <= 2.0f) return res;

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
    const float max_safe_mm = 0.42f * std::min(cfg.rect_l_mm, cfg.rect_w_mm);
    const float sr_mm = (cfg.search_radius_mm > 0.1f)
        ? std::min(cfg.search_radius_mm, max_safe_mm)
        : std::min(std::max(3.0f, sub_tile_mm), max_safe_mm);

    for (int pass = 0; pass < 2; ++pass) {
        const float sign_dir = (pass == 0) ? 1.0f : -1.0f;
        std::array<Point2f, 4> seed_pts = {};
        for (int i = 0; i < 4; ++i) {
            const float mx = sign_dir * metric_corners[static_cast<size_t>(i)].x * px_per_mm;
            const float my = sign_dir * metric_corners[static_cast<size_t>(i)].y * px_per_mm;
            seed_pts[static_cast<size_t>(i)] = {
                strip_pose.cx + mx * ux + my * vx,
                strip_pose.cy + mx * uy + my * vy
            };
        }
        int found_cnt = 0;
        SmartFiducialModel cand;
        if (refineAndEvaluateFrom4Points(frame, seed_pts, cfg, sr_mm, (pass == 1), cand, &found_cnt)) {
            return cand;
        }
        if (found_cnt > res.fiducials_found) res.fiducials_found = found_cnt;
    }
    return res;
}

SmartFiducialModel detectSmartFiducialUpstream(const ImageView& frame,
                                               const SmartFiducialConfig& cfg,
                                               const std::array<Point2f, 4>* guide_corners_hint,
                                               float /*guide_square_px_hint*/) {
    SmartFiducialModel res;
    if (frame.data == nullptr || frame.width < 40 || frame.height < 40) return res;

    // 1. Build a fast ~400 px area-averaged luma + crimson-red chroma pyramid and 2D Integral Images.
    //    Area averaging kills single-pixel sensor noise & thin barcode aliasing; Integral Images evaluate
    //    exact 2x2 area-box X-junctions in O(1) across 4 scales covering ~4.5..30 px/mm!
    const int long_dim = std::max(frame.width, frame.height);
    const float ds_scale = (long_dim > 400) ? (400.0f / static_cast<float>(long_dim)) : 1.0f;
    const int dw = std::max(40, static_cast<int>(std::round(static_cast<float>(frame.width) * ds_scale)));
    const int dh = std::max(40, static_cast<int>(std::round(static_cast<float>(frame.height) * ds_scale)));
    const float sx_inv = static_cast<float>(frame.width) / static_cast<float>(dw);
    const float sy_inv = static_cast<float>(frame.height) / static_cast<float>(dh);

    const bool is_rgb = (frame.format == PixelFormat::RGBA8 || frame.format == PixelFormat::RGB8 ||
                         frame.format == PixelFormat::BGRA8);
    const int bpp = (frame.format == PixelFormat::RGB8) ? 3 : 4;
    const int r_idx = (frame.format == PixelFormat::BGRA8) ? 2 : 0;
    const int g_idx = 1;
    const int b_idx = (frame.format == PixelFormat::BGRA8) ? 0 : 2;

    const int ii_w = dw + 1;
    std::vector<double> ii_luma(static_cast<size_t>(ii_w * (dh + 1)), 0.0);
    std::vector<double> ii_rg(static_cast<size_t>(ii_w * (dh + 1)), 0.0);

    for (int y = 0; y < dh; ++y) {
        const float fy0 = (static_cast<float>(y) + 0.25f) * sy_inv;
        const float fy1 = (static_cast<float>(y) + 0.75f) * sy_inv;
        const int sy0 = std::min(frame.height - 1, static_cast<int>(fy0));
        const int sy1 = std::min(frame.height - 1, static_cast<int>(fy1));
        const uint8_t* row0 = frame.data + static_cast<size_t>(sy0) * static_cast<size_t>(frame.stride_bytes);
        const uint8_t* row1 = frame.data + static_cast<size_t>(sy1) * static_cast<size_t>(frame.stride_bytes);
        double row_sum_l = 0.0;
        double row_sum_r = 0.0;
        const size_t dst_row = static_cast<size_t>((y + 1) * ii_w);
        const size_t prv_row = static_cast<size_t>(y * ii_w);

        for (int x = 0; x < dw; ++x) {
            const int sx0 = std::min(frame.width - 1, static_cast<int>((static_cast<float>(x) + 0.25f) * sx_inv));
            const int sx1 = std::min(frame.width - 1, static_cast<int>((static_cast<float>(x) + 0.75f) * sx_inv));
            float luma = 0.0f;
            float rg = 0.0f;
            if (is_rgb) {
                const uint8_t* p00 = row0 + static_cast<size_t>(sx0) * static_cast<size_t>(bpp);
                const uint8_t* p10 = row0 + static_cast<size_t>(sx1) * static_cast<size_t>(bpp);
                const uint8_t* p01 = row1 + static_cast<size_t>(sx0) * static_cast<size_t>(bpp);
                const uint8_t* p11 = row1 + static_cast<size_t>(sx1) * static_cast<size_t>(bpp);
                const float r = 0.25f * static_cast<float>(p00[r_idx] + p10[r_idx] + p01[r_idx] + p11[r_idx]);
                const float g = 0.25f * static_cast<float>(p00[g_idx] + p10[g_idx] + p01[g_idx] + p11[g_idx]);
                const float b = 0.25f * static_cast<float>(p00[b_idx] + p10[b_idx] + p01[b_idx] + p11[b_idx]);
                luma = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                rg = std::max(0.0f, r - g);
            } else if (frame.format == PixelFormat::Gray8) {
                luma = 0.25f * static_cast<float>(row0[sx0] + row0[sx1] + row1[sx0] + row1[sx1]);
            } else {
                const float* f0 = reinterpret_cast<const float*>(row0);
                const float* f1 = reinterpret_cast<const float*>(row1);
                luma = 0.25f * (f0[sx0] + f0[sx1] + f1[sx0] + f1[sx1]);
            }
            row_sum_l += static_cast<double>(luma);
            row_sum_r += static_cast<double>(rg);
            ii_luma[dst_row + static_cast<size_t>(x + 1)] = ii_luma[prv_row + static_cast<size_t>(x + 1)] + row_sum_l;
            ii_rg[dst_row + static_cast<size_t>(x + 1)]   = ii_rg[prv_row + static_cast<size_t>(x + 1)] + row_sum_r;
        }
    }

    auto boxMean = [&](const std::vector<double>& ii, int x0, int y0, int x1, int y1) -> float {
        const double s = ii[static_cast<size_t>(y1 * ii_w + x1)]
                       - ii[static_cast<size_t>(y0 * ii_w + x1)]
                       - ii[static_cast<size_t>(y1 * ii_w + x0)]
                       + ii[static_cast<size_t>(y0 * ii_w + x0)];
        return static_cast<float>(s / static_cast<double>((x1 - x0) * (y1 - y0)));
    };

    // 2. O(1) Multi-Scale Handed 2x2 Area-Box X-Junction Detector:
    //    In ALL 2D rotations and ALL 3D perspective tilts (no mirror flip), our 2x2 SmartFiducial has
    //    an exact clockwise cyclic luma topology: K05 (argmin) -> W90 (argmax) -> Red/Gray52 -> MidGray!
    //    This single invariant rejects straight edges, L-corners, checkerboards, reverse-handed borders,
    //    text, and barcodes while simultaneously measuring the exact K->W dipole direction & crimson-red chroma!
    struct CornerHit {
        float sc = 0.0f;
        float red = 0.0f;
        float ux = 1.0f;
        float uy = 0.0f;
        int best_b = 4;
    };

    const float coarse_kw_min = 0.80f * cfg.min_kw_contrast;
    static constexpr float kAxisDir[4][2] = {{1.0f, 0.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f}, {0.0f, -1.0f}};
    static constexpr float kCardDir[4][2] = {
        { 0.70710678f,  0.70710678f},
        {-0.70710678f,  0.70710678f},
        {-0.70710678f, -0.70710678f},
        { 0.70710678f, -0.70710678f}
    };
    static constexpr int kBoxScales[4] = {3, 5, 8, 13};

    auto evalAreaCorner = [&](int x, int y) -> CornerHit {
        CornerHit best;
        for (int b : kBoxScales) {
            const int g = (b >= 6) ? 1 : 0;
            const int span_a = g + b;
            // (a) Axis-aligned 2x2 quadrants: UL(0), UR(1), LR(2), LL(3)
            if (x >= span_a && y >= span_a && x + span_a <= dw && y + span_a <= dh) {
                const int bx0[4] = {x - g - b, x + g,     x + g,     x - g - b};
                const int by0[4] = {y - g - b, y - g - b, y + g,     y + g    };
                float q[4];
                for (int k = 0; k < 4; ++k) {
                    q[k] = boxMean(ii_luma, bx0[k], by0[k], bx0[k] + b, by0[k] + b);
                }
                int i_min = 0, i_max = 0;
                for (int k = 1; k < 4; ++k) {
                    if (q[k] < q[i_min]) i_min = k;
                    if (q[k] > q[i_max]) i_max = k;
                }
                if (i_max == ((i_min + 1) & 3)) {
                    const float jump_kw = q[i_max] - q[i_min];
                    if (jump_kw >= coarse_kw_min) {
                        const int i_c = (i_min + 2) & 3;
                        const int i_g = (i_min + 3) & 3;
                        const float jump_wc = q[i_max] - q[i_c];
                        const float jump_kg = q[i_g] - q[i_min];
                        const float min_v = std::min(jump_wc, jump_kg);
                        if (min_v >= 7.0f) {
                            const float r_c = boxMean(ii_rg, bx0[i_c], by0[i_c], bx0[i_c] + b, by0[i_c] + b);
                            const float r_w = boxMean(ii_rg, bx0[i_max], by0[i_max], bx0[i_max] + b, by0[i_max] + b);
                            const float r_g = boxMean(ii_rg, bx0[i_g], by0[i_g], bx0[i_g] + b, by0[i_g] + b);
                            const float red_ex = std::max(0.0f, r_c - 0.5f * (r_w + r_g));
                            const float sc = min_v * std::sqrt(jump_kw) * (1.0f + 0.018f * clampf(red_ex, 0.0f, 90.0f));
                            if (sc > best.sc) {
                                best.sc = sc;
                                best.red = red_ex;
                                best.ux = kAxisDir[i_min][0];
                                best.uy = kAxisDir[i_min][1];
                                best.best_b = b;
                            }
                        }
                    }
                }
            }

            // (b) 45-deg rotated cardinal quadrants: N(0), E(1), S(2), W(3)
            const int hb = std::max(2, (b * 3) / 4);
            const int hlo = hb / 2;
            const int hhi = hb - hlo;
            const int off = std::max(hhi + 1, b);
            if (x >= off + hlo && y >= off + hlo && x + off + hhi <= dw && y + off + hhi <= dh) {
                const int cx0[4] = {x - hlo,       x + off - hlo, x - hlo,       x - off - hlo};
                const int cy0[4] = {y - off - hlo, y - hlo,       y + off - hlo, y - hlo      };
                float q[4];
                for (int k = 0; k < 4; ++k) {
                    q[k] = boxMean(ii_luma, cx0[k], cy0[k], cx0[k] + hb, cy0[k] + hb);
                }
                int i_min = 0, i_max = 0;
                for (int k = 1; k < 4; ++k) {
                    if (q[k] < q[i_min]) i_min = k;
                    if (q[k] > q[i_max]) i_max = k;
                }
                if (i_max == ((i_min + 1) & 3)) {
                    const float jump_kw = q[i_max] - q[i_min];
                    if (jump_kw >= coarse_kw_min) {
                        const int i_c = (i_min + 2) & 3;
                        const int i_g = (i_min + 3) & 3;
                        const float jump_wc = q[i_max] - q[i_c];
                        const float jump_kg = q[i_g] - q[i_min];
                        const float min_v = std::min(jump_wc, jump_kg);
                        if (min_v >= 7.0f) {
                            const float r_c = boxMean(ii_rg, cx0[i_c], cy0[i_c], cx0[i_c] + hb, cy0[i_c] + hb);
                            const float r_w = boxMean(ii_rg, cx0[i_max], cy0[i_max], cx0[i_max] + hb, cy0[i_max] + hb);
                            const float r_g = boxMean(ii_rg, cx0[i_g], cy0[i_g], cx0[i_g] + hb, cy0[i_g] + hb);
                            const float red_ex = std::max(0.0f, r_c - 0.5f * (r_w + r_g));
                            const float sc = min_v * std::sqrt(jump_kw) * (1.0f + 0.018f * clampf(red_ex, 0.0f, 90.0f));
                            if (sc > best.sc) {
                                best.sc = sc;
                                best.red = red_ex;
                                best.ux = kCardDir[i_min][0];
                                best.uy = kCardDir[i_min][1];
                                best.best_b = b;
                            }
                        }
                    }
                }
            }
        }
        return best;
    };

    struct CandPt {
        float x;
        float y;
        float sc;
        float red;
        float ux;
        float uy;
        int best_b;
    };
    std::vector<CandPt> all_pts;
    all_pts.reserve(512);
    for (int y = 4; y < dh - 4; y += 2) {
        for (int x = 4; x < dw - 4; x += 2) {
            const CornerHit h = evalAreaCorner(x, y);
            if (h.sc > 65.0f) {
                all_pts.push_back({static_cast<float>(x), static_cast<float>(y), h.sc, h.red, h.ux, h.uy, h.best_b});
            }
        }
    }
    std::sort(all_pts.begin(), all_pts.end(), [](const CandPt& a, const CandPt& b) { return a.sc > b.sc; });

    // Extract top 56 non-max-suppressed peaks, polishing each stride-2 peak to 1-ds-px accuracy
    std::vector<CandPt> peaks;
    peaks.reserve(56);
    const float nms_r2 = 5.5f * 5.5f;
    for (const auto& c : all_pts) {
        bool near = false;
        for (const auto& p : peaks) {
            const float dx = c.x - p.x, dy = c.y - p.y;
            if (dx * dx + dy * dy < nms_r2) { near = true; break; }
        }
        if (!near) {
            int bx = static_cast<int>(c.x);
            int by = static_cast<int>(c.y);
            CornerHit bh = {c.sc, c.red, c.ux, c.uy, c.best_b};
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = bx + dx;
                    const int ny = by + dy;
                    if (nx < 4 || ny < 4 || nx >= dw - 4 || ny >= dh - 4) continue;
                    const CornerHit nh = evalAreaCorner(nx, ny);
                    if (nh.sc > bh.sc) { bh = nh; bx = nx; by = ny; }
                }
            }
            peaks.push_back({static_cast<float>(bx), static_cast<float>(by), bh.sc, bh.red, bh.ux, bh.uy, bh.best_b});
            if (peaks.size() >= 56) break;
        }
    }
    if (peaks.size() < 3) return res;

    // 3. Perspective-Safe Quad Completion + 3-Corner Parallelogram Rescue!
    //    Accepts strong out-of-plane camera tilt (up to ~35 deg shear & foreshortening), enforces
    //    K->W dipole orientation consistency across all corners, boosts the 3-Red triad signature,
    //    and rescues the 4th corner (e.g. weaker all-gray BR) from 3 matched corners!
    const float target_aspect = cfg.rect_l_mm / std::max(1.0f, cfg.rect_w_mm);
    const float exp_ratio = std::max(target_aspect, 1.0f / std::max(0.1f, target_aspect));
    const float sub_tile_mm = cfg.subTileMm();

    float pref_cx = 0.5f * static_cast<float>(dw);
    float pref_cy = 0.5f * static_cast<float>(dh);
    if (guide_corners_hint != nullptr) {
        pref_cx = 0.0f;
        pref_cy = 0.0f;
        for (int i = 0; i < 4; ++i) {
            pref_cx += 0.25f * (*guide_corners_hint)[static_cast<size_t>(i)].x * ds_scale;
            pref_cy += 0.25f * (*guide_corners_hint)[static_cast<size_t>(i)].y * ds_scale;
        }
    }
    const float ds_norm = std::max(1.0f, 0.5f * static_cast<float>(std::min(dw, dh)));

    struct QuadCand {
        std::array<Point2f, 4> pts;
        float score;
        float qcx;
        float qcy;
        float area;
        bool rescued_4th;
    };
    std::vector<QuadCand> quads;
    quads.reserve(256);

    const size_t K = peaks.size();
    for (size_t i = 0; i < K; ++i) {
        for (size_t j = 0; j < K; ++j) {
            if (j == i) continue;
            const float dot_ij = peaks[i].ux * peaks[j].ux + peaks[i].uy * peaks[j].uy;
            if (dot_ij < 0.20f) continue;
            const float vx1 = peaks[j].x - peaks[i].x;
            const float vy1 = peaks[j].y - peaks[i].y;
            const float l1 = std::hypot(vx1, vy1);
            if (l1 < 11.0f) continue;

            for (size_t k = j + 1; k < K; ++k) {
                if (k == i) continue;
                const float dot_ik = peaks[i].ux * peaks[k].ux + peaks[i].uy * peaks[k].uy;
                if (dot_ik < 0.20f) continue;
                const float vx2 = peaks[k].x - peaks[i].x;
                const float vy2 = peaks[k].y - peaks[i].y;
                const float l2 = std::hypot(vx2, vy2);
                if (l2 < 11.0f) continue;

                // Perspective-safe adjacent angle (90 +/- 35 deg) & foreshortened aspect ratio
                const float cos_t = std::abs(vx1 * vx2 + vy1 * vy2) / (l1 * l2);
                if (cos_t > 0.58f) continue;
                const float ratio = std::max(l1, l2) / std::min(l1, l2);
                if (ratio < 0.50f * exp_ratio || ratio > 1.95f * exp_ratio) continue;
                const float min_side = std::min(l1, l2);
                const float min_b = static_cast<float>(std::min({peaks[i].best_b, peaks[j].best_b, peaks[k].best_b}));
                if (min_side < 1.8f * min_b) continue;

                // Parallelogram prediction for 4th corner
                const float ex = peaks[j].x + peaks[k].x - peaks[i].x;
                const float ey = peaks[j].y + peaks[k].y - peaks[i].y;
                const float tol = std::max(7.0f, 0.36f * min_side);

                int best_m = -1;
                float best_d = tol;
                for (size_t m = 0; m < K; ++m) {
                    if (m == i || m == j || m == k) continue;
                    const float dot_im = peaks[i].ux * peaks[m].ux + peaks[i].uy * peaks[m].uy;
                    if (dot_im < 0.20f) continue;
                    const float dm = std::hypot(peaks[m].x - ex, peaks[m].y - ey);
                    if (dm < best_d) { best_d = dm; best_m = static_cast<int>(m); }
                }

                const int red_ijk = (peaks[i].red >= 10.0f ? 1 : 0) +
                                    (peaks[j].red >= 10.0f ? 1 : 0) +
                                    (peaks[k].red >= 10.0f ? 1 : 0);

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
                    const float cd = std::hypot(qcx - pref_cx, qcy - pref_cy) / ds_norm;
                    const float center_w = 1.0f / (1.0f + 0.55f * cd * cd);
                    const int red_all = red_ijk + (peaks[m].red >= 10.0f ? 1 : 0);
                    const float red_bonus = (red_all >= 3) ? 1.55f : ((red_all == 2) ? 1.20f : 0.85f);
                    const float dip_w = 0.5f + 0.5f * std::min({dot_ij, dot_ik,
                        peaks[i].ux * peaks[m].ux + peaks[i].uy * peaks[m].uy});
                    const float para_pen = 1.0f + 3.5f * (best_d / std::max(1.0f, min_side));
                    const float qsc = center_w * red_bonus * dip_w *
                                      (peaks[i].sc + peaks[j].sc + peaks[k].sc + peaks[m].sc) /
                                      ((1.0f + 0.35f * cos_t) * para_pen);
                    quads.push_back({qpts, qsc, qcx, qcy, l1 * l2, false});
                }
                // 3-Corner Rescue: synthesize parallelogram-predicted 4th corner whenever no close peak matched
                // (or best_m was far away -> e.g. adjacent digit/scorecard distracted best_m from weaker gray BR!).
                if ((best_m < 0 || best_d > 0.14f * min_side) && red_ijk >= 2 &&
                    ex >= 4.0f && ex <= static_cast<float>(dw - 5) &&
                    ey >= 4.0f && ey <= static_cast<float>(dh - 5)) {
                    std::array<Point2f, 4> qpts = {{
                        {(peaks[i].x + 0.5f) * sx_inv, (peaks[i].y + 0.5f) * sy_inv},
                        {(peaks[j].x + 0.5f) * sx_inv, (peaks[j].y + 0.5f) * sy_inv},
                        {(peaks[k].x + 0.5f) * sx_inv, (peaks[k].y + 0.5f) * sy_inv},
                        {(ex + 0.5f) * sx_inv,         (ey + 0.5f) * sy_inv}
                    }};
                    const float qcx = 0.25f * (peaks[i].x + peaks[j].x + peaks[k].x + ex);
                    const float qcy = 0.25f * (peaks[i].y + peaks[j].y + peaks[k].y + ey);
                    const float cd = std::hypot(qcx - pref_cx, qcy - pref_cy) / ds_norm;
                    const float center_w = 1.0f / (1.0f + 0.55f * cd * cd);
                    const float red_bonus = (red_ijk == 3) ? 1.50f : 1.15f;
                    const float dip_w = 0.5f + 0.5f * std::min(dot_ij, dot_ik);
                    const float qsc = 0.82f * center_w * red_bonus * dip_w *
                                      (peaks[i].sc + peaks[j].sc + peaks[k].sc) * (4.0f / 3.0f) /
                                      (1.0f + 0.35f * cos_t);
                    quads.push_back({qpts, qsc, qcx, qcy, l1 * l2, true});
                }
            }
        }
    }

    if (quads.empty()) return res;
    std::sort(quads.begin(), quads.end(), [](const QuadCand& a, const QuadCand& b) { return a.score > b.score; });

    // Deduplicate ONLY genuinely identical 4-corner quads (all 4 CW-ordered corners within ~4 ds_px!)
    // so a slightly distracted 4th corner (e.g. adjacent printed digit) can NEVER delete the true 4-corner quad!
    auto sortQuadCW = [](std::array<Point2f, 4>& pts) {
        float mcx = 0.0f, mcy = 0.0f;
        for (const auto& p : pts) { mcx += 0.25f * p.x; mcy += 0.25f * p.y; }
        std::sort(pts.begin(), pts.end(), [&](Point2f a, Point2f b) {
            return std::atan2(a.y - mcy, a.x - mcx) < std::atan2(b.y - mcy, b.x - mcx);
        });
    };
    const float dup_thresh_px = 4.0f * std::max(sx_inv, sy_inv);
    std::vector<QuadCand> unique_quads;
    unique_quads.reserve(32);
    for (auto q : quads) {
        sortQuadCW(q.pts);
        bool dup = false;
        for (const auto& u : unique_quads) {
            // Check all 4 cyclic rotations of CW corners for exact 4-corner coincidence
            for (int rot = 0; rot < 4; ++rot) {
                float max_d = 0.0f;
                for (int c = 0; c < 4; ++c) {
                    const auto& pa = q.pts[static_cast<size_t>(c)];
                    const auto& pb = u.pts[static_cast<size_t>((c + rot) & 3)];
                    max_d = std::max(max_d, std::hypot(pa.x - pb.x, pa.y - pb.y));
                }
                if (max_d < dup_thresh_px) { dup = true; break; }
            }
            if (dup) break;
        }
        if (!dup) {
            unique_quads.push_back(q);
            if (unique_quads.size() >= 32) break;
        }
    }

    // 4. Perspective-Exact Full-Resolution Evaluation across all 4 cyclic corner shifts:
    //    Immediately return any clean, radiometrically self-consistent 4-corner lock!
    //    If a candidate triggers glare/skew warnings (e.g. a false 4th corner on a printed digit or scorecard),
    //    record it as fallback and keep checking remaining candidates for a clean true fiducial quad!
    SmartFiducialModel best_cand;
    float best_cost = 1e9f;

    for (const auto& qc : unique_quads) {
        const auto& raw_pts = qc.pts; // Already sorted CW!
        const float refine_r_mm = qc.rescued_4th
            ? std::max(2.6f, 1.10f * sub_tile_mm)
            : std::max(2.0f, 0.78f * sub_tile_mm);

        for (int shift = 0; shift < 4; ++shift) {
            const Point2f p_tl = raw_pts[static_cast<size_t>(shift)];
            const Point2f p_tr = raw_pts[static_cast<size_t>((shift + 1) % 4)];
            const Point2f p_br = raw_pts[static_cast<size_t>((shift + 2) % 4)];
            const Point2f p_bl = raw_pts[static_cast<size_t>((shift + 3) % 4)];

            const float len_l = 0.5f * (std::hypot(p_tr.x - p_tl.x, p_tr.y - p_tl.y) +
                                        std::hypot(p_br.x - p_bl.x, p_br.y - p_bl.y));
            const float len_w = 0.5f * (std::hypot(p_bl.x - p_tl.x, p_bl.y - p_tl.y) +
                                        std::hypot(p_br.x - p_tr.x, p_br.y - p_tr.y));
            if (len_l < 20.0f || len_w < 12.0f) continue;
            const float obs_aspect = len_l / len_w;
            if (obs_aspect < 0.48f * target_aspect || obs_aspect > 2.10f * target_aspect) continue;

            std::array<Point2f, 4> assigned = {p_tl, p_tr, p_bl, p_br};
            int found_cnt = 0;
            SmartFiducialModel cand;
            if (refineAndEvaluateFrom4Points(frame, assigned, cfg, refine_r_mm, false, cand, &found_cnt)) {
                cand.detected_upstream = true;
                // Clean, radiometrically consistent 4-corner fiducial lock -> immediate return!
                if (!cand.glare_warning &&
                    cand.w90_twist_frac < 0.06f &&
                    cand.k05_spread_frac < 0.07f &&
                    cand.shading_asymmetry < 0.28f) {
                    return cand;
                }
                const float cost = (cand.glare_warning ? 10.0f : 0.0f) +
                                   4.0f * cand.w90_twist_frac +
                                   4.0f * cand.k05_spread_frac +
                                   2.0f * cand.shading_asymmetry +
                                   2.0f * cand.crf_loo_max_frac +
                                   0.015f * cand.perspective_tilt_deg;
                if (cost < best_cost) {
                    best_cost = cost;
                    best_cand = std::move(cand);
                }
            }
            if (found_cnt > res.fiducials_found) res.fiducials_found = found_cnt;
        }
    }

    if (best_cand.valid) return best_cand;
    return res;
}

} // namespace tools
} // namespace fia
