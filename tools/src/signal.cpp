#include "fia/tools/signal.hpp"
#include "fia/tools/param_checks_autogen.hpp"
#include "fia/tools/color.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fia {
namespace tools {

namespace {

inline float computeQuantileInPlace(std::vector<float>& buf, float q) {
    if (buf.empty()) return 0.0f;
    if (buf.size() == 1) return buf[0];
    if (q <= 0.0f) return *std::min_element(buf.begin(), buf.end());
    if (q >= 1.0f) return *std::max_element(buf.begin(), buf.end());

    const double pos = static_cast<double>(q) * static_cast<double>(buf.size() - 1);
    const size_t lo = static_cast<size_t>(std::floor(pos));
    const size_t hi = static_cast<size_t>(std::ceil(pos));
    std::nth_element(buf.begin(), buf.begin() + static_cast<ptrdiff_t>(lo), buf.end());
    const float v_lo = buf[lo];
    if (hi == lo) return v_lo;
    // After nth_element(lo), the minimum of [lo+1, end) is the exact order statistic at hi = lo + 1
    const float v_hi = *std::min_element(buf.begin() + static_cast<ptrdiff_t>(lo + 1), buf.end());
    const float frac = static_cast<float>(pos - static_cast<double>(lo));
    return v_lo + frac * (v_hi - v_lo);
}

inline float aggregateBuffer(std::vector<float>& buf, ProfileAgg agg, float q) {
    if (buf.empty()) return 0.0f;
    if (agg == ProfileAgg::Mean) {
        double sum = 0.0;
        for (float v : buf) sum += static_cast<double>(v);
        return static_cast<float>(sum / static_cast<double>(buf.size()));
    }
    return computeQuantileInPlace(buf, q);
}

} // namespace

LineProfileResult extractLineProfile(const ImageF32& img,
                                     Point2f p1,
                                     Point2f p2,
                                     float band_width,
                                     ProfileAgg agg,
                                     float quantile,
                                     int num_samples) {
    LineProfileResult res;
    if (img.empty() || !validate_extractLineProfile(band_width, quantile, num_samples)) return res;

    const float dx = p2.x - p1.x;
    const float dy = p2.y - p1.y;
    const float seg_len = std::sqrt(dx * dx + dy * dy);
    const int n = num_samples > 0 ? num_samples : std::max(1, static_cast<int>(seg_len) + 1);

    res.x.resize(static_cast<size_t>(n));
    res.y.resize(static_cast<size_t>(n));
    res.signal.resize(static_cast<size_t>(n));

    const float half_band = band_width > 1.0f ? (0.5f * band_width) : 0.0f;

    // Fast path: axis-aligned horizontal scan (p1.y == p2.y and p1.x <= p2.x, unit step)
    const bool is_horizontal = (std::abs(dy) < 1e-4f) && (seg_len > 0.0f);
    if (is_horizontal &&
        std::abs(p1.y - std::round(p1.y)) < 1e-4f &&
        num_samples == 0 &&
        std::abs(p1.x - std::round(p1.x)) < 1e-4f &&
        std::abs(p2.x - std::round(p2.x)) < 1e-4f &&
        p2.x >= p1.x) {
        const int y_center = static_cast<int>(std::round(p1.y));
        const int y_lo = std::max(0, static_cast<int>(std::ceil(static_cast<float>(y_center) - half_band)));
        const int y_hi = std::min(img.height - 1, static_cast<int>(std::floor(static_cast<float>(y_center) + half_band)));
        const int x_start = std::max(0, static_cast<int>(std::round(p1.x)));
        const int x_end = std::min(img.width - 1, static_cast<int>(std::round(p2.x)));
        const int out_len = std::max(0, x_end - x_start + 1);
        res.x.resize(static_cast<size_t>(out_len));
        res.y.resize(static_cast<size_t>(out_len));
        res.signal.resize(static_cast<size_t>(out_len));
        res.band_samples = std::max(0, y_hi - y_lo + 1);

        if (res.band_samples <= 0) return res;

        std::vector<float> col_buf;
        col_buf.reserve(static_cast<size_t>(res.band_samples));
        for (int i = 0; i < out_len; ++i) {
            const int col = x_start + i;
            res.x[static_cast<size_t>(i)] = static_cast<float>(col);
            res.y[static_cast<size_t>(i)] = static_cast<float>(y_center);
            if (agg == ProfileAgg::Mean) {
                double sum = 0.0;
                for (int r = y_lo; r <= y_hi; ++r) {
                    sum += static_cast<double>(img.at(col, r));
                }
                res.signal[static_cast<size_t>(i)] = static_cast<float>(sum / static_cast<double>(res.band_samples));
            } else {
                col_buf.clear();
                for (int r = y_lo; r <= y_hi; ++r) {
                    col_buf.push_back(img.at(col, r));
                }
                res.signal[static_cast<size_t>(i)] = computeQuantileInPlace(col_buf, quantile);
            }
        }
        return res;
    }

    // General path: arbitrary angle with exact bilinear perpendicular sampling
    float nx = 0.0f, ny = 1.0f;
    if (seg_len > 1e-6f) {
        nx = -dy / seg_len;
        ny = dx / seg_len;
    }

    std::vector<float> perp_offsets;
    if (half_band >= 1.0f) {
        const int steps = static_cast<int>(std::floor(half_band));
        perp_offsets.reserve(static_cast<size_t>(2 * steps + 1));
        for (int s = -steps; s <= steps; ++s) {
            perp_offsets.push_back(static_cast<float>(s));
        }
    } else {
        perp_offsets.push_back(0.0f);
    }
    res.band_samples = static_cast<int>(perp_offsets.size());

    std::vector<float> buf;
    buf.reserve(perp_offsets.size());

    for (int i = 0; i < n; ++i) {
        const float t = (n > 1) ? (static_cast<float>(i) / static_cast<float>(n - 1)) : 0.0f;
        const float cx = p1.x + t * dx;
        const float cy = p1.y + t * dy;
        res.x[static_cast<size_t>(i)] = cx;
        res.y[static_cast<size_t>(i)] = cy;

        buf.clear();
        for (float off : perp_offsets) {
            buf.push_back(sampleBilinear(img, cx + off * nx, cy + off * ny, true));
        }
        res.signal[static_cast<size_t>(i)] = aggregateBuffer(buf, agg, quantile);
    }
    return res;
}

std::vector<float> adjustIntensity(const std::vector<float>& x,
                                   float old_min, float old_max,
                                   float new_min, float new_max,
                                   bool clip) {
    std::vector<float> out(x.size());
    const float denom = old_max - old_min;
    const float ratio = std::abs(denom) > 1e-12f ? ((new_max - new_min) / denom) : 0.0f;
    const float offset = new_min - ratio * old_min;
    const float lo = std::min(new_min, new_max);
    const float hi = std::max(new_min, new_max);

    for (size_t i = 0; i < x.size(); ++i) {
        float v = x[i] * ratio + offset;
        if (clip) {
            if (v < lo) v = lo;
            if (v > hi) v = hi;
        }
        out[i] = v;
    }
    return out;
}

std::vector<float> adjustIntensity(const std::vector<float>& x,
                                   const std::vector<float>& old_min_vec,
                                   float old_max,
                                   float new_min, float new_max,
                                   bool clip) {
    const size_t n = std::min(x.size(), old_min_vec.size());
    std::vector<float> out(n);
    const float lo = std::min(new_min, new_max);
    const float hi = std::max(new_min, new_max);

    for (size_t i = 0; i < n; ++i) {
        const float denom = old_max - old_min_vec[i];
        const float ratio = std::abs(denom) > 1e-12f ? ((new_max - new_min) / denom) : 0.0f;
        float v = (x[i] - old_min_vec[i]) * ratio + new_min;
        if (clip) {
            if (v < lo) v = lo;
            if (v > hi) v = hi;
        }
        out[i] = v;
    }
    return out;
}

std::vector<float> rollGaussian1D(const std::vector<float>& x, float w) {
    if (x.empty() || w <= 0.0f) return x;
    const int n = static_cast<int>(x.size());
    const int pad = 5 * static_cast<int>(std::round(w));
    if (pad <= 0) return x;

    const double sigma = 0.5 * static_cast<double>(w);
    const int klen = 2 * pad + 1;
    std::vector<double> kernel(static_cast<size_t>(klen));
    double ksum = 0.0;
    for (int i = -pad; i <= pad; ++i) {
        const double z = static_cast<double>(i) / sigma;
        const double g = std::exp(-0.5 * z * z);
        kernel[static_cast<size_t>(i + pad)] = g;
        ksum += g;
    }
    for (double& g : kernel) g /= ksum;

    std::vector<float> out(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        double acc = 0.0;
        for (int k = -pad; k <= pad; ++k) {
            int idx = i + k;
            if (idx < 0) idx = 0;
            else if (idx >= n) idx = n - 1;
            acc += static_cast<double>(x[static_cast<size_t>(idx)]) * kernel[static_cast<size_t>(k + pad)];
        }
        out[static_cast<size_t>(i)] = static_cast<float>(acc);
    }
    return out;
}

std::vector<float> rollingMedian1D(const std::vector<float>& x, int window_size) {
    const int n = static_cast<int>(x.size());
    if (n == 0 || window_size <= 1) return x;
    if (window_size > n) window_size = n;

    const int valid_count = n - window_size + 1;
    std::vector<float> core(static_cast<size_t>(valid_count));
    std::vector<float> win(static_cast<size_t>(window_size));

    for (int i = 0; i < valid_count; ++i) {
        std::copy(x.begin() + i, x.begin() + i + window_size, win.begin());
        const size_t mid = static_cast<size_t>(window_size / 2);
        std::nth_element(win.begin(), win.begin() + static_cast<ptrdiff_t>(mid), win.end());
        if (window_size % 2 == 1) {
            core[static_cast<size_t>(i)] = win[mid];
        } else {
            const float hi_mid = win[mid];
            const float lo_mid = *std::max_element(win.begin(), win.begin() + static_cast<ptrdiff_t>(mid));
            core[static_cast<size_t>(i)] = 0.5f * (lo_mid + hi_mid);
        }
    }

    // Center-aligned edge padding matching jbase.rollingMedian(pos='center', pad_first_last=True)
    const int pad_left = (window_size / 2) - (1 - (window_size % 2));
    const int pad_right = window_size / 2;
    std::vector<float> out(static_cast<size_t>(n));
    for (int i = 0; i < pad_left; ++i) out[static_cast<size_t>(i)] = core.front();
    for (int i = 0; i < valid_count; ++i) out[static_cast<size_t>(pad_left + i)] = core[static_cast<size_t>(i)];
    for (int i = 0; i < pad_right; ++i) out[static_cast<size_t>(pad_left + valid_count + i)] = core.back();
    return out;
}

std::vector<float> suppressNoise(const std::vector<float>& x,
                                 int median_window,
                                 float noise_level,
                                 float suppression_factor) {
    if (x.empty()) return {};
    const double nl = noise_level > 1e-9f ? static_cast<double>(noise_level) : 1.0;
    const double sf = static_cast<double>(suppression_factor);

    std::vector<float> tmp(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        const double v = static_cast<double>(x[i]);
        const double ratio = v / nl;
        const double expo_raw = (1.0 - (sf - 1.0)) + (2.0 * (sf - 1.0)) / (1.0 + ratio * ratio);
        const double expo = expo_raw > 1.0 ? expo_raw : 1.0;
        const double sgn = (v > 0.0) ? 1.0 : ((v < 0.0) ? -1.0 : 0.0);
        tmp[i] = static_cast<float>(sgn * std::pow(std::abs(ratio), expo));
    }

    if (median_window > 1) {
        tmp = rollingMedian1D(tmp, median_window);
    }
    for (float& v : tmp) v = static_cast<float>(static_cast<double>(v) * nl);
    return tmp;
}

std::vector<float> suppressNoise2(const std::vector<float>& x,
                                  int median_window,
                                  float noise_level,
                                  float suppression_factor) {
    if (x.empty()) return {};
    const double nl = noise_level > 1e-9f ? static_cast<double>(noise_level) : 1.0;
    const double sf = static_cast<double>(suppression_factor);

    std::vector<float> tmp(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        const double v = static_cast<double>(x[i]);
        const double abs_ratio = std::abs(v / nl);
        const double expo_raw = 1.0 + (sf - 1.0) * (1.0 - abs_ratio);
        const double expo = expo_raw > 1.0 ? expo_raw : 1.0;
        const double sgn = (v > 0.0) ? 1.0 : ((v < 0.0) ? -1.0 : 0.0);
        tmp[i] = static_cast<float>(sgn * std::pow(abs_ratio, expo));
    }

    if (median_window > 1) {
        tmp = rollingMedian1D(tmp, median_window);
    }
    for (float& v : tmp) v = static_cast<float>(static_cast<double>(v) * nl);
    return tmp;
}

namespace {

// Solve SPD pentadiagonal linear system Z * z = rhs in O(N) via LDL^T factorization.
// Z has main diagonal `diag0`, 1st sub/super-diagonal `diag1` (len N-1), 2nd `diag2` (len N-2).
void solvePentadiagonalSPD(const std::vector<double>& diag0,
                           const std::vector<double>& diag1,
                           const std::vector<double>& diag2,
                           const std::vector<double>& rhs,
                           std::vector<double>& d_buf,
                           std::vector<double>& l1_buf,
                           std::vector<double>& l2_buf,
                           std::vector<double>& y_buf,
                           std::vector<double>& z_out) {
    const size_t n = diag0.size();
    if (n == 0) return;

    // 1. LDL^T Factorization
    for (size_t i = 0; i < n; ++i) {
        double d = diag0[i];
        if (i >= 1) d -= l1_buf[i - 1] * l1_buf[i - 1] * d_buf[i - 1];
        if (i >= 2) d -= l2_buf[i - 2] * l2_buf[i - 2] * d_buf[i - 2];
        if (d < 1e-18) d = 1e-18;
        d_buf[i] = d;

        if (i + 1 < n) {
            double b = diag1[i];
            if (i >= 1) b -= l2_buf[i - 1] * l1_buf[i - 1] * d_buf[i - 1];
            l1_buf[i] = b / d;
        }
        if (i + 2 < n) {
            l2_buf[i] = diag2[i] / d;
        }
    }

    // 2. Forward substitution: L y = rhs
    for (size_t i = 0; i < n; ++i) {
        double y = rhs[i];
        if (i >= 1) y -= l1_buf[i - 1] * y_buf[i - 1];
        if (i >= 2) y -= l2_buf[i - 2] * y_buf[i - 2];
        y_buf[i] = y;
    }

    // 3. Diagonal scaling & Backward substitution: L^T z = D^-1 y
    for (size_t idx = n; idx-- > 0;) {
        double z = y_buf[idx] / d_buf[idx];
        if (idx + 1 < n) z -= l1_buf[idx] * z_out[idx + 1];
        if (idx + 2 < n) z -= l2_buf[idx] * z_out[idx + 2];
        z_out[idx] = z;
    }
}

} // namespace

BaselineALSResult baselineALS(const std::vector<float>& x,
                              double lambda,
                              double p,
                              int max_iter,
                              float presmooth_w,
                              float postsmooth_w) {
    BaselineALSResult res;
    const size_t n = x.size();
    if (n == 0 || !validate_baselineALS(lambda, p, max_iter, presmooth_w, postsmooth_w)) return res;

    res.smoothed = (presmooth_w > 0.0f) ? rollGaussian1D(x, presmooth_w) : x;

    if (n < 3) {
        res.baseline = res.smoothed;
        res.corrected.assign(n, 0.0f);
        res.weights.assign(n, 1.0f);
        return res;
    }

    // Precompute constant diagonals of lambda * (D^T D) for 2nd-order finite differences
    std::vector<double> g0(n, 6.0 * lambda);
    std::vector<double> g1(n - 1, -4.0 * lambda);
    std::vector<double> g2(n - 2, 1.0 * lambda);

    if (n == 3) {
        g0[0] = 1.0 * lambda;
        g0[1] = 4.0 * lambda;
        g0[2] = 1.0 * lambda;
        g1[0] = -2.0 * lambda;
        g1[1] = -2.0 * lambda;
    } else {
        g0[0] = 1.0 * lambda;
        g0[1] = 5.0 * lambda;
        g0[n - 2] = 5.0 * lambda;
        g0[n - 1] = 1.0 * lambda;
        g1[0] = -2.0 * lambda;
        g1[n - 2] = -2.0 * lambda;
    }

    // Preallocated scratch buffers (zero heap allocations inside iteration loop)
    std::vector<double> w(n, 1.0);
    std::vector<double> diag0(n);
    std::vector<double> rhs(n);
    std::vector<double> d_buf(n);
    std::vector<double> l1_buf(n - 1);
    std::vector<double> l2_buf(n - 2);
    std::vector<double> y_buf(n);
    std::vector<double> z(n, 0.0);

    const int n_iter = std::max(1, max_iter);
    int iter_done = 0;

    for (int it = 0; it < n_iter; ++it) {
        for (size_t i = 0; i < n; ++i) {
            diag0[i] = w[i] + g0[i];
            rhs[i] = w[i] * static_cast<double>(res.smoothed[i]);
        }

        solvePentadiagonalSPD(diag0, g1, g2, rhs, d_buf, l1_buf, l2_buf, y_buf, z);
        iter_done = it + 1;

        bool changed = false;
        for (size_t i = 0; i < n; ++i) {
            const double xi = static_cast<double>(res.smoothed[i]);
            const double new_w = (xi > z[i]) ? p : ((xi < z[i]) ? (1.0 - p) : 0.0);
            if (new_w != w[i]) {
                w[i] = new_w;
                changed = true;
            }
        }
        if (!changed && it > 0) break;
    }

    res.baseline.resize(n);
    res.corrected.resize(n);
    res.weights.resize(n);
    res.iterations = iter_done;

    for (size_t i = 0; i < n; ++i) {
        res.baseline[i] = static_cast<float>(z[i]);
        res.corrected[i] = static_cast<float>(static_cast<double>(res.smoothed[i]) - z[i]);
        res.weights[i] = static_cast<float>(w[i]);
    }

    if (postsmooth_w > 0.0f) {
        res.corrected = rollGaussian1D(res.corrected, postsmooth_w);
        for (size_t i = 0; i < n; ++i) {
            res.baseline[i] = res.smoothed[i] - res.corrected[i];
        }
    }

    return res;
}

SubpixelPeak1D refinePeakParabolic1D(const std::vector<float>& y, int peak_idx) {
    SubpixelPeak1D res;
    const int n = static_cast<int>(y.size());
    if (peak_idx < 0 || peak_idx >= n) return res;

    res.valid = true;
    res.index = peak_idx;
    res.sub_index = static_cast<float>(peak_idx);
    res.value = y[static_cast<size_t>(peak_idx)];

    if (peak_idx > 0 && peak_idx + 1 < n) {
        const double ym = static_cast<double>(y[static_cast<size_t>(peak_idx - 1)]);
        const double y0 = static_cast<double>(y[static_cast<size_t>(peak_idx)]);
        const double yp = static_cast<double>(y[static_cast<size_t>(peak_idx + 1)]);
        const double denom = ym - 2.0 * y0 + yp;
        if (denom < -1e-12) {
            double delta = 0.5 * (ym - yp) / denom;
            if (delta < -0.5) delta = -0.5;
            if (delta > 0.5) delta = 0.5;
            res.sub_index = static_cast<float>(static_cast<double>(peak_idx) + delta);
            res.value = static_cast<float>(y0 - 0.25 * (ym - yp) * delta);
        }
    }
    return res;
}

SubpixelPeak1D findMaxPeakInWindow1D(const std::vector<float>& y, int idx_start, int idx_end) {
    const int n = static_cast<int>(y.size());
    if (n == 0) return {};
    if (idx_start < 0) idx_start = 0;
    if (idx_end >= n) idx_end = n - 1;
    if (idx_end < idx_start) return {};

    int best_i = idx_start;
    float best_v = y[static_cast<size_t>(idx_start)];
    for (int i = idx_start + 1; i <= idx_end; ++i) {
        const float v = y[static_cast<size_t>(i)];
        if (v > best_v) {
            best_v = v;
            best_i = i;
        }
    }
    return refinePeakParabolic1D(y, best_i);
}

double trapezoidAUC(const std::vector<float>& x,
                    const std::vector<float>& y,
                    int idx_start,
                    int idx_end) {
    const int n = static_cast<int>(y.size());
    if (n < 2) return 0.0;
    if (idx_start < 0) idx_start = 0;
    if (idx_end >= n) idx_end = n - 1;
    if (idx_end <= idx_start) return 0.0;

    const bool has_x = (x.size() == y.size());
    double area = 0.0;
    for (int i = idx_start; i < idx_end; ++i) {
        const double dx = has_x
            ? (static_cast<double>(x[static_cast<size_t>(i + 1)]) - static_cast<double>(x[static_cast<size_t>(i)]))
            : 1.0;
        const double y_avg = 0.5 * (static_cast<double>(y[static_cast<size_t>(i)]) +
                                    static_cast<double>(y[static_cast<size_t>(i + 1)]));
        area += dx * y_avg;
    }
    return area;
}

// ============================================================================
// Extended 1D Vector, Background Estimation, Rolling, Peak/AUC & Crossing Tools
// ============================================================================

namespace {

inline void rollWindowBounds(int i, int n, int win, RollAlign align, int& lo, int& hi) {
    if (win < 1) win = 1;
    if (align == RollAlign::Left) {
        lo = i;
        hi = std::min(n - 1, i + win - 1);
    } else if (align == RollAlign::Right) {
        lo = std::max(0, i - win + 1);
        hi = i;
    } else {
        const int half_left = (win - 1) / 2;
        const int half_right = win / 2;
        lo = std::max(0, i - half_left);
        hi = std::min(n - 1, i + half_right);
    }
}

inline double lagrangeDeriv3(double f0, double f1, double f2,
                             double x0, double x1, double x2, double xj) {
    const double d01 = x0 - x1, d02 = x0 - x2;
    const double d10 = x1 - x0, d12 = x1 - x2;
    const double d20 = x2 - x0, d21 = x2 - x1;
    if (std::abs(d01 * d02) < 1e-18 || std::abs(d10 * d12) < 1e-18 || std::abs(d20 * d21) < 1e-18) {
        return 0.0;
    }
    const double t1 = f0 * ((2.0 * xj - x1 - x2) / (d01 * d02));
    const double t2 = f1 * ((2.0 * xj - x0 - x2) / (d10 * d12));
    const double t3 = f2 * ((2.0 * xj - x0 - x1) / (d20 * d21));
    return t1 + t2 + t3;
}

inline float sampleX(const std::vector<float>& x, int idx) {
    return x.empty() ? static_cast<float>(idx) : x[static_cast<size_t>(idx)];
}

inline float interpXAtFloatIndex(const std::vector<float>& x, double fidx, int n) {
    if (x.empty()) return static_cast<float>(fidx);
    if (fidx <= 0.0) return x.front();
    if (fidx >= static_cast<double>(n - 1)) return x.back();
    const int i0 = static_cast<int>(std::floor(fidx));
    const int i1 = std::min(n - 1, i0 + 1);
    const double t = fidx - static_cast<double>(i0);
    return static_cast<float>(x[static_cast<size_t>(i0)] * (1.0 - t) + x[static_cast<size_t>(i1)] * t);
}

} // namespace

std::vector<float> computeRanks(const std::vector<float>& x) {
    const size_t n = x.size();
    std::vector<float> ranks(n, 0.0f);
    if (n == 0) return ranks;

    std::vector<size_t> order(n);
    for (size_t i = 0; i < n; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return x[a] < x[b]; });

