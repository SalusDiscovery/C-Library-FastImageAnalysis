#include "fia/tools/symmetry.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fia {
namespace tools {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;

inline double wrapAngle2Pi(double rad) {
    double r = std::fmod(rad, kTwoPi);
    if (r < 0.0) r += kTwoPi;
    return r;
}

inline float sampleBilinearClamped(const ImageF32& img, float fx, float fy) {
    const int w = img.width;
    const int h = img.height;
    if (w <= 0 || h <= 0) return 0.0f;
    const float cx = std::min(std::max(fx, 0.0f), static_cast<float>(w - 1));
    const float cy = std::min(std::max(fy, 0.0f), static_cast<float>(h - 1));
    const int x0 = static_cast<int>(std::floor(cx));
    const int y0 = static_cast<int>(std::floor(cy));
    const int x1 = std::min(x0 + 1, w - 1);
    const int y1 = std::min(y0 + 1, h - 1);
    const float tx = cx - static_cast<float>(x0);
    const float ty = cy - static_cast<float>(y0);
    const float* r0 = img.row(y0);
    const float* r1 = img.row(y1);
    const float v00 = r0[x0];
    const float v10 = r0[x1];
    const float v01 = r1[x0];
    const float v11 = r1[x1];
    const float top = v00 + tx * (v10 - v00);
    const float bot = v01 + tx * (v11 - v01);
    return top + ty * (bot - top);
}

inline bool maskHasPixel(const MaskU8* mask, int w, int h, int x, int y) {
    if (x < 0 || x >= w || y < 0 || y >= h) return false;
    if (!mask || mask->empty()) return true;
    return mask->at(x, y) != 0;
}

inline bool inAnnulus(double dx, double dy, double r_min2, double r_max2, bool use_rmax) {
    const double r2 = dx * dx + dy * dy;
    if (r2 < r_min2) return false;
    if (use_rmax && r2 > r_max2) return false;
    return true;
}

Point2f resolveCenter(const ImageF32* img, const MaskU8* mask, int w, int h,
                      Point2f center, bool use_center) {
    if (use_center) return center;
    double sw = 0.0;
    double sx = 0.0;
    double sy = 0.0;
    double min_val = 0.0;
    if (img && !img->empty()) {
        min_val = std::numeric_limits<double>::infinity();
        for (int y = 0; y < h; ++y) {
            const float* irow = img->row(y);
            const uint8_t* mrow = (mask && !mask->empty()) ? mask->row(y) : nullptr;
            for (int x = 0; x < w; ++x) {
                if (mrow && mrow[x] == 0) continue;
                const double v = static_cast<double>(irow[x]);
                if (std::isfinite(v) && v < min_val) min_val = v;
            }
        }
        if (!std::isfinite(min_val)) min_val = 0.0;
    }
    for (int y = 0; y < h; ++y) {
        const float* irow = (img && !img->empty()) ? img->row(y) : nullptr;
        const uint8_t* mrow = (mask && !mask->empty()) ? mask->row(y) : nullptr;
        for (int x = 0; x < w; ++x) {
            if (mrow && mrow[x] == 0) continue;
            double wt = 1.0;
            if (irow) {
                const double v = static_cast<double>(irow[x]);
                if (!std::isfinite(v)) continue;
                wt = std::max(0.0, v - min_val);
            }
            sw += wt;
            sx += wt * static_cast<double>(x);
            sy += wt * static_cast<double>(y);
        }
    }
    if (sw > 1e-12) {
        return {static_cast<float>(sx / sw), static_cast<float>(sy / sw)};
    }
    // Fallback to unweighted mask centroid if intensity was constant
    double n = 0.0;
    sx = 0.0;
    sy = 0.0;
    for (int y = 0; y < h; ++y) {
        const uint8_t* mrow = (mask && !mask->empty()) ? mask->row(y) : nullptr;
        for (int x = 0; x < w; ++x) {
            if (mrow && mrow[x] == 0) continue;
            sx += static_cast<double>(x);
            sy += static_cast<double>(y);
            n += 1.0;
        }
    }
    if (n > 0.0) {
        return {static_cast<float>(sx / n), static_cast<float>(sy / n)};
    }
    return {0.5f * static_cast<float>(w - 1), 0.5f * static_cast<float>(h - 1)};
}

// Compute fractional ranks with average-rank tie handling (matches Apache Commons / JEX Spearman).
void computeAverageRanks(const std::vector<double>& vals, std::vector<double>& ranks) {
    const size_t n = vals.size();
    ranks.resize(n);
    if (n == 0) return;
    std::vector<size_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return vals[a] < vals[b];
    });
    size_t i = 0;
    while (i < n) {
        size_t j = i + 1;
        while (j < n && vals[order[j]] == vals[order[i]]) ++j;
        const double avg_rank = 0.5 * static_cast<double>(i + j - 1) + 1.0;
        for (size_t k = i; k < j; ++k) {
            ranks[order[k]] = avg_rank;
        }
        i = j;
    }
}

