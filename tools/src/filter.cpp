#include "fia/tools/filter.hpp"
#include "fia/tools/param_checks_autogen.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace fia {
namespace tools {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kRadToDeg = 180.0f / kPi;

inline int clampInt(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline int makeOdd(int v) {
    if (v < 1) return 1;
    return (v % 2 == 0) ? (v + 1) : v;
}

std::vector<float> buildGaussianKernel1D(float sigma, int radius) {
    if (sigma <= 0.0f && radius > 0) {
        int ksize = 2 * radius + 1;
        sigma = 0.3f * (static_cast<float>(ksize - 1) * 0.5f - 1.0f) + 0.8f;
    }
    if (sigma <= 0.0f) sigma = 0.8f;
    if (radius <= 0) {
        radius = std::max(1, static_cast<int>(std::ceil(3.0f * sigma)));
    }
    const int len = 2 * radius + 1;
    std::vector<float> k(static_cast<size_t>(len));
    double sum = 0.0;
    const double inv_2s2 = 1.0 / (2.0 * static_cast<double>(sigma) * static_cast<double>(sigma));
    for (int i = -radius; i <= radius; ++i) {
        double v = std::exp(-static_cast<double>(i * i) * inv_2s2);
        k[static_cast<size_t>(i + radius)] = static_cast<float>(v);
        sum += v;
    }
    const float inv_sum = static_cast<float>(1.0 / sum);
    for (float& v : k) v *= inv_sum;
    return k;
}

RegionStats finalizeRegionStats(const std::vector<std::pair<int, int>>& pixels,
                                const ImageF32& img) {
    RegionStats st;
    if (pixels.empty()) return st;

    st.valid = true;
    st.area = static_cast<int>(pixels.size());

    int min_x = std::numeric_limits<int>::max();
    int min_y = std::numeric_limits<int>::max();
    int max_x = std::numeric_limits<int>::min();
    int max_y = std::numeric_limits<int>::min();

    double sum_x = 0.0, sum_y = 0.0;
    double sum_w = 0.0, sum_wx = 0.0, sum_wy = 0.0;
    double sum_val = 0.0;
    float max_val = -std::numeric_limits<float>::infinity();

    for (const auto& pt : pixels) {
        const int x = pt.first;
        const int y = pt.second;
        const float v = img.at(x, y);
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
        if (y < min_y) min_y = y;
        if (y > max_y) max_y = y;
        sum_x += x;
        sum_y += y;
        sum_val += v;
        if (v > max_val) max_val = v;
        if (v > 0.0f) {
            sum_w += v;
            sum_wx += static_cast<double>(v) * x;
            sum_wy += static_cast<double>(v) * y;
        }
    }

    const double cx = sum_x / static_cast<double>(st.area);
    const double cy = sum_y / static_cast<double>(st.area);
    st.centroid_x = static_cast<float>(cx);
    st.centroid_y = static_cast<float>(cy);
    st.weighted_cx = sum_w > 0.0 ? static_cast<float>(sum_wx / sum_w) : st.centroid_x;
    st.weighted_cy = sum_w > 0.0 ? static_cast<float>(sum_wy / sum_w) : st.centroid_y;
    st.bbox = {min_x, min_y, max_x - min_x + 1, max_y - min_y + 1};
    st.mean_value = static_cast<float>(sum_val / static_cast<double>(st.area));
    st.max_value = max_val;

    // 2nd central moments for principal axis orientation
    double mu20 = 0.0, mu02 = 0.0, mu11 = 0.0;
    for (const auto& pt : pixels) {
        const double dx = static_cast<double>(pt.first) - cx;
        const double dy = static_cast<double>(pt.second) - cy;
        mu20 += dx * dx;
        mu02 += dy * dy;
        mu11 += dx * dy;
    }

    const double theta = 0.5 * std::atan2(2.0 * mu11, mu20 - mu02);
    st.angle_deg = static_cast<float>(theta * kRadToDeg);

    // Projected oriented bounding extents along principal & minor axes
    const double ca = std::cos(theta);
    const double sa = std::sin(theta);
    double min_u = std::numeric_limits<double>::infinity();
    double max_u = -std::numeric_limits<double>::infinity();
    double min_v = std::numeric_limits<double>::infinity();
    double max_v = -std::numeric_limits<double>::infinity();

    for (const auto& pt : pixels) {
        const double dx = static_cast<double>(pt.first) - cx;
        const double dy = static_cast<double>(pt.second) - cy;
        const double u = dx * ca + dy * sa;
        const double v = -dx * sa + dy * ca;
        if (u < min_u) min_u = u;
        if (u > max_u) max_u = u;
        if (v < min_v) min_v = v;
        if (v > max_v) max_v = v;
    }
    st.major_length = static_cast<float>((max_u - min_u) + 1.0);
    st.minor_length = static_cast<float>((max_v - min_v) + 1.0);

    return st;
}

} // namespace

void IntegralImage::build(const ImageF32& img) {
    width_ = img.width;
    height_ = img.height;
    if (width_ <= 0 || height_ <= 0) {
        sat_.clear();
        return;
    }
    const int sw = width_ + 1;
    sat_.assign(static_cast<size_t>(sw) * static_cast<size_t>(height_ + 1), 0.0);

    for (int y = 0; y < height_; ++y) {
        const float* srow = img.row(y);
        const double* prev = sat_.data() + static_cast<size_t>(y) * sw;
        double* curr = sat_.data() + static_cast<size_t>(y + 1) * sw;
        double row_sum = 0.0;
        for (int x = 0; x < width_; ++x) {
            row_sum += static_cast<double>(srow[x]);
            curr[x + 1] = prev[x + 1] + row_sum;
        }
    }
}

double IntegralImage::rectSum(int x0, int y0, int x1, int y1) const {
    if (empty()) return 0.0;
    x0 = clampInt(x0, 0, width_);
    x1 = clampInt(x1, 0, width_);
    y0 = clampInt(y0, 0, height_);
    y1 = clampInt(y1, 0, height_);
    if (x1 <= x0 || y1 <= y0) return 0.0;

    const int sw = width_ + 1;
    const double a = sat_[static_cast<size_t>(y0) * sw + x0];
    const double b = sat_[static_cast<size_t>(y0) * sw + x1];
    const double c = sat_[static_cast<size_t>(y1) * sw + x0];
    const double d = sat_[static_cast<size_t>(y1) * sw + x1];
    return d - b - c + a;
}

double IntegralImage::rectMean(int x0, int y0, int x1, int y1) const {
    if (empty()) return 0.0;
    x0 = clampInt(x0, 0, width_);
    x1 = clampInt(x1, 0, width_);
    y0 = clampInt(y0, 0, height_);
    y1 = clampInt(y1, 0, height_);
    const int w = x1 - x0;
    const int h = y1 - y0;
    if (w <= 0 || h <= 0) return 0.0;
    return rectSum(x0, y0, x1, y1) / static_cast<double>(static_cast<int64_t>(w) * h);
}

ImageF32 boxFilter(const ImageF32& img, int kernel_w, int kernel_h) {
    if (img.empty() || !validate_boxFilter(kernel_w, kernel_h)) return {};
    const int kw = makeOdd(kernel_w);
    const int kh = makeOdd(kernel_h);
    const int rx = kw / 2;
    const int ry = kh / 2;

    IntegralImage sat(img);
    ImageF32 dst(img.width, img.height);
    for (int y = 0; y < img.height; ++y) {
        float* drow = dst.row(y);
        for (int x = 0; x < img.width; ++x) {
            drow[x] = static_cast<float>(sat.rectMean(x - rx, y - ry, x + rx + 1, y + ry + 1));
        }
    }
    return dst;
}

ImageF32 stripeMatchedFilter(const ImageF32& img,
                             int stripe_width,
                             int stripe_height,
                             bool dark_stripe) {
    if (img.empty() || !validate_stripeMatchedFilter(stripe_width, stripe_height)) return {};
    const int sw = makeOdd(stripe_width);
    const int sh = makeOdd(stripe_height);
    const int half_w = sw / 2;
    const int half_h = sh / 2;

    IntegralImage sat(img);
    ImageF32 dst(img.width, img.height);
    const double sign = dark_stripe ? 1.0 : -1.0;

    for (int y = 0; y < img.height; ++y) {
        const int y0 = y - half_h;
        const int y1 = y + half_h + 1;
        float* drow = dst.row(y);
        for (int x = 0; x < img.width; ++x) {
            const int c0 = x - half_w;
            const int c1 = x + half_w + 1;
            const double mean_left = sat.rectMean(c0 - sw, y0, c0, y1);
            const double mean_center = sat.rectMean(c0, y0, c1, y1);
            const double mean_right = sat.rectMean(c1, y0, c1 + sw, y1);
            const double resp = sign * (0.5 * (mean_left + mean_right) - mean_center);
            drow[x] = static_cast<float>(resp);
        }
    }
    return dst;
}

ImageF32 gaussianBlur2D(const ImageF32& img,
                        float sigma_x,
                        float sigma_y,
                        int radius_x,
                        int radius_y) {
    if (img.empty() || !validate_gaussianBlur2D(sigma_x, sigma_y, radius_x, radius_y)) return {};
    if (sigma_y < 0.0f) sigma_y = sigma_x;
    if (radius_y <= 0 && radius_x > 0 && sigma_y == sigma_x) radius_y = radius_x;

    const std::vector<float> kx = buildGaussianKernel1D(sigma_x, radius_x);
    const std::vector<float> ky = buildGaussianKernel1D(sigma_y, radius_y);
    const int rx = static_cast<int>(kx.size()) / 2;
    const int ry = static_cast<int>(ky.size()) / 2;

    const int w = img.width;
    const int h = img.height;

    // Pass 1: Horizontal
    ImageF32 tmp(w, h);
    for (int y = 0; y < h; ++y) {
        const float* srow = img.row(y);
        float* trow = tmp.row(y);
        for (int x = 0; x < w; ++x) {
            float acc = 0.0f;
            if (x >= rx && x + rx < w) {
                const float* sp = srow + (x - rx);
                for (int i = 0; i < static_cast<int>(kx.size()); ++i) {
                    acc += sp[i] * kx[static_cast<size_t>(i)];
                }
            } else {
                for (int i = -rx; i <= rx; ++i) {
                    int sx = clampInt(x + i, 0, w - 1);
                    acc += srow[sx] * kx[static_cast<size_t>(i + rx)];
                }
            }
            trow[x] = acc;
        }
    }

    // Pass 2: Vertical
    ImageF32 dst(w, h);
    for (int y = 0; y < h; ++y) {
        float* drow = dst.row(y);
        std::fill(drow, drow + w, 0.0f);
        for (int j = -ry; j <= ry; ++j) {
            const int sy = clampInt(y + j, 0, h - 1);
            const float* trow = tmp.row(sy);
            const float wj = ky[static_cast<size_t>(j + ry)];
            for (int x = 0; x < w; ++x) {
                drow[x] += trow[x] * wj;
            }
        }
    }
    return dst;
}

ImageF32 fastGaussianBlur2D(const ImageF32& img, float sigma_x, float sigma_y) {
    if (img.empty() || !validate_fastGaussianBlur2D(sigma_x, sigma_y)) return {};
    if (sigma_y < 0.0f) sigma_y = sigma_x;
    if (sigma_x <= 0.0f && sigma_y <= 0.0f) return img;

    // Kovesi 3-pass box width formula: w_ideal = sqrt(12 * sigma^2 / 3 + 1) = sqrt(4 * sigma^2 + 1)
    auto boxWidths3 = [](float sigma, int out_w[3]) {
        if (sigma <= 0.0f) {
            out_w[0] = out_w[1] = out_w[2] = 1;
            return;
        }
        const double w_ideal = std::sqrt(4.0 * static_cast<double>(sigma) * static_cast<double>(sigma) + 1.0);
        int wl = static_cast<int>(std::floor(w_ideal));
        if (wl % 2 == 0) --wl;
        if (wl < 1) wl = 1;
        const int wu = wl + 2;
        const double m_ideal = (12.0 * sigma * sigma - 3.0 * wl * wl - 12.0 * wl - 9.0) /
                               (-4.0 * wl - 4.0);
        const int m = clampInt(static_cast<int>(std::round(m_ideal)), 0, 3);
        for (int i = 0; i < 3; ++i) out_w[i] = (i < m) ? wl : wu;
    };

    int wx[3], wy[3];
    boxWidths3(sigma_x, wx);
    boxWidths3(sigma_y, wy);

    ImageF32 cur = img;
    for (int pass = 0; pass < 3; ++pass) {
        cur = boxFilter(cur, wx[pass], wy[pass]);
    }
    return cur;
}

std::vector<Peak2D> findLocalMaxima2D(const ImageF32& img,
                                      int min_spacing,
                                      float min_value,
                                      int border_margin) {
    std::vector<Peak2D> peaks;
    if (img.empty()) return peaks;

    const int r = std::max(1, min_spacing);
    const int margin = std::max(0, border_margin);
    const int w = img.width;
    const int h = img.height;

    // Step 1: Collect 3x3 local maxima >= min_value
    std::vector<Peak2D> candidates;
    const int y_start = std::max(1, margin);
    const int y_end = std::min(h - 1, h - margin);
    const int x_start = std::max(1, margin);
    const int x_end = std::min(w - 1, w - margin);

    for (int y = y_start; y < y_end; ++y) {
        const float* r_up = img.row(y - 1);
        const float* r_mid = img.row(y);
        const float* r_dn = img.row(y + 1);
        for (int x = x_start; x < x_end; ++x) {
            const float v = r_mid[x];
            if (v < min_value) continue;
            if (v >= r_up[x - 1] && v >= r_up[x] && v >= r_up[x + 1] &&
                v >= r_mid[x - 1] && v >= r_mid[x + 1] &&
                v >= r_dn[x - 1] && v >= r_dn[x] && v >= r_dn[x + 1]) {
                candidates.push_back({x, y, v});
            }
        }
    }

    // Step 2: Sort descending by value and apply greedy NMS within Chebyshev radius `r`
    // (matches skimage.feature.peak_local_max behavior where max_filter footprint is 2*r+1)
    std::sort(candidates.begin(), candidates.end(),
              [](const Peak2D& a, const Peak2D& b) { return a.value > b.value; });

    for (const auto& cand : candidates) {
        bool suppressed = false;
        for (const auto& kept : peaks) {
            if (std::abs(cand.x - kept.x) <= r && std::abs(cand.y - kept.y) <= r) {
                suppressed = true;
                break;
            }
        }
        if (!suppressed) {
            peaks.push_back(cand);
        }
    }
    return peaks;
}

float computeOtsuThreshold(const ImageF32& img, float min_val, float max_val, int bins) {
    if (img.empty() || bins < 2 || max_val <= min_val) return min_val;

    std::vector<int64_t> hist(static_cast<size_t>(bins), 0);
    const float scale = static_cast<float>(bins - 1) / (max_val - min_val);
    const int64_t total = static_cast<int64_t>(img.size());

    for (float v : img.data) {
        int b = static_cast<int>(std::round((v - min_val) * scale));
        b = clampInt(b, 0, bins - 1);
        hist[static_cast<size_t>(b)]++;
    }

    double sum_all = 0.0;
    for (int i = 0; i < bins; ++i) {
        sum_all += static_cast<double>(i) * static_cast<double>(hist[static_cast<size_t>(i)]);
    }

    double sum_bg = 0.0;
    int64_t w_bg = 0;
    double best_var = -1.0;
    int best_first = 0;
    int best_last = 0;

    for (int i = 0; i < bins - 1; ++i) {
        w_bg += hist[static_cast<size_t>(i)];
        if (w_bg == 0) continue;
        const int64_t w_fg = total - w_bg;
        if (w_fg == 0) break;

        sum_bg += static_cast<double>(i) * static_cast<double>(hist[static_cast<size_t>(i)]);
        const double m_bg = sum_bg / static_cast<double>(w_bg);
        const double m_fg = (sum_all - sum_bg) / static_cast<double>(w_fg);
        const double diff = m_bg - m_fg;
        const double var_between = static_cast<double>(w_bg) * static_cast<double>(w_fg) * diff * diff;
        if (var_between > best_var * (1.0 + 1e-12)) {
            best_var = var_between;
            best_first = i;
            best_last = i;
        } else if (best_var > 0.0 && std::abs(var_between - best_var) <= best_var * 1e-12) {
            best_last = i;
        }
    }

    const double best_bin_mid = 0.5 * static_cast<double>(best_first + best_last);
    return min_val + static_cast<float>(best_bin_mid / static_cast<double>(bins - 1)) * (max_val - min_val);
}

RegionStats measureConnectedRegionBFS(const ImageF32& img,
                                      int seed_x,
                                      int seed_y,
                                      float threshold,
                                      bool eight_connected) {
    if (img.empty()) return {};
    if (seed_x < 0 || seed_x >= img.width || seed_y < 0 || seed_y >= img.height) return {};
    if (img.at(seed_x, seed_y) < threshold) return {};

    const int w = img.width;
    const int h = img.height;
    std::vector<uint8_t> visited(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    std::queue<std::pair<int, int>> q;
    std::vector<std::pair<int, int>> pixels;

    q.push({seed_x, seed_y});
    visited[static_cast<size_t>(seed_y) * w + seed_x] = 1;

    static const int dx8[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int dy8[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    static const int dx4[4] = {0, -1, 1, 0};
    static const int dy4[4] = {-1, 0, 0, 1};
    const int n_dir = eight_connected ? 8 : 4;
    const int* dx = eight_connected ? dx8 : dx4;
    const int* dy = eight_connected ? dy8 : dy4;

    while (!q.empty()) {
        auto cur = q.front();
        q.pop();
        pixels.push_back(cur);
        for (int d = 0; d < n_dir; ++d) {
            const int nx = cur.first + dx[d];
            const int ny = cur.second + dy[d];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            const size_t idx = static_cast<size_t>(ny) * w + nx;
            if (visited[idx]) continue;
            if (img.data[idx] >= threshold) {
                visited[idx] = 1;
                q.push({nx, ny});
            }
        }
    }

    return finalizeRegionStats(pixels, img);
}

std::vector<RegionStats> findConnectedRegions(const ImageF32& img,
                                              float threshold,
                                              int min_area,
                                              bool eight_connected,
                                              bool invert) {
    std::vector<RegionStats> regions;
    if (img.empty()) return regions;

    const int w = img.width;
    const int h = img.height;
    std::vector<uint8_t> visited(static_cast<size_t>(w) * static_cast<size_t>(h), 0);

    static const int dx8[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int dy8[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    static const int dx4[4] = {0, -1, 1, 0};
    static const int dy4[4] = {-1, 0, 0, 1};
    const int n_dir = eight_connected ? 8 : 4;
    const int* dx = eight_connected ? dx8 : dx4;
    const int* dy = eight_connected ? dy8 : dy4;

    auto passes = [&](float v) {
        return invert ? (v <= threshold) : (v >= threshold);
    };

    std::queue<std::pair<int, int>> q;
    std::vector<std::pair<int, int>> pixels;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t idx0 = static_cast<size_t>(y) * w + x;
            if (visited[idx0] || !passes(img.data[idx0])) continue;

            pixels.clear();
            visited[idx0] = 1;
            q.push({x, y});
            while (!q.empty()) {
                auto cur = q.front();
                q.pop();
                pixels.push_back(cur);
                for (int d = 0; d < n_dir; ++d) {
                    const int nx = cur.first + dx[d];
                    const int ny = cur.second + dy[d];
                    if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
                    const size_t nidx = static_cast<size_t>(ny) * w + nx;
                    if (visited[nidx]) continue;
                    if (passes(img.data[nidx])) {
                        visited[nidx] = 1;
                        q.push({nx, ny});
                    }
                }
            }

            if (static_cast<int>(pixels.size()) >= min_area) {
                regions.push_back(finalizeRegionStats(pixels, img));
            }
        }
    }

    std::sort(regions.begin(), regions.end(),
              [](const RegionStats& a, const RegionStats& b) { return a.area > b.area; });
    return regions;
}

std::vector<RidgeCandidate> detectDarkRidgesMultiScale(
    const ImageF32& img,
    const std::vector<float>& sigmas,
    float min_response,
    int max_candidates,
    const ImageF32* flank_brightness_img,
    float min_flank_brightness) {
    std::vector<RidgeCandidate> all_cands;
    if (img.empty() || sigmas.empty() || max_candidates <= 0) return all_cands;

    const int w = img.width;
    const int h = img.height;
    constexpr float kRadToDeg = 57.295779513082320876f;

    auto sampleClamped = [](const ImageF32& m, float fx, float fy) -> float {
        const int x = clampInt(static_cast<int>(std::round(fx)), 0, m.width - 1);
        const int y = clampInt(static_cast<int>(std::round(fy)), 0, m.height - 1);
        return m.at(x, y);
    };

    for (float sigma : sigmas) {
        if (sigma < 0.6f) continue;
        const int step = std::max(1, static_cast<int>(std::round(sigma)));
        const int margin = std::max(step + 1, static_cast<int>(std::ceil(2.5f * sigma)));
        if (w <= 2 * margin + 2 || h <= 2 * margin + 2) continue;

        ImageF32 blurred = (sigma <= 2.2f)
            ? gaussianBlur2D(img, sigma, sigma)
            : fastGaussianBlur2D(img, sigma, sigma);

        ImageF32 resp_map(w, h, 0.0f);
        ImageF32 ang_map(w, h, 0.0f);
        ImageF32 aniso_map(w, h, 0.0f);

        const float scale_norm = (sigma * sigma) / static_cast<float>(step * step);

        for (int y = margin; y < h - margin; ++y) {
            const float* r_up = blurred.row(y - step);
            const float* r_mid = blurred.row(y);
            const float* r_dn = blurred.row(y + step);
            float* out_r = resp_map.row(y);
            float* out_a = ang_map.row(y);
            float* out_an = aniso_map.row(y);

            for (int x = margin; x < w - margin; ++x) {
                const float c = r_mid[x];
                const float lxx = (r_mid[x + step] - 2.0f * c + r_mid[x - step]) * scale_norm;
                const float lyy = (r_dn[x] - 2.0f * c + r_up[x]) * scale_norm;
                const float lxy = 0.25f * (r_dn[x + step] - r_dn[x - step] - r_up[x + step] + r_up[x - step]) * scale_norm;

                const float tr = lxx + lyy;
                const float df = lxx - lyy;
                const float disc = std::hypot(df, 2.0f * lxy);
                const float lam1 = 0.5f * (tr + disc); // largest eigenvalue (positive for dark valley)
                const float lam2 = 0.5f * (tr - disc);

                if (lam1 < min_response) continue;
                const float abs_l2 = std::abs(lam2);
                if (abs_l2 > 0.65f * lam1) continue; // reject isotropic blobs & corners

                const float aniso = 1.0f - (abs_l2 / lam1);
                const float rval = lam1 * aniso;
                if (rval < min_response) continue;

                const float phi = 0.5f * std::atan2(2.0f * lxy, df);
                if (flank_brightness_img && min_flank_brightness > 0.0f) {
                    const float dx = 2.2f * sigma * std::cos(phi);
                    const float dy = 2.2f * sigma * std::sin(phi);
                    const float f1 = sampleClamped(*flank_brightness_img, static_cast<float>(x) + dx, static_cast<float>(y) + dy);
                    const float f2 = sampleClamped(*flank_brightness_img, static_cast<float>(x) - dx, static_cast<float>(y) - dy);
                    if (f1 < min_flank_brightness || f2 < min_flank_brightness) continue;
                }

                out_r[x] = rval;
                out_a[x] = phi * kRadToDeg;
                out_an[x] = aniso;
            }
        }

        const int nms_r = std::max(3, static_cast<int>(std::round(2.0f * sigma)));
        auto peaks = findLocalMaxima2D(resp_map, nms_r, min_response, margin);
        const size_t keep_per_scale = std::min<size_t>(peaks.size(), static_cast<size_t>(max_candidates));
        for (size_t i = 0; i < keep_per_scale; ++i) {
            const auto& pk = peaks[i];
            RidgeCandidate rc;
            rc.x = static_cast<float>(pk.x);
            rc.y = static_cast<float>(pk.y);
            rc.sigma = sigma;
            rc.angle_deg = ang_map.at(pk.x, pk.y);
            rc.response = pk.value;
            rc.anisotropy = aniso_map.at(pk.x, pk.y);
            all_cands.push_back(rc);
        }
    }

    // Cross-scale NMS: sort descending by response and suppress redundant nearby detections
    // with similar orientation.
    std::sort(all_cands.begin(), all_cands.end(),
              [](const RidgeCandidate& a, const RidgeCandidate& b) { return a.response > b.response; });

    std::vector<RidgeCandidate> kept;
    kept.reserve(static_cast<size_t>(max_candidates));
    for (const auto& c : all_cands) {
        if (static_cast<int>(kept.size()) >= max_candidates) break;
        bool dup = false;
        for (const auto& k : kept) {
            const float rad = std::max(4.0f, 1.8f * std::max(c.sigma, k.sigma));
            const float d = std::hypot(c.x - k.x, c.y - k.y);
            if (d <= rad) {
                float da = std::abs(c.angle_deg - k.angle_deg);
                if (da > 90.0f) da = 180.0f - da;
                if (da < 25.0f) {
                    dup = true;
                    break;
                }
            }
        }
        if (!dup) kept.push_back(c);
    }

    return kept;
}

namespace {

inline float sampleBilinearClampedLocal(const ImageF32& img, float x, float y) {
    const float fx = (x < 0.0f) ? 0.0f : ((x > static_cast<float>(img.width - 1)) ? static_cast<float>(img.width - 1) : x);
    const float fy = (y < 0.0f) ? 0.0f : ((y > static_cast<float>(img.height - 1)) ? static_cast<float>(img.height - 1) : y);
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

} // namespace

bool GradientField2D::covers(float x, float y, float margin) const {
    if (empty()) return false;
    return (x - margin >= static_cast<float>(roi_x)) &&
           (y - margin >= static_cast<float>(roi_y)) &&
           (x + margin <= static_cast<float>(roi_x + width - 1)) &&
           (y + margin <= static_cast<float>(roi_y + height - 1));
}

Point2f GradientField2D::sampleGrad(float x, float y) const {
    if (empty()) return {0.0f, 0.0f};
    const float lx = x - static_cast<float>(roi_x);
    const float ly = y - static_cast<float>(roi_y);
    return {sampleBilinearClampedLocal(gx, lx, ly),
            sampleBilinearClampedLocal(gy, lx, ly)};
}

float GradientField2D::sampleSmooth(float x, float y) const {
    if (smooth.empty()) return 0.0f;
    return sampleBilinearClampedLocal(smooth, x - static_cast<float>(roi_x), y - static_cast<float>(roi_y));
}

float GradientField2D::sampleNormalGrad(float x, float y, Point2f unit_normal) const {
    const Point2f g = sampleGrad(x, y);
    return g.x * unit_normal.x + g.y * unit_normal.y;
}

float GradientField2D::sampleCrossTangent(float x, float y, Point2f unit_tangent) const {
    const Point2f g = sampleGrad(x, y);
    return g.x * unit_tangent.y - g.y * unit_tangent.x;
}

GradientField2D computeGradientField2D(const ImageF32& img, float sigma, Rect roi) {
    GradientField2D field;
    if (img.empty()) return field;

    int x0 = 0, y0 = 0, x1 = img.width, y1 = img.height;
    if (!roi.empty()) {
        x0 = clampInt(roi.x, 0, img.width - 1);
        y0 = clampInt(roi.y, 0, img.height - 1);
        x1 = clampInt(roi.x + roi.width, x0 + 1, img.width);
        y1 = clampInt(roi.y + roi.height, y0 + 1, img.height);
    }

    const int rw = x1 - x0;
    const int rh = y1 - y0;
    const int pad = (sigma > 0.05f) ? (static_cast<int>(std::ceil(3.0f * sigma)) + 2) : 2;
    const int px0 = std::max(0, x0 - pad);
    const int py0 = std::max(0, y0 - pad);
    const int px1 = std::min(img.width, x1 + pad);
    const int py1 = std::min(img.height, y1 + pad);
    const int pw = px1 - px0;
    const int ph = py1 - py0;

    ImageF32 crop(pw, ph, 0.0f);
    for (int y = 0; y < ph; ++y) {
        const float* src_r = img.row(py0 + y) + px0;
        float* dst_r = crop.row(y);
        for (int x = 0; x < pw; ++x) dst_r[x] = src_r[x];
    }

    ImageF32 sm_pad = (sigma > 0.05f) ? gaussianBlur2D(crop, sigma, sigma) : std::move(crop);

    field.roi_x = x0;
    field.roi_y = y0;
    field.width = rw;
    field.height = rh;
    field.sigma = std::max(0.0f, sigma);
    field.smooth = ImageF32(rw, rh, 0.0f);
    field.gx = ImageF32(rw, rh, 0.0f);
    field.gy = ImageF32(rw, rh, 0.0f);

    const int ox = x0 - px0;
    const int oy = y0 - py0;
    constexpr float kInv32 = 1.0f / 32.0f;

    for (int y = 0; y < rh; ++y) {
        const int sy = oy + y;
        const int sym1 = std::max(0, sy - 1);
        const int syp1 = std::min(ph - 1, sy + 1);
        const float* rm1 = sm_pad.row(sym1);
        const float* r0  = sm_pad.row(sy);
        const float* rp1 = sm_pad.row(syp1);

        float* out_sm = field.smooth.row(y);
        float* out_gx = field.gx.row(y);
        float* out_gy = field.gy.row(y);

        for (int x = 0; x < rw; ++x) {
            const int sx = ox + x;
            const int sxm1 = std::max(0, sx - 1);
            const int sxp1 = std::min(pw - 1, sx + 1);

            out_sm[x] = r0[sx];
            // Rotation-isotropic 3x3 Scharr derivatives (normalized to exact unit dI/dx, dI/dy)
            out_gx[x] = kInv32 * (3.0f * (rm1[sxp1] - rm1[sxm1]) +
                                  10.0f * (r0[sxp1]  - r0[sxm1])  +
                                  3.0f * (rp1[sxp1] - rp1[sxm1]));
            out_gy[x] = kInv32 * (3.0f * (rp1[sxm1] - rm1[sxm1]) +
                                  10.0f * (rp1[sx]   - rm1[sx])   +
                                  3.0f * (rp1[sxp1] - rm1[sxp1]));
        }
    }
    return field;
}

} // namespace tools
} // namespace fia