    size_t i = 0;
    while (i < n) {
        size_t j = i;
        while (j + 1 < n && x[order[j + 1]] == x[order[i]]) ++j;
        const float avg_rank = 0.5f * static_cast<float>(i + j) + 1.0f;
        for (size_t k = i; k <= j; ++k) {
            ranks[order[k]] = avg_rank;
        }
        i = j + 1;
    }
    return ranks;
}

std::vector<float> normalizeMinMax(const std::vector<float>& x) {
    std::vector<float> out(x.size(), 0.0f);
    if (x.empty()) return out;
    auto mm = std::minmax_element(x.begin(), x.end());
    const float lo = *mm.first;
    const float hi = *mm.second;
    const float span = hi - lo;
    if (span <= 1e-12f) return out;
    const float inv = 1.0f / span;
    for (size_t i = 0; i < x.size(); ++i) {
        out[i] = (x[i] - lo) * inv;
    }
    return out;
}

MedMadResult medMAD(const std::vector<float>& x) {
    MedMadResult res;
    if (x.empty()) return res;
    std::vector<float> buf = x;
    res.median = computeQuantileInPlace(buf, 0.5f);
    for (float& v : buf) v = std::abs(v - res.median);
    res.mad = 1.4826f * computeQuantileInPlace(buf, 0.5f);
    return res;
}