double computeWeightedPearson(const std::vector<double>& a,
                              const std::vector<double>& b,
                              const std::vector<double>* w) {
    const size_t n = a.size();
    if (n < 2 || b.size() != n) return 0.0;
    double sw = 0.0;
    double ma = 0.0;
    double mb = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double wi = w ? (*w)[i] : 1.0;
        if (wi <= 0.0) continue;
        sw += wi;
        ma += wi * a[i];
        mb += wi * b[i];
    }
    if (sw <= 1e-12) return 0.0;
    ma /= sw;
    mb /= sw;
    double cov = 0.0;
    double va = 0.0;
    double vb = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double wi = w ? (*w)[i] : 1.0;
        if (wi <= 0.0) continue;
        const double da = a[i] - ma;
        const double db = b[i] - mb;
        cov += wi * da * db;
        va += wi * da * da;
        vb += wi * db * db;
    }
    const double denom = std::sqrt(va * vb);
    if (denom <= 1e-15) {
        // Both constant: identical constant signals have correlation 1 if equal, else 0
        return (std::abs(ma - mb) <= 1e-12) ? 1.0 : 0.0;
    }
    const double r = cov / denom;
    return std::max(-1.0, std::min(1.0, r));
}

double computePairSimilarity(const std::vector<double>& a,
                             const std::vector<double>& b,
                             const std::vector<double>* w,
                             SymmetryMetric metric) {
    const size_t n = a.size();
    if (n < 2 || b.size() != n) return 0.0;
    switch (metric) {
        case SymmetryMetric::Spearman: {
            std::vector<double> ra, rb;
            computeAverageRanks(a, ra);
            computeAverageRanks(b, rb);
            return computeWeightedPearson(ra, rb, w);
        }
        case SymmetryMetric::Pearson: {
            return computeWeightedPearson(a, b, w);
        }
        case SymmetryMetric::L1Centered: {
            double sw = 0.0;
            double sum_ab = 0.0;
            for (size_t i = 0; i < n; ++i) {
                const double wi = w ? (*w)[i] : 1.0;
                if (wi <= 0.0) continue;
                sw += wi;
                sum_ab += wi * 0.5 * (a[i] + b[i]);
            }
            if (sw <= 1e-12) return 0.0;
            const double mu = sum_ab / sw;
            double num = 0.0;
            double den = 0.0;
            for (size_t i = 0; i < n; ++i) {
                const double wi = w ? (*w)[i] : 1.0;
                if (wi <= 0.0) continue;
                num += wi * std::abs(a[i] - b[i]);
                den += wi * (std::abs(a[i] - mu) + std::abs(b[i] - mu));
            }
            if (den <= 1e-15) return 1.0;
            const double sim = 1.0 - (num / den);
            return std::max(-1.0, std::min(1.0, sim));
        }
    }
    return 0.0;
}

} // namespace

