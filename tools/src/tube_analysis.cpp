#include "fia/tools/tube_analysis.hpp"

#include "fia/tools/background.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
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

// Linear-interpolated quantile matching R's type = 7 default quantile().
double quantileType7Sorted(const std::vector<double>& sorted, double p) {
    const size_t n = sorted.size();
    if (n == 0) return 0.0;
    if (n == 1 || p <= 0.0) return sorted.front();
    if (p >= 1.0) return sorted.back();
    const double idx = p * static_cast<double>(n - 1);
    const size_t lo = static_cast<size_t>(std::floor(idx));
    const size_t hi = std::min(lo + 1, n - 1);
    const double frac = idx - static_cast<double>(lo);
    return sorted[lo] * (1.0 - frac) + sorted[hi] * frac;
}

double exactMad(const std::vector<double>& vals, double med) {
    if (vals.empty()) return 0.0;
    std::vector<double> abs_dev(vals.size());
    for (size_t i = 0; i < vals.size(); ++i) {
        abs_dev[i] = std::abs(vals[i] - med);
    }
    return 1.4826 * exactMedianInPlace(abs_dev);
}

} // namespace

ExteriorStatsResult computeExteriorRingStats(const ImageF32& img,
                                             float cx,
                                             float cy,
                                             float radius,
                                             float ext_gap_px,
                                             float ext_width_px) {
    ExteriorStatsResult out;
    if (img.empty()) return out;

    const int w = img.width;
    const int h = img.height;
    out.mask = MaskU8(w, h, 0);

    const double r1 = static_cast<double>(radius) + static_cast<double>(ext_gap_px);
    const double r2 = r1 + static_cast<double>(ext_width_px);
    const double r1_sq = r1 * r1;
    const double r2_sq = r2 * r2;
    const double cx_d = static_cast<double>(cx);
    const double cy_d = static_cast<double>(cy);

    std::vector<double> vals;
    vals.reserve(static_cast<size_t>(w) * static_cast<size_t>(h) / 8);

    for (int y = 0; y < h; ++y) {
        const double dy = static_cast<double>(y) - cy_d;
        const double dy2 = dy * dy;
        const float* img_row = img.row(y);
        uint8_t* m_row = out.mask.row(y);
        for (int x = 0; x < w; ++x) {
            const double dx = static_cast<double>(x) - cx_d;
            const double rr2 = dx * dx + dy2;
            if (rr2 >= r1_sq && rr2 <= r2_sq) {
                m_row[x] = 1;
                const float fv = img_row[x];
                if (std::isfinite(fv)) vals.push_back(static_cast<double>(fv));
            }
        }
    }

    if (vals.size() < 10) {
        vals.clear();
        vals.reserve(img.size());
        for (float fv : img.data) {
            if (std::isfinite(fv)) vals.push_back(static_cast<double>(fv));
        }
    }
    if (vals.empty()) return out;

    std::vector<double> tmp = vals;
    const double med = exactMedianInPlace(tmp);
    double md = exactMad(vals, med);
    if (!std::isfinite(md) || md <= 0.0) {
        std::sort(vals.begin(), vals.end());
        const double q25 = quantileType7Sorted(vals, 0.25);
        const double q75 = quantileType7Sorted(vals, 0.75);
        md = std::max((q75 - q25) / 1.349, 1e-6);
    }

    out.median = static_cast<float>(med);
    out.mad = static_cast<float>(md);
    return out;
}