float quantileMean(const std::vector<float>& x, float q_lo, float q_hi) {
    if (x.empty() || !validate_quantileMean(q_lo, q_hi)) return 0.0f;
    std::vector<float> b1 = x, b2 = x;
    const float lo = computeQuantileInPlace(b1, q_lo);
    const float hi = computeQuantileInPlace(b2, q_hi);
    double sum = 0.0;
    size_t count = 0;
    for (float v : x) {
        if (v >= lo && v <= hi) {
            sum += static_cast<double>(v);
            ++count;
        }
    }
    return count > 0 ? static_cast<float>(sum / static_cast<double>(count)) : 0.0f;
}

float quantileMedian(const std::vector<float>& x, float q_lo, float q_hi) {
    if (x.empty() || !validate_quantileMedian(q_lo, q_hi)) return 0.0f;
    std::vector<float> b1 = x, b2 = x;
    const float lo = computeQuantileInPlace(b1, q_lo);
    const float hi = computeQuantileInPlace(b2, q_hi);
    std::vector<float> sel;
    sel.reserve(x.size());
    for (float v : x) {
        if (v >= lo && v <= hi) sel.push_back(v);
    }
    return sel.empty() ? 0.0f : computeQuantileInPlace(sel, 0.5f);
}

float weightedQuantile(const std::vector<float>& x, const std::vector<float>& weights, float q) {
    const size_t n = std::min(x.size(), weights.size());
    if (n == 0 || !validate_weightedQuantile(q)) return 0.0f;
    if (n == 1) return x[0];

    std::vector<std::pair<float, double>> pairs;
    pairs.reserve(n);
    double w_total = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double wi = static_cast<double>(weights[i]);
        if (wi > 0.0 && std::isfinite(x[i]) && std::isfinite(wi)) {
            pairs.push_back({x[i], wi});
            w_total += wi;
        }
    }
    if (pairs.empty() || w_total <= 0.0) return 0.0f;
    if (pairs.size() == 1) return pairs[0].first;

    std::sort(pairs.begin(), pairs.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    const double q_clamped = std::max(0.0, std::min(1.0, static_cast<double>(q)));
    if (q_clamped <= 0.0) return pairs.front().first;
    if (q_clamped >= 1.0) return pairs.back().first;

    // Piecewise-linear CDF interpolation at cumulative weight midpoints (consistent with spatstat type=4/7)
    std::vector<double> cum(pairs.size());
    double acc = 0.0;
    for (size_t i = 0; i < pairs.size(); ++i) {
        acc += pairs[i].second;
        cum[i] = acc / w_total;
    }

    if (q_clamped <= cum[0]) return pairs[0].first;
    for (size_t i = 1; i < pairs.size(); ++i) {
        if (q_clamped <= cum[i]) {
            const double span = cum[i] - cum[i - 1];
            const double t = span > 1e-18 ? ((q_clamped - cum[i - 1]) / span) : 0.0;
            return static_cast<float>(pairs[i - 1].first + t * (pairs[i].first - pairs[i - 1].first));
        }
    }
    return pairs.back().first;
}