AngularHarmonicsResult computeAngularHarmonics(
    const ImageF32* img,
    const MaskU8* mask,
    Point2f center,
    bool use_center,
    int max_fold,
    float r_min,
    float r_max,
    HarmonicBaselineMode baseline_mode,
    float radial_power) {
    AngularHarmonicsResult res;
    if ((!img || img->empty()) && (!mask || mask->empty())) return res;

    const int w = (img && !img->empty()) ? img->width : mask->width;
    const int h = (img && !img->empty()) ? img->height : mask->height;
    if (img && !img->empty() && mask && !mask->empty()) {
        if (img->width != mask->width || img->height != mask->height) return res;
    }

    const int M = std::max(1, std::min(24, max_fold));
    const double r_min_clamped = std::max(0.0, static_cast<double>(r_min));
    const double r_min2 = r_min_clamped * r_min_clamped;
    const bool use_rmax = (r_max > 0.0f);
    const double r_max2 = use_rmax ? static_cast<double>(r_max) * static_cast<double>(r_max) : 0.0;

    const Point2f c = resolveCenter(img, mask, w, h, center, use_center);
    res.center = c;

    // Pass 1: determine baseline (if intensity image & baseline_mode != None)
    double baseline = 0.0;
    const bool has_img = (img && !img->empty());
    if (has_img && baseline_mode != HarmonicBaselineMode::None) {
        double min_v = std::numeric_limits<double>::infinity();
        double sum_v = 0.0;
        int cnt = 0;
        for (int y = 0; y < h; ++y) {
            const float* irow = img->row(y);
            const uint8_t* mrow = (mask && !mask->empty()) ? mask->row(y) : nullptr;
            const double dy = static_cast<double>(y) - static_cast<double>(c.y);
            for (int x = 0; x < w; ++x) {
                if (mrow && mrow[x] == 0) continue;
                const double dx = static_cast<double>(x) - static_cast<double>(c.x);
                if (!inAnnulus(dx, dy, r_min2, r_max2, use_rmax)) continue;
                const double v = static_cast<double>(irow[x]);
                if (!std::isfinite(v)) continue;
                if (v < min_v) min_v = v;
                sum_v += v;
                ++cnt;
            }
        }
        if (cnt > 0) {
            baseline = (baseline_mode == HarmonicBaselineMode::Min) ? min_v : (sum_v / static_cast<double>(cnt));
        }
    }
    res.baseline_used = static_cast<float>(baseline);

    // Pass 2: accumulate cos(m*theta) and sin(m*theta) for m = 1..M simultaneously using Chebyshev/angle recurrence!
    std::vector<double> sum_cos(static_cast<size_t>(M), 0.0);
    std::vector<double> sum_sin(static_cast<size_t>(M), 0.0);
    double sum_abs = 0.0;
    int pixel_count = 0;
    const bool use_rpow = (std::abs(radial_power) > 1e-6f);

    for (int y = 0; y < h; ++y) {
        const float* irow = has_img ? img->row(y) : nullptr;
        const uint8_t* mrow = (mask && !mask->empty()) ? mask->row(y) : nullptr;
        const double dy = static_cast<double>(y) - static_cast<double>(c.y);
        for (int x = 0; x < w; ++x) {
            if (mrow && mrow[x] == 0) continue;
            const double dx = static_cast<double>(x) - static_cast<double>(c.x);
            const double r2 = dx * dx + dy * dy;
            if (r2 < r_min2) continue;
            if (use_rmax && r2 > r_max2) continue;
            if (r2 <= 1e-12) continue; // undefined angle right at exact center

            double val = 1.0;
            if (irow) {
                const double raw = static_cast<double>(irow[x]);
                if (!std::isfinite(raw)) continue;
                val = raw - baseline;
            }
            const double r = std::sqrt(r2);
            if (use_rpow) {
                val *= std::pow(r, static_cast<double>(radial_power));
            }
            const double ct = dx / r;
            const double st = dy / r;

            double cm = ct;
            double sm = st;
            for (int m = 0; m < M; ++m) {
                sum_cos[static_cast<size_t>(m)] += val * cm;
                sum_sin[static_cast<size_t>(m)] += val * sm;
                const double next_c = cm * ct - sm * st;
                const double next_s = sm * ct + cm * st;
                cm = next_c;
                sm = next_s;
            }
            sum_abs += std::abs(val);
            ++pixel_count;
        }
    }

    res.pixel_count = pixel_count;
    if (pixel_count == 0) return res;

    res.valid = true;
    res.folds.reserve(static_cast<size_t>(M));
    const double inv_n = 1.0 / static_cast<double>(pixel_count);
    const double mean_abs = sum_abs * inv_n;

    for (int m = 1; m <= M; ++m) {
        const double cm = sum_cos[static_cast<size_t>(m - 1)] * inv_n;
        const double sm = sum_sin[static_cast<size_t>(m - 1)] * inv_n;
        const double mag = std::sqrt(cm * cm + sm * sm);
        const double theta_m = wrapAngle2Pi(std::atan2(sm, cm));
        const double sym_angle_rad = theta_m / static_cast<double>(m);

        AngularHarmonicRow row;
        row.fold = m;
        row.angle_deg = static_cast<float>(sym_angle_rad * kRadToDeg);
        row.amplitude = (mean_abs > 1e-15) ? static_cast<float>(std::min(1.0, mag / mean_abs)) : 0.0f;
        row.cos_mean = static_cast<float>(cm);
        row.sin_mean = static_cast<float>(sm);
        row.magnitude = static_cast<float>(mag);
        res.folds.push_back(row);
    }

    return res;
}

