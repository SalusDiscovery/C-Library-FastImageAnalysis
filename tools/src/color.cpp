#include "fia/tools/color.hpp"
#include "fia/tools/background.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/param_checks_autogen.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace fia {
namespace tools {

namespace {

inline float readChannelPixel(const uint8_t* row_ptr, int x, PixelFormat fmt, ChannelMode mode) {
    if (fmt == PixelFormat::Gray8) {
        return static_cast<float>(row_ptr[x]);
    }
    if (fmt == PixelFormat::GrayF32) {
        const float* frow = reinterpret_cast<const float*>(row_ptr);
        return frow[x];
    }

    float r = 0.0f, g = 0.0f, b = 0.0f;
    if (fmt == PixelFormat::RGB8) {
        const uint8_t* p = row_ptr + x * 3;
        r = static_cast<float>(p[0]);
        g = static_cast<float>(p[1]);
        b = static_cast<float>(p[2]);
    } else if (fmt == PixelFormat::RGBA8) {
        const uint8_t* p = row_ptr + x * 4;
        r = static_cast<float>(p[0]);
        g = static_cast<float>(p[1]);
        b = static_cast<float>(p[2]);
    } else if (fmt == PixelFormat::BGRA8) {
        const uint8_t* p = row_ptr + x * 4;
        b = static_cast<float>(p[0]);
        g = static_cast<float>(p[1]);
        r = static_cast<float>(p[2]);
    }

    switch (mode) {
        case ChannelMode::Red:          return r;
        case ChannelMode::Green:        return g;
        case ChannelMode::Blue:         return b;
        case ChannelMode::Luma:         return 0.2126f * r + 0.7152f * g + 0.0722f * b;
        case ChannelMode::GreenOverRed: return g / (r > 1.0f ? r : 1.0f);
        case ChannelMode::RedOverGreen: return r / (g > 1.0f ? g : 1.0f);
    }
    return g;
}

} // namespace

ImageF32 extractChannel(const ImageView& src,
                        ChannelMode mode,
                        Rect roi,
                        int rotate_cw_deg) {
    if (src.empty()) return {};

    ImageView view = roi.empty() ? src : src.subview(roi);
    if (view.empty()) return {};

    int rot = ((rotate_cw_deg % 360) + 360) % 360;
    if (rot != 0 && rot != 90 && rot != 180 && rot != 270) {
        rot = 0;
    }

    const int sw = view.width;
    const int sh = view.height;
    const int stride = view.effectiveStride();
    const bool swap_wh = (rot == 90 || rot == 270);
    ImageF32 dst(swap_wh ? sh : sw, swap_wh ? sw : sh);

    if (rot == 0) {
        for (int y = 0; y < sh; ++y) {
            const uint8_t* srow = view.data + static_cast<size_t>(y) * stride;
            float* drow = dst.row(y);
            for (int x = 0; x < sw; ++x) {
                drow[x] = readChannelPixel(srow, x, view.format, mode);
            }
        }
    } else if (rot == 90) {
        for (int y = 0; y < sh; ++y) {
            const uint8_t* srow = view.data + static_cast<size_t>(y) * stride;
            const int dx = sh - 1 - y;
            for (int x = 0; x < sw; ++x) {
                dst.at(dx, x) = readChannelPixel(srow, x, view.format, mode);
            }
        }
    } else if (rot == 180) {
        for (int y = 0; y < sh; ++y) {
            const uint8_t* srow = view.data + static_cast<size_t>(y) * stride;
            float* drow = dst.row(sh - 1 - y);
            for (int x = 0; x < sw; ++x) {
                drow[sw - 1 - x] = readChannelPixel(srow, x, view.format, mode);
            }
        }
    } else { // 270 CW (90 CCW)
        for (int y = 0; y < sh; ++y) {
            const uint8_t* srow = view.data + static_cast<size_t>(y) * stride;
            for (int x = 0; x < sw; ++x) {
                dst.at(y, sw - 1 - x) = readChannelPixel(srow, x, view.format, mode);
            }
        }
    }

    return dst;
}

float sampleBilinear(const ImageF32& img, float x, float y,
                     bool clamp_border, float border_val) {
    if (img.empty()) return border_val;
    const int w = img.width;
    const int h = img.height;

    if (!clamp_border) {
        if (x < 0.0f || y < 0.0f || x > static_cast<float>(w - 1) || y > static_cast<float>(h - 1)) {
            return border_val;
        }
    } else {
        if (x < 0.0f) x = 0.0f;
        if (y < 0.0f) y = 0.0f;
        if (x > static_cast<float>(w - 1)) x = static_cast<float>(w - 1);
        if (y > static_cast<float>(h - 1)) y = static_cast<float>(h - 1);
    }

    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = (x0 + 1 < w) ? (x0 + 1) : (w - 1);
    const int y1 = (y0 + 1 < h) ? (y0 + 1) : (h - 1);
    const float fx = x - static_cast<float>(x0);
    const float fy = y - static_cast<float>(y0);

    const float* r0 = img.row(y0);
    const float* r1 = img.row(y1);
    const float top = r0[x0] * (1.0f - fx) + r0[x1] * fx;
    const float bot = r1[x0] * (1.0f - fx) + r1[x1] * fx;
    return top * (1.0f - fy) + bot * fy;
}

ImageF32 sampleOrientedPatch(const ImageF32& src,
                             Point2f center,
                             float angle_deg,
                             int out_w,
                             int out_h,
                             float src_step_x,
                             float src_step_y,
                             bool clamp_border,
                             float border_val) {
    if (src.empty() || !validate_sampleOrientedPatch(out_w, out_h, src_step_x, src_step_y)) return {};

    ImageF32 dst(out_w, out_h);
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    const float rad = angle_deg * kDegToRad;
    const float ca = std::cos(rad);
    const float sa = std::sin(rad);

    // Axis basis in image coordinates (+x right, +y down; positive angle = clockwise)
    const float ux = ca * src_step_x;
    const float uy = sa * src_step_x;
    const float vx = -sa * src_step_y;
    const float vy = ca * src_step_y;

    const float half_w = 0.5f * static_cast<float>(out_w - 1);
    const float half_h = 0.5f * static_cast<float>(out_h - 1);

    for (int py = 0; py < out_h; ++py) {
        const float dy = static_cast<float>(py) - half_h;
        const float base_x = center.x + dy * vx - half_w * ux;
        const float base_y = center.y + dy * vy - half_w * uy;
        float* drow = dst.row(py);
        for (int px = 0; px < out_w; ++px) {
            const float sx = base_x + static_cast<float>(px) * ux;
            const float sy = base_y + static_cast<float>(px) * uy;
            drow[px] = sampleBilinear(src, sx, sy, clamp_border, border_val);
        }
    }
    return dst;
}

ImageF32 downsampleArea(const ImageF32& src, int factor) {
    if (src.empty() || !validate_downsampleArea(factor)) return {};
    if (factor <= 1) return src;

    const int dw = src.width / factor;
    const int dh = src.height / factor;
    if (dw <= 0 || dh <= 0) return src;

    ImageF32 dst(dw, dh);
    const float inv_area = 1.0f / static_cast<float>(factor * factor);
    for (int y = 0; y < dh; ++y) {
        float* drow = dst.row(y);
        const int sy0 = y * factor;
        for (int x = 0; x < dw; ++x) {
            const int sx0 = x * factor;
            float sum = 0.0f;
            for (int ky = 0; ky < factor; ++ky) {
                const float* srow = src.row(sy0 + ky) + sx0;
                for (int kx = 0; kx < factor; ++kx) {
                    sum += srow[kx];
                }
            }
            drow[x] = sum * inv_area;
        }
    }
    return dst;
}

ImageF32 downsampleToMaxDim(const ImageF32& src, int max_dim, float& out_scale) {
    if (src.empty() || !validate_downsampleToMaxDim(max_dim)) {
        out_scale = 1.0f;
        return src;
    }
    const int cur_max = std::max(src.width, src.height);
    if (cur_max <= max_dim) {
        out_scale = 1.0f;
        return src;
    }
    // Use integer box factor when close, otherwise exact fractional area averaging
    const float scale = static_cast<float>(max_dim) / static_cast<float>(cur_max);
    const int dw = std::max(1, static_cast<int>(std::round(src.width * scale)));
    const int dh = std::max(1, static_cast<int>(std::round(src.height * scale)));
    out_scale = static_cast<float>(dw) / static_cast<float>(src.width);

    ImageF32 dst(dw, dh);
    const float rx = static_cast<float>(src.width) / static_cast<float>(dw);
    const float ry = static_cast<float>(src.height) / static_cast<float>(dh);

    for (int y = 0; y < dh; ++y) {
        const int sy0 = static_cast<int>(std::floor(y * ry));
        const int sy1 = std::min(src.height, std::max(sy0 + 1, static_cast<int>(std::ceil((y + 1) * ry))));
        float* drow = dst.row(y);
        for (int x = 0; x < dw; ++x) {
            const int sx0 = static_cast<int>(std::floor(x * rx));
            const int sx1 = std::min(src.width, std::max(sx0 + 1, static_cast<int>(std::ceil((x + 1) * rx))));
            float sum = 0.0f;
            int count = 0;
            for (int sy = sy0; sy < sy1; ++sy) {
                const float* srow = src.row(sy);
                for (int sx = sx0; sx < sx1; ++sx) {
                    sum += srow[sx];
                    ++count;
                }
            }
            drow[x] = count > 0 ? (sum / static_cast<float>(count)) : 0.0f;
        }
    }
    return dst;
}

float computeLaplacianVariance(const ImageF32& img, Rect roi) {
    if (img.width < 3 || img.height < 3) return 0.0f;

    int x0 = roi.empty() ? 1 : std::max(1, roi.x);
    int y0 = roi.empty() ? 1 : std::max(1, roi.y);
    int x1 = roi.empty() ? (img.width - 1) : std::min(img.width - 1, roi.x + roi.width);
    int y1 = roi.empty() ? (img.height - 1) : std::min(img.height - 1, roi.y + roi.height);
    if (x1 <= x0 || y1 <= y0) return 0.0f;

    double sum = 0.0;
    double sum_sq = 0.0;
    int64_t count = 0;

    for (int y = y0; y < y1; ++y) {
        const float* r_up = img.row(y - 1);
        const float* r_mid = img.row(y);
        const float* r_dn = img.row(y + 1);
        for (int x = x0; x < x1; ++x) {
            const double lap = static_cast<double>(r_up[x]) + static_cast<double>(r_dn[x]) +
                               static_cast<double>(r_mid[x - 1]) + static_cast<double>(r_mid[x + 1]) -
                               4.0 * static_cast<double>(r_mid[x]);
            sum += lap;
            sum_sq += lap * lap;
            ++count;
        }
    }
    if (count <= 1) return 0.0f;
    const double mean = sum / static_cast<double>(count);
    const double var = (sum_sq / static_cast<double>(count)) - mean * mean;
    return var > 0.0 ? static_cast<float>(var) : 0.0f;
}

namespace {

// Linearly interpolated sample quantile matching R's type = 7 quantile() in O(N) average time.
double quantileType7(std::vector<double> vals, double p) {
    const size_t n = vals.size();
    if (n == 0) return 0.0;
    if (n == 1 || p <= 0.0) return *std::min_element(vals.begin(), vals.end());
    if (p >= 1.0) return *std::max_element(vals.begin(), vals.end());
    const double idx = p * static_cast<double>(n - 1);
    const size_t lo = static_cast<size_t>(std::floor(idx));
    const size_t hi = std::min(lo + 1, n - 1);
    std::nth_element(vals.begin(), vals.begin() + static_cast<ptrdiff_t>(lo), vals.end());
    const double v_lo = vals[lo];
    if (hi == lo) return v_lo;
    const double v_hi = *std::min_element(vals.begin() + static_cast<ptrdiff_t>(hi), vals.end());
    const double frac = idx - static_cast<double>(lo);
    return v_lo * (1.0 - frac) + v_hi * frac;
}

} // namespace

FocusResult measureFocus(const ImageF32& img,
                         const MaskU8* region_mask,
                         const MaskU8* noise_mask,
                         float noise_radius,
                         float min_snr) {
    FocusResult out;
    if (img.width < 3 || img.height < 3) return out;
    if (!validate_measureFocus(noise_radius, min_snr)) return out;

    const int w = img.width;
    const int h = img.height;
    const float sigma = (noise_radius > 0.0f) ? (0.4f * noise_radius) : 0.0f;
    GradientField2D gf = computeGradientField2D(img, sigma);
    if (gf.empty()) return out;

    ImageF32 gmag(w, h, 0.0f);
    for (int y = 1; y < h - 1; ++y) {
        const float* rx = gf.gx.row(y);
        const float* ry = gf.gy.row(y);
        float* gm = gmag.row(y);
        for (int x = 1; x < w - 1; ++x) {
            const float mag = std::hypot(rx[x], ry[x]);
            gm[x] = std::isfinite(mag) ? mag : 0.0f;
        }
    }

    const BackgroundNoiseResult bn = estimateBackgroundNoise(
        gmag, noise_mask, &img, /*bg_radius=*/25.0f, /*bg_pct=*/5.0f, /*noise_k=*/1.5f);
    const double noise_floor = (bn.source == "flat" || !std::isfinite(bn.floor))
                                   ? 0.0
                                   : static_cast<double>(bn.floor);

    const bool has_region = (region_mask != nullptr && !region_mask->empty() &&
                             region_mask->width == w && region_mask->height == h);
    const bool use_auto_bg = (!has_region && !bn.bg_mask.empty() &&
                              bn.bg_mask.width == w && bn.bg_mask.height == h);

    std::vector<double> iv;
    std::vector<double> gv;
    const size_t approx_n = static_cast<size_t>(w - 2) * static_cast<size_t>(h - 2);
    iv.reserve(has_region ? approx_n / 2 : approx_n);
    gv.reserve(has_region ? approx_n / 2 : approx_n);

    for (int y = 1; y < h - 1; ++y) {
        const float* ir = img.row(y);
        const float* gr = gmag.row(y);
        const uint8_t* rm = has_region ? region_mask->row(y) : nullptr;
        const uint8_t* bm = use_auto_bg ? bn.bg_mask.row(y) : nullptr;
        for (int x = 1; x < w - 1; ++x) {
            if (has_region && rm[x] == 0) continue;
            if (use_auto_bg && bm[x] != 0) continue;
            const float v = ir[x];
            const float g = gr[x];
            if (std::isfinite(v) && std::isfinite(g)) {
                iv.push_back(static_cast<double>(v));
                gv.push_back(static_cast<double>(g));
            }
        }
    }

    if (iv.size() < 32) return out;

    const double i05 = quantileType7(iv, 0.05);
    const double i99 = quantileType7(iv, 0.99);
    const double in_dyn = i99 - i05;
    if (!std::isfinite(in_dyn) || in_dyn <= 1e-6) return out;

    // Top-edge gradient SNR (mean over [q95, q99.5] divided by background gradient noise floor)
    const double g95 = quantileType7(gv, 0.95);
    const double g995 = quantileType7(gv, 0.995);
    double top_sum = 0.0;
    size_t top_cnt = 0;
    for (double g : gv) {
        if (g >= g95 && g <= g995) {
            top_sum += g;
            ++top_cnt;
        }
    }
    const double g_top = (top_cnt > 0) ? (top_sum / static_cast<double>(top_cnt)) : g95;
    const double snr = (noise_floor > 1e-6) ? (g_top / noise_floor) : ((g_top > 0.0) ? 100.0 : 0.0);

    // Contrast-normalized, noise-cleaned gradient vector u (units: 1/px, strictly I -> a*I + b invariant)
    const double inv_dyn = 1.0 / in_dyn;
    std::vector<double> u(gv.size());
    for (size_t i = 0; i < gv.size(); ++i) {
        const double d = gv[i] - noise_floor;
        u[i] = (d > 0.0) ? (d * inv_dyn) : 0.0;
    }

    // Lowest histogram mode of u over [0, q99.5(u)] with 64 bins
    const double u995 = quantileType7(u, 0.995);
    double u_mode = 0.0;
    if (u995 > 0.0) {
        constexpr int kBins = 64;
        std::array<int, kBins> counts{};
        const double inv_bw = static_cast<double>(kBins) / u995;
        for (double val : u) {
            if (val <= u995) {
                int bin = static_cast<int>(val * inv_bw);
                if (bin >= kBins) bin = kBins - 1;
                if (bin < 0) bin = 0;
                ++counts[static_cast<size_t>(bin)];
            }
        }
        int best_bin = 0;
        for (int b = 1; b < kBins; ++b) {
            if (counts[static_cast<size_t>(b)] > counts[static_cast<size_t>(best_bin)]) {
                best_bin = b;
            }
        }
        u_mode = (static_cast<double>(best_bin) + 0.5) * (u995 / static_cast<double>(kBins));
    }

    double m2_sum = 0.0;
    for (double val : u) {
        const double d = val - u_mode;
        m2_sum += d * d;
    }
    const double focus = std::sqrt(m2_sum / static_cast<double>(u.size()));

    out.focus = std::isfinite(focus) ? static_cast<float>(focus) : 0.0f;
    out.snr = std::isfinite(snr) ? static_cast<float>(snr) : 0.0f;
    out.low_signal = (out.snr < min_snr);
    return out;
}

float computeSaturationFraction(const ImageF32& img, float thresh, Rect roi) {
    if (img.empty()) return 0.0f;

    int x0 = roi.empty() ? 0 : std::max(0, roi.x);
    int y0 = roi.empty() ? 0 : std::max(0, roi.y);
    int x1 = roi.empty() ? img.width : std::min(img.width, roi.x + roi.width);
    int y1 = roi.empty() ? img.height : std::min(img.height, roi.y + roi.height);
    if (x1 <= x0 || y1 <= y0) return 0.0f;

    int64_t sat = 0;
    int64_t total = 0;
    for (int y = y0; y < y1; ++y) {
        const float* row = img.row(y);
        for (int x = x0; x < x1; ++x) {
            if (row[x] >= thresh) ++sat;
            ++total;
        }
    }
    return total > 0 ? static_cast<float>(static_cast<double>(sat) / static_cast<double>(total)) : 0.0f;
}

} // namespace tools
} // namespace fia