float estimateBackgroundMAD(const std::vector<float>& x, int n_mad, int n_range) {
    const int n = static_cast<int>(x.size());
    if (n == 0) return 0.0f;
    if (n_mad < 2) n_mad = 2;
    if (n_mad > n) return medMAD(x).mad;

    // Centered full-window rolling MAD (matching pandas rolling(window=nMad, center=True).dropna())
    const int valid_mads = n - n_mad + 1;
    std::vector<float> mads;
    mads.reserve(static_cast<size_t>(valid_mads));
    std::vector<float> win(static_cast<size_t>(n_mad));
    for (int i = 0; i < valid_mads; ++i) {
        std::copy(x.begin() + i, x.begin() + i + n_mad, win.begin());
        mads.push_back(medMAD(win).mad);
    }
    std::sort(mads.begin(), mads.end());

    if (n_range < 2 || static_cast<int>(mads.size()) < n_range) {
        return computeQuantileInPlace(mads, 0.5f);
    }

    // Find centered rolling range (ptp = max - min) minimum across sorted MADs
    const int valid_ranges = static_cast<int>(mads.size()) - n_range + 1;
    float best_range = std::numeric_limits<float>::infinity();
    int best_center_idx = n_range / 2;
    for (int i = 0; i < valid_ranges; ++i) {
        const float rng = mads[static_cast<size_t>(i + n_range - 1)] - mads[static_cast<size_t>(i)];
        if (rng < best_range) {
            best_range = rng;
            best_center_idx = i + (n_range / 2);
        }
    }
    return mads[static_cast<size_t>(best_center_idx)];
}

float getWeightedBG(const std::vector<float>& x, WeightedBGOptions opts) {
    const size_t n = x.size();
    if (n == 0) return 0.0f;
    if (n == 1) return x[0];

    // Center (mu) and scale (dev)
    double mu = 0.0;
    double dev = 0.0;
    if (opts.use_median_center || opts.use_mad_scale) {
        auto mm = medMAD(x);
        if (opts.use_median_center) mu = mm.median;
        if (opts.use_mad_scale) dev = mm.mad;
    }
    if (!opts.use_median_center) {
        double sum = 0.0;
        for (float v : x) sum += static_cast<double>(v);
        mu = sum / static_cast<double>(n);
    }
    if (!opts.use_mad_scale) {
        double sum_sq = 0.0;
        for (float v : x) {
            double d = static_cast<double>(v) - mu;
            sum_sq += d * d;
        }
        dev = std::sqrt(sum_sq / static_cast<double>(n - 1));
    }
    dev *= static_cast<double>(opts.sd_adj);

    std::vector<float> w(n, 0.0f);
    if (opts.weight_mode == WeightedBGWeight::DNorm) {
        if (dev <= 1e-12) return static_cast<float>(mu);
        for (size_t i = 0; i < n; ++i) {
            const double diff = static_cast<double>(x[i]) - mu;
            const double z = diff / dev;
            double wi = std::exp(-0.5 * z * z); // dnorm(z) / dnorm(0)
            if (opts.bg_type == WeightedBGType::Lower) {
                wi = (diff > 0.0) ? 0.0 : (1.0 - wi);
            } else if (opts.bg_type == WeightedBGType::Upper) {
                wi = (diff < 0.0) ? 0.0 : (1.0 - wi);
            }
            w[i] = static_cast<float>(wi);
        }
    } else { // InverseRank
        auto mm_it = std::minmax_element(x.begin(), x.end());
        float ref = (opts.bg_type == WeightedBGType::Lower)
            ? *mm_it.first
            : ((opts.bg_type == WeightedBGType::Upper) ? *mm_it.second : medMAD(x).median);
        std::vector<float> dists(n);
        for (size_t i = 0; i < n; ++i) dists[i] = std::abs(x[i] - ref);
        auto r = computeRanks(dists);
        for (size_t i = 0; i < n; ++i) w[i] = r[i] > 0.0f ? (1.0f / r[i]) : 0.0f;
    }

    double w_sum = 0.0;
    for (float wi : w) w_sum += static_cast<double>(wi);
    if (w_sum <= 1e-12) return static_cast<float>(mu);
    for (float& wi : w) wi = static_cast<float>(static_cast<double>(wi) / w_sum);

    if (opts.use_median_center) {
        return weightedQuantile(x, w, 0.5f);
    }
    double wmean = 0.0;
    for (size_t i = 0; i < n; ++i) wmean += static_cast<double>(x[i]) * static_cast<double>(w[i]);
    return static_cast<float>(wmean);
}