ReflectionSymmetryResult computeReflectionSymmetry(
    const ImageF32& img,
    const std::vector<float>& angles_deg,
    Point2f center,
    bool use_center,
    const MaskU8* mask,
    float r_min,
    float r_max,
    SymmetryMetric metric,
    bool paired_inside_only,
    const ImageF32* weights) {
    ReflectionSymmetryResult res;
    if (img.empty() || angles_deg.empty()) return res;
    const int w = img.width;
    const int h = img.height;
    if (mask && !mask->empty() && (mask->width != w || mask->height != h)) return res;
    if (weights && !weights->empty() && (weights->width != w || weights->height != h)) return res;

    const Point2f c = resolveCenter(&img, mask, w, h, center, use_center);
    res.center = c;
    res.metric = metric;

    const double r_min_clamped = std::max(0.0, static_cast<double>(r_min));
    const double r_min2 = r_min_clamped * r_min_clamped;
    const bool use_rmax = (r_max > 0.0f);
    const double r_max2 = use_rmax ? static_cast<double>(r_max) * static_cast<double>(r_max) : 0.0;
    const bool use_weights = (weights && !weights->empty());

    // Pre-collect valid region pixel coordinates so multi-angle evaluation skips masked/out-of-annulus pixels cleanly
    struct PixPt {
        int x;
        int y;
        float dx;
        float dy;
        float val;
        float wt;
    };
    std::vector<PixPt> pts;
    pts.reserve(static_cast<size_t>(w) * static_cast<size_t>(h) / 4);
    for (int y = 0; y < h; ++y) {
        const float* irow = img.row(y);
        const uint8_t* mrow = (mask && !mask->empty()) ? mask->row(y) : nullptr;
        const float* wrow = use_weights ? weights->row(y) : nullptr;
        const double dy = static_cast<double>(y) - static_cast<double>(c.y);
        for (int x = 0; x < w; ++x) {
            if (mrow && mrow[x] == 0) continue;
            const double dx = static_cast<double>(x) - static_cast<double>(c.x);
            if (!inAnnulus(dx, dy, r_min2, r_max2, use_rmax)) continue;
            const float v = irow[x];
            if (!std::isfinite(v)) continue;
            const float wt = wrow ? std::max(0.0f, wrow[x]) : 1.0f;
            if (use_weights && wt <= 0.0f) continue;
            pts.push_back({x, y, static_cast<float>(dx), static_cast<float>(dy), v, wt});
        }
    }
    if (pts.size() < 2) return res;

    std::vector<double> a_vals;
    std::vector<double> b_vals;
    std::vector<double> pair_w;
    a_vals.reserve(pts.size());
    b_vals.reserve(pts.size());
    if (use_weights) pair_w.reserve(pts.size());

    double sum_score = 0.0;
    double min_score = std::numeric_limits<double>::infinity();
    double max_score = -std::numeric_limits<double>::infinity();

    res.axes.reserve(angles_deg.size());
    for (float ang_deg : angles_deg) {
        const double alpha = static_cast<double>(ang_deg) * kDegToRad;
        // Normal to mirror line: n = (-sin(alpha), cos(alpha)); signed distance to line = -dx*sin(alpha) + dy*cos(alpha)
        const double sa = std::sin(alpha);
        const double ca = std::cos(alpha);
        const double c2a = std::cos(2.0 * alpha);
        const double s2a = std::sin(2.0 * alpha);

        a_vals.clear();
        b_vals.clear();
        pair_w.clear();

        for (const auto& pt : pts) {
            // Exact affine reflection across line through c at angle alpha:
            // dx' =  dx * cos(2a) + dy * sin(2a)
            // dy' =  dx * sin(2a) - dy * cos(2a)
            const double side = -static_cast<double>(pt.dx) * sa + static_cast<double>(pt.dy) * ca;
            const double rx = static_cast<double>(c.x) + static_cast<double>(pt.dx) * c2a + static_cast<double>(pt.dy) * s2a;
            const double ry = static_cast<double>(c.y) + static_cast<double>(pt.dx) * s2a - static_cast<double>(pt.dy) * c2a;
            const int rxi = static_cast<int>(std::lround(rx));
            const int ryi = static_cast<int>(std::lround(ry));
            const bool mirror_in_mask = maskHasPixel(mask, w, h, rxi, ryi);

            if (paired_inside_only) {
                // Visit each symmetric interior pair once: take side >= 0 (plus exact mirror inside mask)
                if (side < 0.0) continue;
                if (!mirror_in_mask) continue;
            } else {
                // JEX union pairing (without double-advance bug):
                // - All pixels on the positive half-plane (side >= 0) are visited once.
                // - Pixels on the negative half-plane (side < 0) are visited ONLY if their mirror is NOT in the mask!
                if (side < 0.0 && mirror_in_mask) continue;
            }

            const float mv = sampleBilinearClamped(img, static_cast<float>(rx), static_cast<float>(ry));
            if (!std::isfinite(mv)) continue;

            a_vals.push_back(static_cast<double>(pt.val));
            b_vals.push_back(static_cast<double>(mv));
            if (use_weights) {
                const float mw = sampleBilinearClamped(*weights, static_cast<float>(rx), static_cast<float>(ry));
                pair_w.push_back(0.5 * static_cast<double>(pt.wt + std::max(0.0f, mw)));
            }
        }

        const double score = computePairSimilarity(a_vals, b_vals, use_weights ? &pair_w : nullptr, metric);
        ReflectionAxisRow row;
        row.angle_deg = ang_deg;
        row.score = static_cast<float>(score);
        row.pair_count = static_cast<int>(a_vals.size());
        res.axes.push_back(row);

        sum_score += score;
        if (score < min_score) min_score = score;
        if (score > max_score) max_score = score;
    }

    res.valid = true;
    res.mean_score = static_cast<float>(sum_score / static_cast<double>(res.axes.size()));
    res.min_score = static_cast<float>(min_score);
    res.max_score = static_cast<float>(max_score);
    return res;
}