WallEvidenceResult computeWallEvidenceMap(const ImageF32& img,
                                          float cx,
                                          float cy,
                                          float radius,
                                          const WallEvidenceConfig& cfg) {
    WallEvidenceResult out;
    if (img.empty() || !std::isfinite(radius) || radius <= 0.0f) return out;

    const int w = img.width;
    const int h = img.height;
    const float r_in_px = (cfg.r_in_px >= 0.0f && std::isfinite(cfg.r_in_px))
                              ? cfg.r_in_px
                              : (cfg.r_in_frac * radius);
    const float r_out_px = (cfg.r_out_px >= 0.0f && std::isfinite(cfg.r_out_px))
                               ? cfg.r_out_px
                               : (cfg.r_out_frac * radius);
    const float floor_soft_mad = (cfg.floor_soft_mad >= 0.0f && std::isfinite(cfg.floor_soft_mad))
                                     ? cfg.floor_soft_mad
                                     : std::max(0.6f * cfg.floor_mad_mult, 0.75f);

    ExteriorStatsResult ext = computeExteriorRingStats(
        img, cx, cy, radius, cfg.ext_gap_frac * radius, cfg.ext_width_frac * radius);

    // Compute local SD via C++ variance filter (strictly positive-affine exposure-invariant)
    VarianceWeightsResult vw = computeVarianceWeights(img, cfg.var_radius, cfg.var_scale, true);
    const ImageF32& sd_img = vw.local_sd;

    // Lorentzian-weighted robust noise stats on non-zero local SD:
    // exterior ring first -> widen to full image if <16 non-zero SD pixels -> flat guard.
    RobustSdStats rs = estimateRobustSdStats(sd_img, &ext.mask, cfg.sd_outlier_k, cfg.sd_min_rel_scale);
    if (rs.count > 0 && rs.source == "mask_weighted") {
        rs.source = "exterior_weighted";
    }
    if (rs.count == 0) {
        rs = estimateRobustSdStats(sd_img, nullptr, cfg.sd_outlier_k, cfg.sd_min_rel_scale);
    }
    if (rs.count == 0) {
        rs.mode = 0.0f;
        rs.scale = 1.0f;
        rs.source = "flat";
    }

    out.var_weights = ImageF32(w, h, 1e-7f);
    out.above_bg = ImageF32(w, h, 0.0f);
    out.wall_map = ImageF32(w, h, 0.0f);

    const double inv_sig = 1.0 / std::max(1e-6, static_cast<double>(rs.scale));
    const double mu = static_cast<double>(rs.mode);
    const double p = static_cast<double>(cfg.var_scale);
    const bool linear_p = (std::abs(p - 1.0) < 1e-6);

    const double i_floor = static_cast<double>(ext.median) + static_cast<double>(cfg.floor_mad_mult) * static_cast<double>(ext.mad);
    const double i_scale = std::max(static_cast<double>(floor_soft_mad) * static_cast<double>(ext.mad), 1e-6);
    const double inv_i_scale = 1.0 / i_scale;

    const double r_in_sq = static_cast<double>(r_in_px) * static_cast<double>(r_in_px);
    const double r_out_sq = static_cast<double>(r_out_px) * static_cast<double>(r_out_px);
    const double cx_d = static_cast<double>(cx);
    const double cy_d = static_cast<double>(cy);

    for (int y = 0; y < h; ++y) {
        const double dy = static_cast<double>(y) - cy_d;
        const double dy2 = dy * dy;
        const float* img_row = img.row(y);
        const float* sd_row = sd_img.row(y);
        float* w_row = out.var_weights.row(y);
        float* a_row = out.above_bg.row(y);
        float* wm_row = out.wall_map.row(y);
        for (int x = 0; x < w; ++x) {
            const float sd = sd_row[x];
            double wv = 1e-7;
            if (std::isfinite(sd) && sd > 0.0f) {
                const double z_sd = std::abs(static_cast<double>(sd) - mu) * inv_sig;
                const double denom = 1.0 + (linear_p ? z_sd : std::pow(z_sd, p));
                wv = 1.0 / denom;
                if (!std::isfinite(wv) || wv < 1e-7) wv = 1e-7;
                else if (wv > 1.0) wv = 1.0;
            }
            w_row[x] = static_cast<float>(wv);

            const double z_bg = std::max(-40.0, std::min(40.0, (static_cast<double>(img_row[x]) - i_floor) * inv_i_scale));
            const double av = 1.0 / (1.0 + std::exp(-z_bg));
            a_row[x] = static_cast<float>(av);

            const double dx = static_cast<double>(x) - cx_d;
            const double rr2 = dx * dx + dy2;
            wm_row[x] = (rr2 >= r_in_sq && rr2 <= r_out_sq) ? static_cast<float>(wv * av) : 0.0f;
        }
    }

    out.ext_mask = std::move(ext.mask);
    out.ext_median = ext.median;
    out.ext_mad = ext.mad;
    out.sd_mode = rs.mode;
    out.sd_scale = rs.scale;
    out.sd_source = std::move(rs.source);
    out.r_in_px = r_in_px;
    out.r_out_px = r_out_px;
    return out;
}

} // namespace tools
} // namespace fia