WeightedMeanSubResult weightedMeanSubtraction(const std::vector<float>& x,
                                              float width,
                                              float pow_base,
                                              bool reflect,
                                              const std::vector<float>& custom_weights) {
    WeightedMeanSubResult res;
    const size_t n = x.size();
    if (n == 0) return res;

    std::vector<float> work;
    if (reflect) {
        work.reserve(3 * n);
        work.insert(work.end(), n, x.front());
        work.insert(work.end(), x.begin(), x.end());
        work.insert(work.end(), n, x.back());
    } else {
        work = x;
    }

    std::vector<float> w;
    if (!custom_weights.empty() && custom_weights.size() == n) {
        if (reflect) {
            w.reserve(3 * n);
            w.insert(w.end(), n, custom_weights.front());
            w.insert(w.end(), custom_weights.begin(), custom_weights.end());
            w.insert(w.end(), n, custom_weights.back());
        } else {
            w = custom_weights;
        }
    } else {
        const float coarse_w = std::max(2.0f, static_cast<float>(work.size()) / 10.0f);
        auto smooth_ref = rollGaussian1D(work, coarse_w);
        w.resize(work.size());
        const double base = pow_base > 1e-6f ? static_cast<double>(pow_base) : 2.0;
        for (size_t i = 0; i < work.size(); ++i) {
            double diff = static_cast<double>(work[i] - smooth_ref[i]);
            // Clamp exponent for numerical safety
            if (diff > 40.0) diff = 40.0;
            if (diff < -40.0) diff = -40.0;
            w[i] = static_cast<float>(1.0 / std::pow(base, diff));
        }
    }

    std::vector<float> wx(work.size());
    for (size_t i = 0; i < work.size(); ++i) wx[i] = w[i] * work[i];

    const float smooth_w = std::max(1.0f, 5.0f * width);
    auto num = rollGaussian1D(wx, smooth_w);
    auto den = rollGaussian1D(w, smooth_w);

    res.baseline.resize(n);
    res.corrected.resize(n);
    const size_t offset = reflect ? n : 0;
    for (size_t i = 0; i < n; ++i) {
        const size_t idx = offset + i;
        const float bg = std::abs(den[idx]) > 1e-12f ? (num[idx] / den[idx]) : work[idx];
        res.baseline[i] = bg;
        res.corrected[i] = x[i] - bg;
    }
    return res;
}

std::vector<float> rollingMean1D(const std::vector<float>& x, int window_size, RollAlign align) {
    const int n = static_cast<int>(x.size());
    std::vector<float> out(static_cast<size_t>(n), 0.0f);
    if (n == 0) return out;

    // O(N) prefix sums
    std::vector<double> ps(static_cast<size_t>(n + 1), 0.0);
    for (int i = 0; i < n; ++i) ps[static_cast<size_t>(i + 1)] = ps[static_cast<size_t>(i)] + x[static_cast<size_t>(i)];

    for (int i = 0; i < n; ++i) {
        int lo = 0, hi = 0;
        rollWindowBounds(i, n, window_size, align, lo, hi);
        const double sum = ps[static_cast<size_t>(hi + 1)] - ps[static_cast<size_t>(lo)];
        out[static_cast<size_t>(i)] = static_cast<float>(sum / static_cast<double>(hi - lo + 1));
    }
    return out;
}

std::vector<float> rollingMin1D(const std::vector<float>& x, int window_size, RollAlign align) {
    const int n = static_cast<int>(x.size());
    std::vector<float> out(static_cast<size_t>(n), 0.0f);
    if (n == 0) return out;

    for (int i = 0; i < n; ++i) {
        int lo = 0, hi = 0;
        rollWindowBounds(i, n, window_size, align, lo, hi);
        float m = x[static_cast<size_t>(lo)];
        for (int k = lo + 1; k <= hi; ++k) {
            if (x[static_cast<size_t>(k)] < m) m = x[static_cast<size_t>(k)];
        }
        out[static_cast<size_t>(i)] = m;
    }
    return out;
}

std::vector<float> rollingMax1D(const std::vector<float>& x, int window_size, RollAlign align) {
    const int n = static_cast<int>(x.size());
    std::vector<float> out(static_cast<size_t>(n), 0.0f);
    if (n == 0) return out;

    for (int i = 0; i < n; ++i) {
        int lo = 0, hi = 0;
        rollWindowBounds(i, n, window_size, align, lo, hi);
        float m = x[static_cast<size_t>(lo)];
        for (int k = lo + 1; k <= hi; ++k) {
            if (x[static_cast<size_t>(k)] > m) m = x[static_cast<size_t>(k)];
        }
        out[static_cast<size_t>(i)] = m;
    }
    return out;
}

std::vector<float> rollingSD1D(const std::vector<float>& x, int window_size, RollAlign align) {
    const int n = static_cast<int>(x.size());
    std::vector<float> out(static_cast<size_t>(n), 0.0f);
    if (n == 0) return out;

    for (int i = 0; i < n; ++i) {
        int lo = 0, hi = 0;
        rollWindowBounds(i, n, window_size, align, lo, hi);
        const int cnt = hi - lo + 1;
        if (cnt < 2) {
            out[static_cast<size_t>(i)] = 0.0f;
            continue;
        }
        double mean = 0.0;
        for (int k = lo; k <= hi; ++k) mean += static_cast<double>(x[static_cast<size_t>(k)]);
        mean /= static_cast<double>(cnt);
        double ss = 0.0;
        for (int k = lo; k <= hi; ++k) {
            double d = static_cast<double>(x[static_cast<size_t>(k)]) - mean;
            ss += d * d;
        }
        out[static_cast<size_t>(i)] = static_cast<float>(std::sqrt(ss / static_cast<double>(cnt - 1)));
    }
    return out;
}

std::vector<float> rollingRank1D(const std::vector<float>& x, int window_size, RollAlign align) {
    const int n = static_cast<int>(x.size());
    std::vector<float> out(static_cast<size_t>(n), 0.0f);
    if (n == 0) return out;

    std::vector<float> win;
    for (int i = 0; i < n; ++i) {
        int lo = 0, hi = 0;
        rollWindowBounds(i, n, window_size, align, lo, hi);
        const int cnt = hi - lo + 1;
        win.assign(x.begin() + lo, x.begin() + hi + 1);
        auto r = computeRanks(win);
        const int target = std::min(cnt - 1, std::max(0, i - lo));
        out[static_cast<size_t>(i)] = r[static_cast<size_t>(target)];
    }
    return out;
}

std::vector<float> derivative1D(const std::vector<float>& y, const std::vector<float>& x) {
    const int n = static_cast<int>(y.size());
    std::vector<float> out(static_cast<size_t>(n), 0.0f);
    if (n < 2) return out;
    const bool use_x = (x.size() == y.size());
    auto gx = [&](int idx) -> double { return use_x ? static_cast<double>(x[static_cast<size_t>(idx)]) : static_cast<double>(idx); };

    if (n == 2) {
        const double dx = gx(1) - gx(0);
        const float d = std::abs(dx) > 1e-12 ? static_cast<float>((y[1] - y[0]) / dx) : 0.0f;
        out[0] = out[1] = d;
        return out;
    }

    out[0] = static_cast<float>(lagrangeDeriv3(y[0], y[1], y[2], gx(0), gx(1), gx(2), gx(0)));
    for (int i = 1; i < n - 1; ++i) {
        out[static_cast<size_t>(i)] = static_cast<float>(lagrangeDeriv3(
            y[static_cast<size_t>(i - 1)], y[static_cast<size_t>(i)], y[static_cast<size_t>(i + 1)],
            gx(i - 1), gx(i), gx(i + 1), gx(i)));
    }
    out[static_cast<size_t>(n - 1)] = static_cast<float>(lagrangeDeriv3(
        y[static_cast<size_t>(n - 3)], y[static_cast<size_t>(n - 2)], y[static_cast<size_t>(n - 1)],
        gx(n - 3), gx(n - 2), gx(n - 1), gx(n - 1)));
    return out;
}

float aucDiff(const std::vector<float>& y, int idx_start, int idx_end) {
    const int n = static_cast<int>(y.size());
    if (n < 2) return 0.0f;
    if (idx_start < 0) idx_start = 0;
    if (idx_end >= n) idx_end = n - 1;
    if (idx_end <= idx_start) return 0.0f;

    const double a1 = trapezoidAUC({}, y, idx_start, idx_end);
    const double a2 = 0.5 * (static_cast<double>(y[static_cast<size_t>(idx_start)]) +
                             static_cast<double>(y[static_cast<size_t>(idx_end)])) *
                      static_cast<double>(idx_end - idx_start);
    return static_cast<float>(a2 - a1);
}

std::vector<float> rollingAUCDiff(const std::vector<float>& y, int window_size) {
    const int n = static_cast<int>(y.size());
    std::vector<float> out(static_cast<size_t>(n), 0.0f);
    if (n < 2 || window_size < 2 || window_size > n) return out;

    // Right-aligned window matching jbase.rollAUCdiff
    for (int i = window_size - 1; i < n; ++i) {
        out[static_cast<size_t>(i)] = aucDiff(y, i - window_size + 1, i);
    }
    return out;
}