std::vector<RotationalFoldRow> computeRotationalSymmetry(
    const ImageF32& img,
    const std::vector<int>& folds,
    Point2f center,
    bool use_center,
    const MaskU8* mask,
    float r_min,
    float r_max,
    SymmetryMetric metric,
    const ImageF32* weights) {
    std::vector<RotationalFoldRow> out;
    if (img.empty() || folds.empty()) return out;
    const int w = img.width;
    const int h = img.height;
    if (mask && !mask->empty() && (mask->width != w || mask->height != h)) return out;
    if (weights && !weights->empty() && (weights->width != w || weights->height != h)) return out;

    const Point2f c = resolveCenter(&img, mask, w, h, center, use_center);
    const double r_min_clamped = std::max(0.0, static_cast<double>(r_min));
    const double r_min2 = r_min_clamped * r_min_clamped;
    const bool use_rmax = (r_max > 0.0f);
    const double r_max2 = use_rmax ? static_cast<double>(r_max) * static_cast<double>(r_max) : 0.0;
    const bool use_weights = (weights && !weights->empty());

    struct PixPt {
        float dx;
        float dy;
        float val;
        float wt;
    };
    std::vector<PixPt> pts;
    pts.reserve(static_cast<size_t>(w) * static_cast<size_t>(h) / 4);
    for (int y = 0; y < h; ++y) {
        const float* irow = img.row(y);
        const uint8_t* mrow = (mask && !mask->empty()) ? mask->row(y) : nullptr;
        const float* wrow = use_weights ? weights->row(y) : nullptr;
        const double dy = static_cast<double>(y) - static_cast<double>(c.y);
        for (int x = 0; x < w; ++x) {
            if (mrow && mrow[x] == 0) continue;
            const double dx = static_cast<double>(x) - static_cast<double>(c.x);
            if (!inAnnulus(dx, dy, r_min2, r_max2, use_rmax)) continue;
            const float v = irow[x];
            if (!std::isfinite(v)) continue;
            const float wt = wrow ? std::max(0.0f, wrow[x]) : 1.0f;
            if (use_weights && wt <= 0.0f) continue;
            pts.push_back({static_cast<float>(dx), static_cast<float>(dy), v, wt});
        }
    }
    if (pts.size() < 2) return out;

    std::vector<double> a_vals;
    std::vector<double> b_vals;
    std::vector<double> pair_w;
    a_vals.reserve(pts.size());
    b_vals.reserve(pts.size());
    if (use_weights) pair_w.reserve(pts.size());

    out.reserve(folds.size());
    for (int m : folds) {
        RotationalFoldRow row;
        row.fold = m;
        if (m <= 1) {
            row.score = 1.0f;
            row.pair_count = static_cast<int>(pts.size());
            out.push_back(row);
            continue;
        }
        const double phi = kTwoPi / static_cast<double>(m);
        const double cp = std::cos(phi);
        const double sp = std::sin(phi);

        a_vals.clear();
        b_vals.clear();
        pair_w.clear();

        for (const auto& pt : pts) {
            const double rx = static_cast<double>(c.x) + static_cast<double>(pt.dx) * cp - static_cast<double>(pt.dy) * sp;
            const double ry = static_cast<double>(c.y) + static_cast<double>(pt.dx) * sp + static_cast<double>(pt.dy) * cp;
            const int rxi = static_cast<int>(std::lround(rx));
            const int ryi = static_cast<int>(std::lround(ry));
            if (rxi < 0 || rxi >= w || ryi < 0 || ryi >= h) continue;
            if (mask && !mask->empty() && mask->at(rxi, ryi) == 0) continue;

            const float rv = sampleBilinearClamped(img, static_cast<float>(rx), static_cast<float>(ry));
            if (!std::isfinite(rv)) continue;
            a_vals.push_back(static_cast<double>(pt.val));
            b_vals.push_back(static_cast<double>(rv));
            if (use_weights) {
                const float rw = sampleBilinearClamped(*weights, static_cast<float>(rx), static_cast<float>(ry));
                pair_w.push_back(0.5 * static_cast<double>(pt.wt + std::max(0.0f, rw)));
            }
        }
        row.pair_count = static_cast<int>(a_vals.size());
        row.score = static_cast<float>(computePairSimilarity(a_vals, b_vals, use_weights ? &pair_w : nullptr, metric));
        out.push_back(row);
    }

    return out;
}

