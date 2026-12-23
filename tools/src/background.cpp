#include "fia/tools/background.hpp"

#include "fia/tools/fft.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/param_checks_autogen.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

namespace fia {
namespace tools {

namespace {

// Exact median matching R's stats::median() (averages the two middle elements when even).
double exactMedianInPlace(std::vector<double>& v) {
    const size_t n = v.size();
    if (n == 0) return 0.0;
    const size_t mid = n / 2;
    std::nth_element(v.begin(), v.begin() + static_cast<ptrdiff_t>(mid), v.end());
    double hi = v[mid];
    if ((n & 1u) == 1u) return hi;
    double lo = *std::max_element(v.begin(), v.begin() + static_cast<ptrdiff_t>(mid));
    return 0.5 * (lo + hi);
}

double exactMad(const std::vector<double>& vals, double med) {
    if (vals.empty()) return 0.0;
    std::vector<double> abs_dev(vals.size());
    for (size_t i = 0; i < vals.size(); ++i) {
        abs_dev[i] = std::abs(vals[i] - med);
    }
    return 1.4826 * exactMedianInPlace(abs_dev);
}

float percentileValueFast(const ImageF32& img, float pct_0_100) {
    if (img.empty()) return 0.0f;
    std::vector<float> vals;
    vals.reserve(img.size());
    for (float v : img.data) {
        if (std::isfinite(v)) vals.push_back(v);
    }
    if (vals.empty()) return 0.0f;
    const double q = std::clamp(static_cast<double>(pct_0_100) / 100.0, 0.0, 1.0);
    const size_t idx = std::min(vals.size() - 1,
                                static_cast<size_t>(std::lround(q * static_cast<double>(vals.size() - 1))));
    std::nth_element(vals.begin(), vals.begin() + static_cast<ptrdiff_t>(idx), vals.end());
    return vals[idx];
}

struct Offset2D {
    int dx;
    int dy;
};

std::vector<Offset2D> buildDiskOffsets(float radius) {
    const int r = std::max(1, static_cast<int>(std::ceil(radius)));
    const float r2 = radius * radius + 1e-4f;
    std::vector<Offset2D> out;
    for (int dy = -r; dy <= r; ++dy) {
        for (int dx = -r; dx <= r; ++dx) {
            if (static_cast<float>(dx * dx + dy * dy) <= r2) {
                out.push_back({dx, dy});
            }
        }
    }
    return out;
}

// Fit y = b0 + b1*u + b2*u^2 where u = x - x_mid for numerical stability.
// Returns true if quadratic fit succeeded (b2 non-degenerate).
bool fitQuadratic(const double* xs, const int* ys, int n,
                  double& x_mid, double& b0, double& b1, double& b2) {
    if (n < 3) return false;
    x_mid = 0.5 * (xs[0] + xs[n - 1]);
    double s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0;
    double t0 = 0, t1 = 0, t2 = 0;
    for (int i = 0; i < n; ++i) {
        const double u = xs[i] - x_mid;
        const double u2 = u * u;
        const double y = static_cast<double>(ys[i]);
        s0 += 1.0;
        s1 += u;
        s2 += u2;
        s3 += u2 * u;
        s4 += u2 * u2;
        t0 += y;
        t1 += u * y;
        t2 += u2 * y;
    }
    // Solve 3x3 symmetric system via Gaussian elimination with partial pivoting
    double A[3][4] = {
        {s0, s1, s2, t0},
        {s1, s2, s3, t1},
        {s2, s3, s4, t2}
    };
    for (int col = 0; col < 3; ++col) {
        int piv = col;
        for (int r = col + 1; r < 3; ++r) {
            if (std::abs(A[r][col]) > std::abs(A[piv][col])) piv = r;
        }
        if (std::abs(A[piv][col]) < 1e-18) return false;
        if (piv != col) {
            for (int j = col; j < 4; ++j) std::swap(A[col][j], A[piv][j]);
        }
        const double inv = 1.0 / A[col][col];
        for (int j = col; j < 4; ++j) A[col][j] *= inv;
        for (int r = 0; r < 3; ++r) {
            if (r == col) continue;
            const double f = A[r][col];
            for (int j = col; j < 4; ++j) A[r][j] -= f * A[col][j];
        }
    }
    b0 = A[0][3];
    b1 = A[1][3];
    b2 = A[2][3];
    return std::isfinite(b0) && std::isfinite(b1) && std::isfinite(b2);
}

// Exact port of JEX ImageUtility.getHistogramMode(values, counts, true, true, false)
double estimateHistogramFirstMode(const std::vector<double>& values, const std::vector<int>& counts) {
    const int n = static_cast<int>(values.size());
    if (n == 0) return 0.0;
    if (n == 1) return values[0];

    // Peak bin index (excluding last bin, matching ImageUtility.getHistogramModeIndex)
    int mode_idx = 0;
    int max_cnt = counts[0];
    for (int i = 1; i < n - 1; ++i) {
        if (counts[static_cast<size_t>(i)] > max_cnt) {
            max_cnt = counts[static_cast<size_t>(i)];
            mode_idx = i;
        }
    }
    const double mode_val = values[static_cast<size_t>(mode_idx)];

    // Sliding quadratic regression to find first concave-down peak
    const int win = std::max(5, static_cast<int>(std::lround(0.1 * static_cast<double>(n))));
    if (n >= win) {
        double min_diff = std::numeric_limits<double>::max();
        double last_vertex = std::numeric_limits<double>::max();
        double vertex = std::numeric_limits<double>::max();
        bool found_region = false;
        for (int left = 0; left <= n - win; ++left) {
            const int right = left + win - 1;
            double x_mid = 0, b0 = 0, b1 = 0, b2 = 0;
            last_vertex = vertex;
            if (fitQuadratic(values.data() + left, counts.data() + left, win, x_mid, b0, b1, b2) &&
                std::abs(b2) > 1e-18) {
                vertex = x_mid - b1 / (2.0 * b2);
                const int mid = (left + right) / 2;
                const double diff = std::abs(vertex - values[static_cast<size_t>(mid)]);
                const double u_v = vertex - x_mid;
                const double pred_v = b0 + b1 * u_v + b2 * u_v * u_v;
                const double u_l = values[static_cast<size_t>(left)] - x_mid;
                const double pred_l = b0 + b1 * u_l + b2 * u_l * u_l;

                if (b2 < 0.0 &&
                    vertex > values[static_cast<size_t>(left)] &&
                    vertex < values[static_cast<size_t>(right)] &&
                    pred_v > 0.1 * static_cast<double>(max_cnt) &&
                    pred_v > 0.0 &&
                    ((pred_v - pred_l) / pred_v) > 0.1) {
                    if (found_region && diff > min_diff && std::isfinite(last_vertex)) {
                        return last_vertex;
                    }
                    found_region = true;
                    if (diff <= min_diff) min_diff = diff;
                }
            }
        }
    }

    // Fallback: quadratic fit around global peak where counts > 0.9 * max_cnt
    int left = mode_idx;
    while (left > 0 && counts[static_cast<size_t>(left)] > 0.9 * max_cnt) --left;
    int right = mode_idx;
    while (right < n - 1 && counts[static_cast<size_t>(right)] > 0.9 * max_cnt) ++right;
    if (right - left + 1 >= 3) {
        double x_mid = 0, b0 = 0, b1 = 0, b2 = 0;
        if (fitQuadratic(values.data() + left, counts.data() + left, right - left + 1,
                         x_mid, b0, b1, b2) && b2 < -1e-18) {
            const double v = x_mid - b1 / (2.0 * b2);
            if (v >= values[static_cast<size_t>(left)] && v <= values[static_cast<size_t>(right)]) {
                return v;
            }
        }
    }
    return mode_val;
}

void estimateSdModeAndMad(const ImageF32& local_sd, float& out_mode, float& out_mad,
                          bool filter_sd_zeros = true) {
    const size_t n = local_sd.size();
    if (n == 0) {
        out_mode = 0.0f;
        out_mad = 1.0f;
        return;
    }
    std::vector<float> vals;
    vals.reserve(n);
    float s_min = std::numeric_limits<float>::infinity();
    for (float v : local_sd.data) {
        if (std::isfinite(v) && (!filter_sd_zeros || v > 0.0f)) {
            vals.push_back(v);
            if (v < s_min) s_min = v;
        }
    }
    if (vals.empty()) {
        out_mode = 0.0f;
        out_mad = 1.0f;
        return;
    }
    const size_t mid_idx = vals.size() / 2;
    std::nth_element(vals.begin(), vals.begin() + static_cast<ptrdiff_t>(mid_idx), vals.end());
    const double s_max = static_cast<double>(vals[mid_idx]);
    double lo = static_cast<double>(s_min) + (s_max - static_cast<double>(s_min)) / 100.0;
    if (s_max <= lo + 1e-12) {
        out_mode = static_cast<float>(s_max);
        out_mad = 1e-6f;
        return;
    }

    const double sq = std::sqrt(static_cast<double>(vals.size()) * 0.5);
    const int n_bins = std::max(25, static_cast<int>(sq * 250.0 / (250.0 + sq)));
    const double bin_w = (s_max - lo) / static_cast<double>(n_bins);
    std::vector<double> centers(static_cast<size_t>(n_bins), 0.0);
    std::vector<int> counts(static_cast<size_t>(n_bins), 0);
    for (int i = 0; i < n_bins; ++i) {
        centers[static_cast<size_t>(i)] = lo + (static_cast<double>(i) + 0.5) * bin_w;
    }
    for (float fv : vals) {
        const double v = static_cast<double>(fv);
        if (v < lo || v >= s_max) continue;
        int bi = static_cast<int>((v - lo) / bin_w);
        if (bi >= 0 && bi < n_bins) ++counts[static_cast<size_t>(bi)];
    }

    const double mode = estimateHistogramFirstMode(centers, counts);
    double mad = mode - centers[0];
    if (!std::isfinite(mad) || mad <= 1e-6) {
        mad = std::max(1e-6, (s_max - lo) * 0.1);
    }
    out_mode = static_cast<float>(mode);
    out_mad = static_cast<float>(mad);
}

ImageF32 sdToWeights(const ImageF32& local_sd, float mode, float mad, float scale) {
    ImageF32 out(local_sd.width, local_sd.height, 1e-7f);
    const double inv_mad = 1.0 / std::max(1e-6, static_cast<double>(mad));
    const double p = static_cast<double>(scale);
    const bool linear_p = (std::abs(p - 1.0) < 1e-6);
    for (size_t i = 0; i < out.size(); ++i) {
        const float sd = local_sd.data[i];
        if (sd <= 0.0f || !std::isfinite(sd)) {
            out.data[i] = 1e-7f;
            continue;
        }
        const double z = std::abs(static_cast<double>(sd) - static_cast<double>(mode)) * inv_mad;
        const double denom = 1.0 + (linear_p ? z : std::pow(z, p));
        double w = 1.0 / denom;
        if (!std::isfinite(w) || w < 1e-7) w = 1e-7;
        else if (w > 1.0) w = 1.0;
        out.data[i] = static_cast<float>(w);
    }
    return out;
}

// Exact O(n) 1D lower parabolic envelope: out[q] = min_p (f[p] + c * (q - p)^2)
// (Felzenszwalb & Huttenlocher 2012, generalized for arbitrary curvature c > 0).
void lowerParabola1D(const float* f, float* out, int n, float c,
                     std::vector<int>& v, std::vector<float>& z) {
    if (n <= 0) return;
    const float kInf = 1e30f;
    const float inv_2c = 1.0f / (2.0f * c);
    int k = 0;
    v[0] = 0;
    z[0] = -kInf;
    z[1] = kInf;
    for (int q = 1; q < n; ++q) {
        float s = 0.0f;
        while (true) {
            const int r = v[k];
            s = ((f[q] - f[r]) * inv_2c) / static_cast<float>(q - r) + 0.5f * static_cast<float>(q + r);
            if (s <= z[k] && k > 0) {
                --k;
            } else {
                break;
            }
        }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = kInf;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[k + 1] < static_cast<float>(q)) ++k;
        const float dx = static_cast<float>(q - v[k]);
        out[q] = f[v[k]] + c * dx * dx;
    }
}

void parabolicEnvelope2D(ImageF32& img, float c, bool upper) {
    const int w = img.width;
    const int h = img.height;
    const int max_d = std::max(w, h);
    std::vector<float> fin(static_cast<size_t>(max_d));
    std::vector<float> fout(static_cast<size_t>(max_d));
    std::vector<int> v(static_cast<size_t>(max_d));
    std::vector<float> z(static_cast<size_t>(max_d + 1));

    // Rows
    for (int y = 0; y < h; ++y) {
        float* row = img.row(y);
        if (upper) {
            for (int x = 0; x < w; ++x) fin[static_cast<size_t>(x)] = -row[x];
        } else {
            for (int x = 0; x < w; ++x) fin[static_cast<size_t>(x)] = row[x];
        }
        lowerParabola1D(fin.data(), fout.data(), w, c, v, z);
        if (upper) {
            for (int x = 0; x < w; ++x) row[x] = -fout[static_cast<size_t>(x)];
        } else {
            for (int x = 0; x < w; ++x) row[x] = fout[static_cast<size_t>(x)];
        }
    }

    // Columns
    for (int x = 0; x < w; ++x) {
        if (upper) {
            for (int y = 0; y < h; ++y) fin[static_cast<size_t>(y)] = -img.at(x, y);
        } else {
            for (int y = 0; y < h; ++y) fin[static_cast<size_t>(y)] = img.at(x, y);
        }
        lowerParabola1D(fin.data(), fout.data(), h, c, v, z);
        if (upper) {
            for (int y = 0; y < h; ++y) img.at(x, y) = -fout[static_cast<size_t>(y)];
        } else {
            for (int y = 0; y < h; ++y) img.at(x, y) = fout[static_cast<size_t>(y)];
        }
    }
}

ImageF32 classicRollingBall(const ImageF32& work, float radius) {
    const int w = work.width;
    const int h = work.height;
    int shrink = 1;
    if (radius > 100.0f) shrink = 8;
    else if (radius > 30.0f) shrink = 4;
    else if (radius > 10.0f) shrink = 2;

    const int sw = std::max(1, (w + shrink - 1) / shrink);
    const int sh = std::max(1, (h + shrink - 1) / shrink);
    const float r_s = std::max(1.0f, radius / static_cast<float>(shrink));
    const int ir = std::max(1, static_cast<int>(std::ceil(r_s)));

    // Downsample via block minimum (matches ImageJ BackgroundSubtracter.shrinkImage)
    ImageF32 small(sw, sh, 0.0f);
    for (int sy = 0; sy < sh; ++sy) {
        const int y0 = sy * shrink;
        const int y1 = std::min(h, y0 + shrink);
        for (int sx = 0; sx < sw; ++sx) {
            const int x0 = sx * shrink;
            const int x1 = std::min(w, x0 + shrink);
            float mv = std::numeric_limits<float>::infinity();
            for (int y = y0; y < y1; ++y) {
                const float* row = work.row(y);
                for (int x = x0; x < x1; ++x) {
                    if (row[x] < mv) mv = row[x];
                }
            }
            small.at(sx, sy) = mv;
        }
    }

    // Build hemisphere structuring element z(dx, dy) = sqrt(r^2 - dx^2 - dy^2)
    struct BallTap { int dx; int dy; float z; };
    std::vector<BallTap> ball;
    const float r2 = r_s * r_s;
    for (int dy = -ir; dy <= ir; ++dy) {
        for (int dx = -ir; dx <= ir; ++dx) {
            const float d2 = static_cast<float>(dx * dx + dy * dy);
            if (d2 <= r2) {
                ball.push_back({dx, dy, std::sqrt(r2 - d2) * static_cast<float>(shrink)});
            }
        }
    }

    // Grayscale erosion then dilation with hemisphere (Sternberg rolling ball)
    ImageF32 er(sw, sh, 0.0f);
    for (int y = 0; y < sh; ++y) {
        for (int x = 0; x < sw; ++x) {
            float mn = std::numeric_limits<float>::infinity();
            for (const auto& t : ball) {
                const int nx = std::clamp(x + t.dx, 0, sw - 1);
                const int ny = std::clamp(y + t.dy, 0, sh - 1);
                const float v = small.at(nx, ny) - t.z;
                if (v < mn) mn = v;
            }
            er.at(x, y) = mn;
        }
    }
    ImageF32 bg_s(sw, sh, 0.0f);
    for (int y = 0; y < sh; ++y) {
        for (int x = 0; x < sw; ++x) {
            float mx = -std::numeric_limits<float>::infinity();
            for (const auto& t : ball) {
                const int nx = std::clamp(x + t.dx, 0, sw - 1);
                const int ny = std::clamp(y + t.dy, 0, sh - 1);
                const float v = er.at(nx, ny) + t.z;
                if (v > mx) mx = v;
            }
            bg_s.at(x, y) = mx;
        }
    }

    if (shrink == 1) return bg_s;

    // Bilinear upsample back to (w, h)
    ImageF32 bg(w, h, 0.0f);
    const float inv_s = 1.0f / static_cast<float>(shrink);
    for (int y = 0; y < h; ++y) {
        const float fy = std::clamp((static_cast<float>(y) + 0.5f) * inv_s - 0.5f, 0.0f, static_cast<float>(sh - 1));
        const int y0 = static_cast<int>(fy);
        const int y1 = std::min(sh - 1, y0 + 1);
        const float wy = fy - static_cast<float>(y0);
        float* brow = bg.row(y);
        for (int x = 0; x < w; ++x) {
            const float fx = std::clamp((static_cast<float>(x) + 0.5f) * inv_s - 0.5f, 0.0f, static_cast<float>(sw - 1));
            const int x0 = static_cast<int>(fx);
            const int x1 = std::min(sw - 1, x0 + 1);
            const float wx = fx - static_cast<float>(x0);
            const float v00 = bg_s.at(x0, y0);
            const float v10 = bg_s.at(x1, y0);
            const float v01 = bg_s.at(x0, y1);
            const float v11 = bg_s.at(x1, y1);
            brow[x] = (v00 * (1.0f - wx) + v10 * wx) * (1.0f - wy) +
                      (v01 * (1.0f - wx) + v11 * wx) * wy;
        }
    }
    return bg;
}

} // namespace

ImageF32 localStdDev2D(const ImageF32& img, float radius) {
    if (img.empty() || !validate_localStdDev2D(radius)) return {};
    const int w = img.width;
    const int h = img.height;
    const auto offsets = buildDiskOffsets(std::max(0.5f, radius));
    const double n = static_cast<double>(offsets.size());
    const double denom = (n > 1.0) ? (n - 1.0) : 1.0;

    ImageF32 out(w, h, 0.0f);
    for (int y = 0; y < h; ++y) {
        float* orow = out.row(y);
        for (int x = 0; x < w; ++x) {
            const double c = static_cast<double>(img.at(x, y));
            double sum = 0.0;
            double sum2 = 0.0;
            for (const auto& o : offsets) {
                const int nx = std::clamp(x + o.dx, 0, w - 1);
                const int ny = std::clamp(y + o.dy, 0, h - 1);
                const double d = static_cast<double>(img.at(nx, ny)) - c;
                sum += d;
                sum2 += d * d;
            }
            const double var = (sum2 - (sum * sum) / n) / denom;
            orow[x] = (var > 0.0) ? static_cast<float>(std::sqrt(var)) : 0.0f;
        }
    }
    return out;
}

VarianceWeightsResult computeVarianceWeights(const ImageF32& img, float var_radius, float scale,
                                             bool filter_sd_zeros) {
    VarianceWeightsResult res;
    if (img.empty() || !validate_computeVarianceWeights(var_radius, scale)) return res;
    res.local_sd = localStdDev2D(img, var_radius);
    estimateSdModeAndMad(res.local_sd, res.mode, res.mad, filter_sd_zeros);
    res.weights = sdToWeights(res.local_sd, res.mode, res.mad, scale);
    return res;
}

WeightedMeanResult weightedMeanFilter(const ImageF32& img,
                                      WeightedMeanOp operation,
                                      float mean_radius,
                                      float var_radius,
                                      float sub_scale,
                                      float thresh_scale,
                                      float nominal,
                                      float threshold_sigma,
                                      float darkfield,
                                      float mean_outer_radius,
                                      bool filter_sd_zeros,
                                      const ImageF32* custom_weights,
                                      const ImageF32* flat_field) {
    WeightedMeanResult res;
    if (img.empty() || !validate_weightedMeanFilter(mean_radius, var_radius, sub_scale, thresh_scale, mean_outer_radius)) return res;

    const int w = img.width;
    const int h = img.height;
    const size_t n = img.size();

    const bool do_bg_only = (operation == WeightedMeanOp::Background);
    const bool do_sub = (operation == WeightedMeanOp::Subtract ||
                         operation == WeightedMeanOp::SubtractAndThreshold);
    const bool do_div = (operation == WeightedMeanOp::Divide ||
                         operation == WeightedMeanOp::DivideAndThreshold);
    const bool do_thresh = (operation == WeightedMeanOp::Threshold ||
                            operation == WeightedMeanOp::SubtractAndThreshold ||
                            operation == WeightedMeanOp::DivideAndThreshold);
    const bool need_bg_surface = (do_bg_only || do_sub || do_div);

    const float sigma = std::max(0.25f, 0.4f * mean_radius);
    const int outer_r = (mean_outer_radius >= mean_radius && mean_outer_radius > 0.0f)
        ? std::max(1, static_cast<int>(std::ceil(mean_outer_radius)))
        : std::max(1, static_cast<int>(std::ceil(5.0f * sigma)));

    const bool use_custom = (custom_weights != nullptr && !custom_weights->empty() &&
                             custom_weights->width == w && custom_weights->height == h);

    ImageF32 sub_weights;
    ImageF32 thresh_weights;
    ImageF32 local_sd;

    if (use_custom) {
        sub_weights = ImageF32(w, h, 1e-7f);
        for (size_t i = 0; i < n; ++i) {
            const float v = custom_weights->data[i];
            sub_weights.data[i] = (std::isfinite(v) && v > 1e-7f) ? v : 1e-7f;
        }
        if (do_thresh) {
            local_sd = localStdDev2D(img, var_radius);
            thresh_weights = sub_weights;
        }
    } else {
        local_sd = localStdDev2D(img, var_radius);
        float sd_mode = 0.0f, sd_mad = 1.0f;
        estimateSdModeAndMad(local_sd, sd_mode, sd_mad, filter_sd_zeros);
        if (need_bg_surface) {
            sub_weights = sdToWeights(local_sd, sd_mode, sd_mad, sub_scale);
        }
        if (do_thresh) {
            thresh_weights = sdToWeights(local_sd, sd_mode, sd_mad, thresh_scale);
        }
    }

    auto weightedBlur = [&](const ImageF32& vals, const ImageF32& wts,
                            const ImageF32& blurred_wts) -> ImageF32 {
        ImageF32 prod(w, h, 0.0f);
        for (size_t i = 0; i < n; ++i) prod.data[i] = vals.data[i] * wts.data[i];
        ImageF32 num = gaussianBlur2D(prod, sigma, sigma, outer_r, outer_r);
        ImageF32 out(w, h, 0.0f);
        for (size_t i = 0; i < n; ++i) {
            const float d = blurred_wts.data[i];
            out.data[i] = (std::abs(d) > 1e-12f) ? (num.data[i] / d) : vals.data[i];
        }
        return out;
    };

    // 1. Background surface & corrected output image
    if (need_bg_surface) {
        ImageF32 bw_sub = gaussianBlur2D(sub_weights, sigma, sigma, outer_r, outer_r);
        res.background = weightedBlur(img, sub_weights, bw_sub);

        const bool use_ff = (flat_field != nullptr && !flat_field->empty() &&
                             flat_field->width == w && flat_field->height == h);
        ImageF32 out(w, h, 0.0f);
        if (do_sub) {
            for (size_t i = 0; i < n; ++i) {
                float v = img.data[i] - res.background.data[i];
                if (use_ff) {
                    const float ff = flat_field->data[i];
                    if (std::abs(ff) > 1e-12f) v /= ff;
                }
                out.data[i] = v + nominal;
            }
        } else if (do_div) {
            double bg_sum = 0.0;
            for (size_t i = 0; i < n; ++i) bg_sum += static_cast<double>(res.background.data[i]);
            const double mean_i = (bg_sum / static_cast<double>(n)) - static_cast<double>(darkfield);
            for (size_t i = 0; i < n; ++i) {
                const double denom = static_cast<double>(res.background.data[i]) - static_cast<double>(darkfield);
                double v = 0.0;
                if (std::abs(denom) > 1e-12) {
                    const double ratio = (static_cast<double>(img.data[i]) - static_cast<double>(darkfield)) / denom;
                    v = ratio * mean_i - mean_i;
                }
                if (use_ff) {
                    const double ff = static_cast<double>(flat_field->data[i]);
                    if (std::abs(ff) > 1e-12) v /= ff;
                }
                out.data[i] = static_cast<float>(v + static_cast<double>(nominal));
            }
        } else {
            out = res.background;
        }
        res.image = std::move(out);
    }

    // 2. Local SNR & thresholding
    if (do_thresh) {
        if (threshold_sigma < 0.0f) {
            // Brightfield weight thresholding mode (matches ImageUtility.getThresholdedWeightsImage)
            const double w_cut = 1.0 / (1.0 + std::pow(std::abs(static_cast<double>(threshold_sigma)),
                                                       static_cast<double>(thresh_scale)));
            res.mask = MaskU8(w, h, 0);
            for (size_t i = 0; i < n; ++i) {
                res.mask.data[i] = (static_cast<double>(thresh_weights.data[i]) <= w_cut) ? 1 : 0;
            }
        } else {
            ImageF32 bw_thr = gaussianBlur2D(thresh_weights, sigma, sigma, outer_r, outer_r);
            ImageF32 thr_bg = weightedBlur(img, thresh_weights, bw_thr);
            ImageF32 bg_sd = weightedBlur(local_sd, thresh_weights, bw_thr);
            if (!need_bg_surface) {
                res.background = thr_bg;
            }
            res.snr = ImageF32(w, h, 0.0f);
            for (size_t i = 0; i < n; ++i) {
                const float sd = bg_sd.data[i];
                res.snr.data[i] = (sd > 1e-12f) ? ((img.data[i] - thr_bg.data[i]) / sd) : 0.0f;
            }
            if (threshold_sigma > 0.0f) {
                res.mask = MaskU8(w, h, 0);
                for (size_t i = 0; i < n; ++i) {
                    res.mask.data[i] = (res.snr.data[i] >= threshold_sigma) ? 1 : 0;
                }
            }
        }
    }

    if (!sub_weights.empty()) {
        res.var_weights = std::move(sub_weights);
    } else if (!thresh_weights.empty()) {
        res.var_weights = std::move(thresh_weights);
    }

    return res;
}

ImageF32 rollingBallBackground(const ImageF32& img,
                               float radius,
                               bool light_background,
                               bool paraboloid,
                               bool presmooth,
                               bool create_background) {
    if (img.empty() || !validate_rollingBallBackground(radius)) return {};
    const int w = img.width;
    const int h = img.height;
    const size_t n = img.size();

    // Scale into [0, 255] equivalent range so `radius` is invariant to image bit-depth/units (matches ImageJ)
    float vmin = std::numeric_limits<float>::infinity();
    float vmax = -std::numeric_limits<float>::infinity();
    for (float v : img.data) {
        if (std::isfinite(v)) {
            if (v < vmin) vmin = v;
            if (v > vmax) vmax = v;
        }
    }
    if (!std::isfinite(vmin) || vmax <= vmin + 1e-12f) {
        return create_background ? img : ImageF32(w, h, 0.0f);
    }

    const float scale = 255.0f / (vmax - vmin);
    const float inv_scale = (vmax - vmin) / 255.0f;

    ImageF32 work(w, h, 0.0f);
    if (light_background) {
        for (size_t i = 0; i < n; ++i) work.data[i] = (vmax - img.data[i]) * scale;
    } else {
        for (size_t i = 0; i < n; ++i) work.data[i] = (img.data[i] - vmin) * scale;
    }

    if (presmooth) {
        work = boxFilter(work, 3, 3);
    }

    ImageF32 bg_scaled;
    if (paraboloid) {
        const float r = std::max(1e-3f, radius);
        bg_scaled = work;
        const float coeff2 = 0.5f / r;
        parabolicEnvelope2D(bg_scaled, coeff2, false); // exact 2D parabolic erosion
        parabolicEnvelope2D(bg_scaled, coeff2, true);  // exact 2D parabolic dilation
    } else {
        const float r = std::max(0.5f, radius);
        bg_scaled = classicRollingBall(work, r);
    }

    ImageF32 bg(w, h, 0.0f);
    if (light_background) {
        for (size_t i = 0; i < n; ++i) bg.data[i] = vmax - bg_scaled.data[i] * inv_scale;
    } else {
        for (size_t i = 0; i < n; ++i) bg.data[i] = vmin + bg_scaled.data[i] * inv_scale;
    }

    if (create_background) {
        return bg;
    }
    ImageF32 out(w, h, 0.0f);
    if (light_background) {
        for (size_t i = 0; i < n; ++i) out.data[i] = vmax - (bg.data[i] - img.data[i]);
    } else {
        for (size_t i = 0; i < n; ++i) out.data[i] = img.data[i] - bg.data[i];
    }
    return out;
}

ImageF32 decayKernelConvolve(const ImageF32& img, float radius, float power) {
    if (img.empty() || !validate_decayKernelConvolve(radius, power)) return {};
    const int w = img.width;
    const int h = img.height;
    int ox = 0, oy = 0;
    ImageF32 padded = padEdgeToPowerOf2Square(img, ox, oy);
    const int sz = padded.width;
    const int half = sz / 2;
    const double r_safe = std::max(1e-6, static_cast<double>(radius));
    const double p = static_cast<double>(power);

    // Build zero-phase (wrap-around centered at (0,0)) radial decay kernel normalized to sum 1
    ImageF32 kern(sz, sz, 0.0f);
    double tot = 0.0;
    for (int y = 0; y < sz; ++y) {
        const int dy = y - half;
        for (int x = 0; x < sz; ++x) {
            const int dx = x - half;
            const double dist = std::sqrt(static_cast<double>(dx * dx + dy * dy));
            if (dist <= static_cast<double>(half)) {
                const double v = 1.0 / (1.0 + std::pow(dist / r_safe, p));
                const int sx = (dx + sz) % sz;
                const int sy = (dy + sz) % sz;
                kern.at(sx, sy) = static_cast<float>(v);
                tot += v;
            }
        }
    }
    if (tot > 0.0) {
        const float inv_tot = static_cast<float>(1.0 / tot);
        for (float& v : kern.data) v *= inv_tot;
    }

    ComplexImageF32 F_img = fft2DForward(padded);
    ComplexImageF32 F_k = fft2DForward(kern);
    for (size_t i = 0; i < F_img.size(); ++i) {
        F_img.data[i] *= F_k.data[i];
    }
    ImageF32 conv = fft2DInverseReal(F_img);

    ImageF32 out(w, h, 0.0f);
    for (int y = 0; y < h; ++y) {
        const float* srow = conv.row(y + oy) + ox;
        float* drow = out.row(y);
        std::copy_n(srow, w, drow);
    }
    return out;
}

RobustSdStats estimateRobustSdStats(const ImageF32& local_sd,
                                    const MaskU8* mask,
                                    float k,
                                    float min_rel_scale) {
    RobustSdStats out;
    if (local_sd.empty()) return out;

    const bool use_mask = (mask != nullptr && !mask->empty() &&
                           mask->width == local_sd.width && mask->height == local_sd.height);
    const size_t n = local_sd.size();
    std::vector<double> s;
    s.reserve(use_mask ? n / 8 : n);
    for (size_t i = 0; i < n; ++i) {
        if (use_mask && mask->data[i] == 0) continue;
        const float fv = local_sd.data[i];
        if (std::isfinite(fv) && fv > 0.0f) {
            s.push_back(static_cast<double>(fv));
        }
    }
    if (s.size() < 16) return out;

    std::vector<double> tmp = s;
    const double m0 = exactMedianInPlace(tmp);
    const double mad0 = exactMad(s, m0);
    const double k_val = (std::isfinite(k) && k > 0.0f) ? static_cast<double>(k) : 2.0;
    const double rel = (std::isfinite(min_rel_scale) && min_rel_scale > 0.0f)
                           ? static_cast<double>(min_rel_scale)
                           : 0.20;

    // Quantization guard: prevent discrete 8-bit buckets from collapsing scale
    const double s0 = std::max({mad0, rel * m0, 1e-6});
    const double inv_ks0 = 1.0 / (k_val * s0);

    double w_sum = 0.0;
    double ws_sum = 0.0;
    std::vector<double> weights(s.size(), 0.0);
    for (size_t i = 0; i < s.size(); ++i) {
        const double z = (s[i] - m0) * inv_ks0;
        const double w = 1.0 / (1.0 + z * z);
        weights[i] = w;
        w_sum += w;
        ws_sum += w * s[i];
    }
    if (!std::isfinite(w_sum) || w_sum <= 0.0) return out;

    const double mu = ws_sum / w_sum;
    double var_sum = 0.0;
    for (size_t i = 0; i < s.size(); ++i) {
        const double d = s[i] - mu;
        var_sum += weights[i] * d * d;
    }
    const double sig = std::max({std::sqrt(std::max(0.0, var_sum / w_sum)), rel * mu, 1e-6});

    out.mode = static_cast<float>(mu);
    out.scale = static_cast<float>(sig);
    out.count = static_cast<int>(s.size());
    out.source = use_mask ? "mask_weighted" : "image_weighted";
    return out;
}

BackgroundNoiseResult estimateBackgroundNoise(const ImageF32& values,
                                              const MaskU8* noise_mask,
                                              const ImageF32* ref_img,
                                              float bg_radius,
                                              float bg_pct,
                                              float noise_k) {
    BackgroundNoiseResult out;
    if (values.empty()) return out;
    if (!validate_estimateBackgroundNoise(bg_radius, bg_pct, noise_k)) return out;

    const int w = values.width;
    const int h = values.height;
    const size_t npix = values.size();
    const float k_safe = std::max(0.0f, noise_k);

    const bool has_mask = (noise_mask != nullptr && !noise_mask->empty() &&
                           noise_mask->width == w && noise_mask->height == h);
    if (has_mask) {
        RobustSdStats rs = estimateRobustSdStats(values, noise_mask, 2.0f, 0.20f);
        if (rs.count > 0) {
            out.mode = rs.mode;
            out.scale = rs.scale;
            out.floor = rs.mode + k_safe * rs.scale;
            out.count = rs.count;
            out.source = "mask_weighted";
            out.bg_mask = *noise_mask;
            return out;
        }
    } else {
        const ImageF32& target = (ref_img != nullptr && !ref_img->empty() &&
                                  ref_img->width == w && ref_img->height == h)
                                     ? *ref_img
                                     : values;
        // Sliding paraboloid (exact O(W*H), no sphere singularities) finds flat/valley background
        ImageF32 rbf_sub = rollingBallBackground(target, bg_radius,
                                                 /*light_background=*/false,
                                                 /*paraboloid=*/true,
                                                 /*presmooth=*/true,
                                                 /*create_background=*/false);
        const float cut = percentileValueFast(rbf_sub, bg_pct);
        MaskU8 auto_bg(w, h, 0);
        for (size_t i = 0; i < npix; ++i) {
            const float v = rbf_sub.data[i];
            if (std::isfinite(v) && v <= cut) auto_bg.data[i] = 1;
        }
        out.bg_mask = auto_bg;

        RobustSdStats rs = estimateRobustSdStats(values, &auto_bg, 2.0f, 0.20f);
        if (rs.count > 0) {
            out.mode = rs.mode;
            out.scale = rs.scale;
            out.floor = rs.mode + k_safe * rs.scale;
            out.count = rs.count;
            out.source = "rbf_weighted";
            return out;
        }
    }

    // Fallback: widen to all non-zero finite pixels before reporting flat
    RobustSdStats rs_all = estimateRobustSdStats(values, nullptr, 2.0f, 0.20f);
    if (rs_all.count > 0) {
        out.mode = rs_all.mode;
        out.scale = rs_all.scale;
        out.floor = rs_all.mode + k_safe * rs_all.scale;
        out.count = rs_all.count;
        out.source = "image_weighted";
        return out;
    }

    out.mode = 0.0f;
    out.scale = 1.0f;
    out.floor = 0.0f;
    out.count = 0;
    out.source = "flat";
    return out;
}

} // namespace tools
} // namespace fia