std::vector<Peak1D> findPeaks1D(const std::vector<float>& x,
                                const std::vector<float>& y,
                                int neigh_lim,
                                float min_h,
                                bool min_h_rel,
                                bool valleys) {
    std::vector<Peak1D> result;
    const int n = static_cast<int>(y.size());
    if (n < 3) return result;

    const int r = std::max(1, neigh_lim);
    const float y_max = *std::max_element(y.begin(), y.end());
    const float thresh = min_h_rel ? (min_h * y_max) : min_h;

    std::vector<float> sig(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        sig[static_cast<size_t>(i)] = valleys ? (y_max - y[static_cast<size_t>(i)]) : y[static_cast<size_t>(i)];
    }

    // Collect candidates where sig[i] is maximum in [i - r, i + r] and >= thresh
    std::vector<Peak1D> candidates;
    for (int i = 1; i < n - 1; ++i) {
        const float v = sig[static_cast<size_t>(i)];
        if (v < thresh) continue;
        if (v < sig[static_cast<size_t>(i - 1)] || v < sig[static_cast<size_t>(i + 1)]) continue;
        if (v == sig[static_cast<size_t>(i - 1)] && v == sig[static_cast<size_t>(i + 1)]) continue;

        bool is_local_max = true;
        const int lo = std::max(0, i - r);
        const int hi = std::min(n - 1, i + r);
        for (int k = lo; k <= hi; ++k) {
            if (sig[static_cast<size_t>(k)] > v) {
                is_local_max = false;
                break;
            }
        }
        if (is_local_max) {
            candidates.push_back({i, sampleX(x, i), y[static_cast<size_t>(i)]});
        }
    }

    // Greedy NMS by height to enforce >= r spacing on ties/plateaus, then return in index order
    std::sort(candidates.begin(), candidates.end(), [&](const Peak1D& a, const Peak1D& b) {
        return sig[static_cast<size_t>(a.index)] > sig[static_cast<size_t>(b.index)];
    });
    for (const auto& c : candidates) {
        bool clash = false;
        for (const auto& kept : result) {
            if (std::abs(c.index - kept.index) <= r) {
                clash = true;
                break;
            }
        }
        if (!clash) result.push_back(c);
    }
    std::sort(result.begin(), result.end(),
              [](const Peak1D& a, const Peak1D& b) { return a.index < b.index; });
    return result;
}

std::vector<PeakAUCResult> calculatePeakAUCs(const std::vector<float>& x,
                                             const std::vector<float>& y,
                                             int peak_neigh_lim,
                                             int valley_neigh_lim,
                                             float min_h,
                                             bool min_h_rel,
                                             bool interpolate_bounds) {
    std::vector<PeakAUCResult> out;
    const int n = static_cast<int>(y.size());
    if (n < 3) return out;

    const float y_max = *std::max_element(y.begin(), y.end());
    const float thresh = min_h_rel ? (min_h * y_max) : min_h;

    auto peaks = findPeaks1D(x, y, peak_neigh_lim, min_h, min_h_rel, false);
    auto valleys = findPeaks1D(x, y, valley_neigh_lim, -std::numeric_limits<float>::infinity(), false, true);
    const double total_auc = trapezoidAUC(x, y, 0, n - 1);

    for (const auto& pk : peaks) {
        const int pi = pk.index;

        // 1. Threshold crossings left & right of peak
        double left_i = 0.0;
        for (int i = pi - 1; i >= 0; --i) {
            if (y[static_cast<size_t>(i)] <= thresh) {
                if (y[static_cast<size_t>(i)] < thresh && i + 1 <= pi) {
                    if (interpolate_bounds) {
                        const double dy = static_cast<double>(y[static_cast<size_t>(i + 1)] - y[static_cast<size_t>(i)]);
                        left_i = static_cast<double>(i) + (std::abs(dy) > 1e-12 ? (thresh - y[static_cast<size_t>(i)]) / dy : 0.0);
                    } else {
                        left_i = static_cast<double>(i + 1);
                    }
                } else {
                    left_i = static_cast<double>(i);
                }
                break;
            }
        }

        double right_i = static_cast<double>(n - 1);
        for (int i = pi + 1; i < n; ++i) {
            if (y[static_cast<size_t>(i)] <= thresh) {
                if (y[static_cast<size_t>(i)] < thresh && i - 1 >= pi) {
                    if (interpolate_bounds) {
                        const double dy = static_cast<double>(y[static_cast<size_t>(i)] - y[static_cast<size_t>(i - 1)]);
                        right_i = static_cast<double>(i - 1) + (std::abs(dy) > 1e-12 ? (thresh - y[static_cast<size_t>(i - 1)]) / dy : 0.0);
                    } else {
                        right_i = static_cast<double>(i - 1);
                    }
                } else {
                    right_i = static_cast<double>(i);
                }
                break;
            }
        }

        // 2. Tighten bounds using nearest left & right valleys (matching .Rprofile::get.left.right)
        for (const auto& v : valleys) {
            if (v.index < pi && static_cast<double>(v.index) > left_i) {
                left_i = static_cast<double>(v.index);
            }
            if (v.index > pi && static_cast<double>(v.index) < right_i) {
                right_i = static_cast<double>(v.index);
            }
        }

        // 3. Trapezoidal integration over [left_x, right_x] with exact interpolated endpoint triangles
        const float left_x = interpXAtFloatIndex(x, left_i, n);
        const float right_x = interpXAtFloatIndex(x, right_i, n);
        const int i_start = std::max(0, static_cast<int>(std::ceil(left_i)));
        const int i_end = std::min(n - 1, static_cast<int>(std::floor(right_i)));

        double auc = 0.0;
        if (i_end >= i_start) {
            // Left fractional trapezoid if left_i < i_start
            if (left_i < static_cast<double>(i_start) && i_start > 0) {
                const double t = left_i - static_cast<double>(i_start - 1);
                const double y_left = y[static_cast<size_t>(i_start - 1)] * (1.0 - t) + y[static_cast<size_t>(i_start)] * t;
                const double dx = static_cast<double>(sampleX(x, i_start) - left_x);
                auc += 0.5 * (y_left + y[static_cast<size_t>(i_start)]) * dx;
            }
            auc += trapezoidAUC(x, y, i_start, i_end);
            // Right fractional trapezoid if right_i > i_end
            if (right_i > static_cast<double>(i_end) && i_end + 1 < n) {
                const double t = right_i - static_cast<double>(i_end);
                const double y_right = y[static_cast<size_t>(i_end)] * (1.0 - t) + y[static_cast<size_t>(i_end + 1)] * t;
                const double dx = static_cast<double>(right_x - sampleX(x, i_end));
                auc += 0.5 * (y[static_cast<size_t>(i_end)] + y_right) * dx;
            }
        }

        out.push_back({pi, pk.x, pk.y, left_x, right_x, auc, total_auc});
    }

    return out;
}

float findFirstUpCrossing(const std::vector<float>& x,
                          const std::vector<float>& y,
                          float thresh,
                          float undetected_val) {
    const int n = static_cast<int>(y.size());
    if (n == 0) return undetected_val;
    for (int i = 0; i < n; ++i) {
        if (y[static_cast<size_t>(i)] >= thresh) {
            if (i == 0) return sampleX(x, 0);
            const float y0 = y[static_cast<size_t>(i - 1)];
            const float y1 = y[static_cast<size_t>(i)];
            const float dy = y1 - y0;
            const float x0 = sampleX(x, i - 1);
            const float x1 = sampleX(x, i);
            return std::abs(dy) > 1e-12f ? (x0 + ((thresh - y0) / dy) * (x1 - x0)) : x1;
        }
    }
    return undetected_val;
}

float findFirstReliableUpCrossing(const std::vector<float>& x,
                                  const std::vector<float>& y,
                                  float thresh,
                                  int min_consecutive,
                                  float undetected_val) {
    const int n = static_cast<int>(y.size());
    if (n < 2) return undetected_val;
    const int req = std::max(1, min_consecutive);

    for (int i = 1; i <= n - req; ++i) {
        if (y[static_cast<size_t>(i - 1)] < thresh && y[static_cast<size_t>(i)] >= thresh) {
            bool all_above = true;
            for (int k = 0; k < req; ++k) {
                if (y[static_cast<size_t>(i + k)] < thresh) {
                    all_above = false;
                    break;
                }
            }
            if (all_above) {
                const float y0 = y[static_cast<size_t>(i - 1)];
                const float y1 = y[static_cast<size_t>(i)];
                const float dy = y1 - y0;
                const float x0 = sampleX(x, i - 1);
                const float x1 = sampleX(x, i);
                return std::abs(dy) > 1e-12f ? (x0 + ((thresh - y0) / dy) * (x1 - x0)) : x1;
            }
        }
    }
    return undetected_val;
}