SymmetryFeaturesResult computeSymmetryFeatures(
    const ImageF32& img,
    const MaskU8* mask,
    Point2f center,
    bool use_center,
    int max_fold,
    float r_min,
    float r_max,
    SymmetryMetric metric,
    HarmonicBaselineMode baseline_mode,
    bool paired_inside_only) {
    SymmetryFeaturesResult res;
    if (img.empty()) return res;
    const int M = std::max(1, std::min(12, max_fold));

    const AngularHarmonicsResult harm = computeAngularHarmonics(
        &img, mask, center, use_center, M, r_min, r_max, baseline_mode, 0.0f);
    if (!harm.valid) return res;

    res.valid = true;
    res.center = harm.center;
    res.max_fold = M;
    res.metric = metric;
    res.harmonics = harm.folds;
    res.mean_reflection_by_fold.resize(static_cast<size_t>(M), 0.0f);
    res.min_reflection_by_fold.resize(static_cast<size_t>(M), 0.0f);
    res.rotational_by_fold.resize(static_cast<size_t>(M), 0.0f);

    // Build all reflection angles across folds m = 1..M (matches JEX DefaultSymmetryCoefficients)
    std::vector<float> all_angles;
    std::vector<int> angle_fold;
    std::vector<int> angle_idx;
    for (int m = 1; m <= M; ++m) {
        const float base_ang = harm.folds[static_cast<size_t>(m - 1)].angle_deg;
        // Reflection lines for an m-fold object are spaced by 180 / m degrees (unique lines over [0, 180))
        // Note: JEX used 360 / m degrees for m axes (which repeats lines for even m); here we space by 180/m
        // so all m reflection axes are geometrically distinct (e.g., m=6 gives 0,30,60,90,120,150 deg)!
        const float step_deg = 180.0f / static_cast<float>(m);
        for (int j = 0; j < m; ++j) {
            float a = std::fmod(base_ang + static_cast<float>(j) * step_deg, 180.0f);
            if (a < 0.0f) a += 180.0f;
            all_angles.push_back(a);
            angle_fold.push_back(m);
            angle_idx.push_back(j + 1);
        }
    }

    const ReflectionSymmetryResult refl = computeReflectionSymmetry(
        img, all_angles, harm.center, true, mask, r_min, r_max, metric, paired_inside_only, nullptr);

    if (refl.valid && refl.axes.size() == all_angles.size()) {
        std::vector<double> sum_f(static_cast<size_t>(M), 0.0);
        std::vector<int> cnt_f(static_cast<size_t>(M), 0);
        std::vector<float> min_f(static_cast<size_t>(M), std::numeric_limits<float>::infinity());
        res.axis_corrs.reserve(all_angles.size());
        for (size_t k = 0; k < all_angles.size(); ++k) {
            const int m = angle_fold[k];
            const float sc = refl.axes[k].score;
            SymmetryAxisCorrRow row;
            row.fold = m;
            row.axis_index = angle_idx[k];
            row.angle_deg = refl.axes[k].angle_deg;
            row.correlation = sc;
            row.pair_count = refl.axes[k].pair_count;
            res.axis_corrs.push_back(row);
            sum_f[static_cast<size_t>(m - 1)] += static_cast<double>(sc);
            cnt_f[static_cast<size_t>(m - 1)] += 1;
            if (sc < min_f[static_cast<size_t>(m - 1)]) min_f[static_cast<size_t>(m - 1)] = sc;
        }
        for (int m = 0; m < M; ++m) {
            if (cnt_f[static_cast<size_t>(m)] > 0) {
                res.mean_reflection_by_fold[static_cast<size_t>(m)] =
                    static_cast<float>(sum_f[static_cast<size_t>(m)] / static_cast<double>(cnt_f[static_cast<size_t>(m)]));
                res.min_reflection_by_fold[static_cast<size_t>(m)] = min_f[static_cast<size_t>(m)];
            }
        }
    }

    std::vector<int> fold_list(static_cast<size_t>(M));
    std::iota(fold_list.begin(), fold_list.end(), 1);
    const auto rot_rows = computeRotationalSymmetry(
        img, fold_list, harm.center, true, mask, r_min, r_max, metric, nullptr);
    for (const auto& rr : rot_rows) {
        if (rr.fold >= 1 && rr.fold <= M) {
            res.rotational_by_fold[static_cast<size_t>(rr.fold - 1)] = rr.score;
        }
    }

    return res;
}