float findFirstDownCrossing(const std::vector<float>& x,
                            const std::vector<float>& y,
                            float thresh,
                            float undetected_val) {
    const int n = static_cast<int>(y.size());
    if (n < 2) return undetected_val;
    for (int i = 1; i < n; ++i) {
        if (y[static_cast<size_t>(i)] <= thresh && y[static_cast<size_t>(i - 1)] > thresh) {
            const float y0 = y[static_cast<size_t>(i - 1)];
            const float y1 = y[static_cast<size_t>(i)];
            const float dy = y1 - y0;
            const float x0 = sampleX(x, i - 1);
            const float x1 = sampleX(x, i);
            return std::abs(dy) > 1e-12f ? (x0 + ((thresh - y0) / dy) * (x1 - x0)) : x1;
        }
    }
    return undetected_val;
}

// ============================================================================
// Warrick Chord-Window Peak Shoulder & AUC Detection (window.auc / find.peaks)
// ============================================================================

WindowPeakAUC evalWindowAUC(const std::vector<float>& y,
                            int win_start,
                            int win_width,
                            bool subtract_chord,
                            float y_precision) {
    WindowPeakAUC res;
    const int n_total = static_cast<int>(y.size());
    if (win_width < 3 || win_start < 0 || win_start + win_width > n_total) {
        return res;
    }

    const int n = win_width;
    const float y0 = y[static_cast<size_t>(win_start)];
    const float yn = y[static_cast<size_t>(win_start + n - 1)];
    const float m = (yn - y0) / static_cast<float>(n - 1);
    const float prec = std::max(0.0f, y_precision);

    // 0-based center matches R's 1-based `(n + 1) %/% 2` exactly
    const int center = (n - 1) / 2;

    auto lineAt = [&](int k) -> float {
        return y0 + m * static_cast<float>(k);
    };
    auto diffAt = [&](int k) -> float {
        return y[static_cast<size_t>(win_start + k)] - lineAt(k);
    };

    // Walk left from center to find last point <= center NOT strictly above chord (+prec)
    int x1 = -1;
    for (int k = center; k >= 0; --k) {
        if (!(diffAt(k) > prec)) {
            x1 = k;
            break;
        }
    }
    if (x1 < 0) return res;
    if (diffAt(x1) < -prec) {
        // Point drops significantly below chord (b > precision in LUMC figure) -> exclude
        x1 += 1;
    }

    // Walk right from center to find first point >= center NOT strictly above chord (+prec)
    int x2 = -1;
    for (int k = center; k < n; ++k) {
        if (!(diffAt(k) > prec)) {
            x2 = k;
            break;
        }
    }
    if (x2 < 0) return res;
    if (diffAt(x2) < -prec) {
        x2 -= 1;
    }

    // Require a real multi-point peak strictly containing > 1 point
    if (x1 >= x2 || x1 < 0 || x2 >= n) return res;

    // Peak max inside [x1..x2] (first max on ties, matching R which.max)
    int best_k = x1;
    float best_v = y[static_cast<size_t>(win_start + x1)];
    for (int k = x1 + 1; k <= x2; ++k) {
        const float v = y[static_cast<size_t>(win_start + k)];
        if (v > best_v) {
            best_v = v;
            best_k = k;
        }
    }

    const int gx1 = win_start + x1;
    const int gx2 = win_start + x2;
    const int gpeak = win_start + best_k;

    const double auc_zero = trapezoidAUC({}, y, gx1, gx2);
    const double chord_area = 0.5 * (static_cast<double>(lineAt(x1)) + static_cast<double>(lineAt(x2))) *
                              static_cast<double>(x2 - x1);
    const double auc_chord = auc_zero - chord_area;

    res.valid = true;
    res.x1 = gx1;
    res.x2 = gx2;
    res.peak_index = gpeak;
    auto refined = refinePeakParabolic1D(y, gpeak);
    res.peak_sub_index = refined.valid ? refined.sub_index : static_cast<float>(gpeak);
    res.peak_max = best_v;
    res.chord_m = m;
    res.chord_b = y0 - m * static_cast<float>(win_start);
    res.chord_at_peak = lineAt(best_k);
    res.auc_to_zero = auc_zero;
    res.auc_above_chord = auc_chord;
    res.auc = subtract_chord ? auc_chord : auc_zero;
    return res;
}

std::vector<WindowPeakAUC> findPeaksWindowAUC(const std::vector<float>& y,
                                              int win_width,
                                              bool subtract_chord,
                                              float y_precision) {
    std::vector<WindowPeakAUC> out;
    const int n_total = static_cast<int>(y.size());
    const int w = std::max(3, win_width);
    if (n_total < w) return out;

    const int max_start = n_total - w;
    out.reserve(static_cast<size_t>(max_start + 1));

    for (int ws = 0; ws <= max_start; ++ws) {
        WindowPeakAUC pk = evalWindowAUC(y, ws, w, subtract_chord, y_precision);
        if (!pk.valid || pk.auc <= 0.0) continue;

        // Deduplicate by (x1, x2, peak_index), keeping the window with larger auc
        bool merged = false;
        for (auto& ex : out) {
            if (ex.x1 == pk.x1 && ex.x2 == pk.x2 && ex.peak_index == pk.peak_index) {
                if (pk.auc > ex.auc) ex = pk;
                merged = true;
                break;
            }
        }
        if (!merged) out.push_back(pk);
    }

    // Sort descending by auc, then peak_max, then ascending peak_index (exact match to R setorder)
    std::sort(out.begin(), out.end(), [](const WindowPeakAUC& a, const WindowPeakAUC& b) {
        if (std::abs(a.auc - b.auc) > 1e-12) return a.auc > b.auc;
        if (std::abs(a.peak_max - b.peak_max) > 1e-7f) return a.peak_max > b.peak_max;
        return a.peak_index < b.peak_index;
    });

    return out;
}

// ============================================================================
// Lookup-Table Student's-t Quantile & One-Sided Rosner Generalized ESD
// ============================================================================

float studentTQuantile(float p_upper, int df) {
    // Exact upper-tail Student's-t quantiles qt(1 - p, df) for df = 1..30 + Normal (df = inf)
    static constexpr int kNumP = 9;
    static constexpr float kPGrid[kNumP] = {
        0.10f, 0.05f, 0.025f, 0.01f, 0.005f, 0.0025f, 0.001f, 0.0005f, 0.0001f
    };
    static constexpr float kLogP[kNumP] = {
        -2.3025851f, -2.9957323f, -3.6888795f, -4.6051702f, -5.2983174f,
        -5.9914645f, -6.9077553f, -7.6009025f, -9.2103404f
    };
    static constexpr float kTTable[31][kNumP] = {
        {3.0777f, 6.3138f, 12.7062f, 31.8205f, 63.6567f, 127.3213f, 318.3088f, 636.6192f, 3183.0988f}, // df= 1
        {1.8856f, 2.9200f,  4.3027f,  6.9646f,  9.9248f,  14.0890f,  22.3271f,  31.5991f,   70.7001f}, // df= 2
        {1.6377f, 2.3534f,  3.1824f,  4.5407f,  5.8409f,   7.4533f,  10.2145f,  12.9240f,   22.2037f}, // df= 3
        {1.5332f, 2.1318f,  2.7764f,  3.7469f,  4.6041f,   5.5976f,   7.1732f,   8.6103f,   13.0337f}, // df= 4
        {1.4759f, 2.0150f,  2.5706f,  3.3649f,  4.0321f,   4.7733f,   5.8934f,   6.8688f,    9.6776f}, // df= 5
        {1.4398f, 1.9432f,  2.4469f,  3.1427f,  3.7074f,   4.3168f,   5.2076f,   5.9588f,    8.0248f}, // df= 6
        {1.4149f, 1.8946f,  2.3646f,  2.9980f,  3.4995f,   4.0293f,   4.7853f,   5.4079f,    7.0634f}, // df= 7
        {1.3968f, 1.8595f,  2.3060f,  2.8965f,  3.3554f,   3.8325f,   4.5008f,   5.0413f,    6.4420f}, // df= 8
        {1.3830f, 1.8331f,  2.2622f,  2.8214f,  3.2498f,   3.6897f,   4.2968f,   4.7809f,    6.0101f}, // df= 9
        {1.3722f, 1.8125f,  2.2281f,  2.7638f,  3.1693f,   3.5814f,   4.1437f,   4.5869f,    5.6938f}, // df=10
        {1.3634f, 1.7959f,  2.2010f,  2.7181f,  3.1058f,   3.4966f,   4.0247f,   4.4370f,    5.4528f}, // df=11
        {1.3562f, 1.7823f,  2.1788f,  2.6810f,  3.0545f,   3.4284f,   3.9296f,   4.3178f,    5.2633f}, // df=12
        {1.3502f, 1.7709f,  2.1604f,  2.6503f,  3.0123f,   3.3725f,   3.8520f,   4.2208f,    5.1106f}, // df=13
        {1.3450f, 1.7613f,  2.1448f,  2.6245f,  2.9768f,   3.3257f,   3.7874f,   4.1405f,    4.9850f}, // df=14
        {1.3406f, 1.7531f,  2.1314f,  2.6025f,  2.9467f,   3.2860f,   3.7328f,   4.0728f,    4.8800f}, // df=15
        {1.3368f, 1.7459f,  2.1199f,  2.5835f,  2.9208f,   3.2520f,   3.6862f,   4.0150f,    4.7909f}, // df=16
        {1.3334f, 1.7396f,  2.1098f,  2.5669f,  2.8982f,   3.2224f,   3.6458f,   3.9651f,    4.7144f}, // df=17
        {1.3304f, 1.7341f,  2.1009f,  2.5524f,  2.8784f,   3.1966f,   3.6105f,   3.9216f,    4.6480f}, // df=18
        {1.3277f, 1.7291f,  2.0930f,  2.5395f,  2.8609f,   3.1737f,   3.5794f,   3.8834f,    4.5899f}, // df=19
        {1.3253f, 1.7247f,  2.0860f,  2.5280f,  2.8453f,   3.1534f,   3.5518f,   3.8495f,    4.5385f}, // df=20
        {1.3232f, 1.7207f,  2.0796f,  2.5176f,  2.8314f,   3.1352f,   3.5272f,   3.8193f,    4.4929f}, // df=21
        {1.3212f, 1.7171f,  2.0739f,  2.5083f,  2.8188f,   3.1188f,   3.5050f,   3.7921f,    4.4520f}, // df=22
        {1.3195f, 1.7139f,  2.0687f,  2.4999f,  2.8073f,   3.1040f,   3.4850f,   3.7676f,    4.4152f}, // df=23
        {1.3178f, 1.7109f,  2.0639f,  2.4922f,  2.7969f,   3.0905f,   3.4668f,   3.7454f,    4.3819f}, // df=24
        {1.3163f, 1.7081f,  2.0595f,  2.4851f,  2.7874f,   3.0782f,   3.4502f,   3.7251f,    4.3517f}, // df=25
        {1.3150f, 1.7056f,  2.0555f,  2.4786f,  2.7787f,   3.0669f,   3.4350f,   3.7066f,    4.3240f}, // df=26
        {1.3137f, 1.7033f,  2.0518f,  2.4727f,  2.7707f,   3.0565f,   3.4210f,   3.6896f,    4.2987f}, // df=27
        {1.3125f, 1.7011f,  2.0484f,  2.4671f,  2.7633f,   3.0469f,   3.4082f,   3.6739f,    4.2754f}, // df=28
        {1.3114f, 1.6991f,  2.0452f,  2.4620f,  2.7564f,   3.0380f,   3.3962f,   3.6594f,    4.2539f}, // df=29
        {1.3104f, 1.6973f,  2.0423f,  2.4573f,  2.7500f,   3.0298f,   3.3852f,   3.6460f,    4.2340f}, // df=30
        {1.2816f, 1.6449f,  1.9600f,  2.3263f,  2.5758f,   2.8070f,   3.0902f,   3.2905f,    3.7190f}  // df=inf
    };

    const float p = std::max(kPGrid[kNumP - 1], std::min(kPGrid[0], p_upper));
    const float lp = std::log(p);

    int j = 0;
    while (j < kNumP - 2 && lp < kLogP[j + 1]) {
        ++j;
    }
    const float denom = kLogP[j + 1] - kLogP[j];
    const float frac = (std::abs(denom) > 1e-9f) ? ((lp - kLogP[j]) / denom) : 0.0f;

    auto interpRow = [&](int row_idx) -> float {
        return kTTable[row_idx][j] * (1.0f - frac) + kTTable[row_idx][j + 1] * frac;
    };

    if (df <= 1) return interpRow(0);
    if (df <= 30) return interpRow(df - 1);
    // Smooth 1/df interpolation between df=30 and Normal (df=inf)
    const float w30 = 30.0f / static_cast<float>(df);
    return w30 * interpRow(29) + (1.0f - w30) * interpRow(30);
}

float grubbsUpperCriticalValue(int n, float alpha) {
    if (n < 3) return std::numeric_limits<float>::infinity();
    const float a = std::max(1e-4f, std::min(0.49f, alpha));
    // One-sided upper Grubbs/ESD Bonferroni tail probability: p = alpha / n
    const float p_tail = a / static_cast<float>(n);
    const float t = studentTQuantile(p_tail, n - 2);
    const double t2 = static_cast<double>(t) * static_cast<double>(t);
    const double nd = static_cast<double>(n);
    const double g = ((nd - 1.0) / std::sqrt(nd)) * std::sqrt(t2 / (nd - 2.0 + t2));
    return static_cast<float>(g);
}

EsdOutlierResult detectUpperOutliersESD(const std::vector<float>& vals,
                                        float confidence,
                                        int max_outliers,
                                        float min_rel_scale) {
    EsdOutlierResult res;
    const int N = static_cast<int>(vals.size());
    res.is_outlier.assign(static_cast<size_t>(N), false);
    if (N < 4 || !validate_detectUpperOutliersESD(confidence, max_outliers, min_rel_scale) || confidence <= 0.0f) {
        return res;
    }

    const int max_allowed = (N - 1) / 2; // Strictly keep majority (>= 3 frames) and df = n - 2 >= 2
    if (max_allowed <= 0) return res;
    const int r_max = (max_outliers > 0) ? std::min(max_outliers, max_allowed) : max_allowed;
    const float alpha = 1.0f - confidence;

    // Baseline median of all discrepancies for scale-floor guard on ultra-clean benches
    std::vector<float> sorted_all = vals;
    std::sort(sorted_all.begin(), sorted_all.end());
    const float med_all = (N % 2 == 1)
        ? sorted_all[static_cast<size_t>(N / 2)]
        : 0.5f * (sorted_all[static_cast<size_t>(N / 2 - 1)] + sorted_all[static_cast<size_t>(N / 2)]);
    const float sd_floor = std::max(1e-4f, min_rel_scale * std::max(0.1f, med_all));

    std::vector<int> active;
    active.reserve(static_cast<size_t>(N));
    for (int i = 0; i < N; ++i) active.push_back(i);

    std::vector<int> removed_order;
    std::vector<bool> passed_crit;
    removed_order.reserve(static_cast<size_t>(r_max));
    passed_crit.reserve(static_cast<size_t>(r_max));

    for (int k = 0; k < r_max; ++k) {
        const int n = static_cast<int>(active.size());
        if (n < 3) break;

        double sum = 0.0;
        int max_pos = 0;
        float max_v = vals[static_cast<size_t>(active[0])];
        for (int i = 0; i < n; ++i) {
            const float v = vals[static_cast<size_t>(active[static_cast<size_t>(i)])];
            sum += static_cast<double>(v);
            if (v > max_v) {
                max_v = v;
                max_pos = i;
            }
        }
        const double mu = sum / static_cast<double>(n);
        double var_sum = 0.0;
        for (int i = 0; i < n; ++i) {
            const double d = static_cast<double>(vals[static_cast<size_t>(active[static_cast<size_t>(i)])]) - mu;
            var_sum += d * d;
        }
        const float sd = static_cast<float>(std::sqrt(var_sum / static_cast<double>(n - 1)));
        const float sd_eff = std::max(sd, sd_floor);
        const float stat_R = (max_v - static_cast<float>(mu)) / sd_eff;
        const float g_crit = grubbsUpperCriticalValue(n, alpha);

        removed_order.push_back(active[static_cast<size_t>(max_pos)]);
        passed_crit.push_back(stat_R > g_crit);
        active.erase(active.begin() + max_pos);
    }

    // Rosner backward scan: largest k* where R_k > G_crit(n, alpha) catches masked multi-outliers!
    int k_star = 0;
    for (int k = static_cast<int>(passed_crit.size()); k >= 1; --k) {
        if (passed_crit[static_cast<size_t>(k - 1)]) {
            k_star = k;
            break;
        }
    }

    for (int k = 0; k < k_star; ++k) {
        res.is_outlier[static_cast<size_t>(removed_order[static_cast<size_t>(k)])] = true;
    }
    res.outlier_count = k_star;
    return res;
}

} // namespace tools
} // namespace fia