std::vector<RadialLocalizationRow> computeRadialLocalization(
    const ImageF32& img,
    const LabelImageI32& labels,
    Point2f center,
    bool use_center,
    bool subtract_min) {
    std::vector<RadialLocalizationRow> out;
    if (img.empty() || labels.empty()) return out;
    if (img.width != labels.width || img.height != labels.height) return out;
    const int w = img.width;
    const int h = img.height;

    struct Accum {
        int area = 0;
        double min_v = std::numeric_limits<double>::infinity();
        double sum_x = 0.0;
        double sum_y = 0.0;
        double sum_w = 0.0;
        double sum_wx = 0.0;
        double sum_wy = 0.0;
        double sum_r2_mask = 0.0;
        double sum_r2_sig = 0.0;
    };
    std::unordered_map<int, Accum> acc_map;

    // Pass 1: find per-label min intensity and geometric centroid
    for (int y = 0; y < h; ++y) {
        const float* irow = img.row(y);
        const int32_t* lrow = labels.row(y);
        for (int x = 0; x < w; ++x) {
            const int id = lrow[x];
            if (id <= 0) continue;
            const float v = irow[x];
            if (!std::isfinite(v)) continue;
            auto& a = acc_map[id];
            a.area += 1;
            a.sum_x += static_cast<double>(x);
            a.sum_y += static_cast<double>(y);
            if (static_cast<double>(v) < a.min_v) a.min_v = static_cast<double>(v);
        }
    }
    if (acc_map.empty()) return out;

    // Pass 2: weighted centroid
    for (int y = 0; y < h; ++y) {
        const float* irow = img.row(y);
        const int32_t* lrow = labels.row(y);
        for (int x = 0; x < w; ++x) {
            const int id = lrow[x];
            if (id <= 0) continue;
            const float v = irow[x];
            if (!std::isfinite(v)) continue;
            auto& a = acc_map[id];
            const double wt = subtract_min ? std::max(0.0, static_cast<double>(v) - a.min_v)
                                           : std::max(0.0, static_cast<double>(v));
            a.sum_w += wt;
            a.sum_wx += wt * static_cast<double>(x);
            a.sum_wy += wt * static_cast<double>(y);
        }
    }

    // Pass 3: second moments around reference center (either fixed `center` or each region's own centroid)
    for (int y = 0; y < h; ++y) {
        const float* irow = img.row(y);
        const int32_t* lrow = labels.row(y);
        for (int x = 0; x < w; ++x) {
            const int id = lrow[x];
            if (id <= 0) continue;
            const float v = irow[x];
            if (!std::isfinite(v)) continue;
            auto& a = acc_map[id];
            if (a.area <= 0) continue;
            const double cx_m = use_center ? static_cast<double>(center.x) : (a.sum_x / static_cast<double>(a.area));
            const double cy_m = use_center ? static_cast<double>(center.y) : (a.sum_y / static_cast<double>(a.area));
            const double cx_s = use_center ? static_cast<double>(center.x)
                                           : (a.sum_w > 1e-12 ? (a.sum_wx / a.sum_w) : cx_m);
            const double cy_s = use_center ? static_cast<double>(center.y)
                                           : (a.sum_w > 1e-12 ? (a.sum_wy / a.sum_w) : cy_m);
            const double dx_m = static_cast<double>(x) - cx_m;
            const double dy_m = static_cast<double>(y) - cy_m;
            const double dx_s = static_cast<double>(x) - cx_s;
            const double dy_s = static_cast<double>(y) - cy_s;
            const double wt = subtract_min ? std::max(0.0, static_cast<double>(v) - a.min_v)
                                           : std::max(0.0, static_cast<double>(v));
            a.sum_r2_mask += dx_m * dx_m + dy_m * dy_m;
            a.sum_r2_sig += wt * (dx_s * dx_s + dy_s * dy_s);
        }
    }

    std::vector<int> ids;
    ids.reserve(acc_map.size());
    for (const auto& kv : acc_map) ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());

    out.reserve(ids.size());
    for (int id : ids) {
        const auto& a = acc_map[id];
        if (a.area <= 0) continue;
        RadialLocalizationRow row;
        row.label_id = id;
        row.area = a.area;
        row.centroid_x = static_cast<float>(a.sum_x / static_cast<double>(a.area));
        row.centroid_y = static_cast<float>(a.sum_y / static_cast<double>(a.area));
        row.weighted_cx = (a.sum_w > 1e-12) ? static_cast<float>(a.sum_wx / a.sum_w) : row.centroid_x;
        row.weighted_cy = (a.sum_w > 1e-12) ? static_cast<float>(a.sum_wy / a.sum_w) : row.centroid_y;
        const double rog2_m = a.sum_r2_mask / static_cast<double>(a.area);
        const double rog2_s = (a.sum_w > 1e-12) ? (a.sum_r2_sig / a.sum_w) : rog2_m;
        row.rog2_mask = static_cast<float>(rog2_m);
        row.rog2_signal = static_cast<float>(rog2_s);
        row.radial_localization = (rog2_m > 1e-12) ? static_cast<float>(rog2_s / rog2_m) : 1.0f;
        out.push_back(row);
    }

    return out;
}

} // namespace tools
} // namespace fia
