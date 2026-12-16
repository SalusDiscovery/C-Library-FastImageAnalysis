#include "fia/computers/lfa_computer.hpp"

#include "fia/tools/edge_snap.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/geometry.hpp"
#include "fia/tools/signal.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <sstream>

namespace fia {
namespace computers {

namespace {

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline int clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

void appendNum(std::string& out, double val, int decimals = 3) {
    if (!std::isfinite(val)) {
        out += "null";
        return;
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, val);
    std::string s(buf);
    if (decimals > 0 && s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    out += s;
}

// Minimal zero-dependency flat-JSON value extractors for hot-reloading LfaConfig parameters
bool findJsonNumber(std::string_view json, std::string_view key, double& out_val) {
    std::string pat = "\"" + std::string(key) + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string_view::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string_view::npos) return false;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\n' || json[pos] == '\r')) ++pos;
    if (pos >= json.size()) return false;
    char* endptr = nullptr;
    std::string tail(json.substr(pos, std::min<size_t>(48, json.size() - pos)));
    double v = std::strtod(tail.c_str(), &endptr);
    if (endptr == tail.c_str()) return false;
    out_val = v;
    return true;
}

bool findJsonBool(std::string_view json, std::string_view key, bool& out_val) {
    std::string pat = "\"" + std::string(key) + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string_view::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string_view::npos) return false;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (json.substr(pos, 4) == "true") { out_val = true; return true; }
    if (json.substr(pos, 5) == "false") { out_val = false; return true; }
    return false;
}

bool findJsonString(std::string_view json, std::string_view key, std::string& out_val) {
    std::string pat = "\"" + std::string(key) + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string_view::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string_view::npos) return false;
    pos = json.find('"', pos + 1);
    if (pos == std::string_view::npos) return false;
    size_t end = json.find('"', pos + 1);
    if (end == std::string_view::npos) return false;
    out_val = std::string(json.substr(pos + 1, end - pos - 1));
    return true;
}

// Find sub-pixel rising edge (left/top) and falling edge (right/bottom) via 1D derivative extrema.
// Completely invariant to lighting gradients and exposure scaling!
bool findSubpixelEdgesByGradient(const std::vector<float>& prof,
                                 float& out_rise_idx,
                                 float& out_fall_idx,
                                 float& out_edge_sharpness) {
    const int n = static_cast<int>(prof.size());
    if (n < 12) return false;

    // Gentle pre-smooth to suppress CMOS read noise before taking derivative
    auto smooth = tools::rollGaussian1D(prof, 1.5f);
    auto grad = tools::derivative1D(smooth);

    const int mid = n / 2;
    const int margin = 3;

    // Rising edge in [margin .. mid]
    int best_rise = margin;
    float max_g = -std::numeric_limits<float>::infinity();
    for (int i = margin; i < mid; ++i) {
        if (grad[static_cast<size_t>(i)] > max_g) {
            max_g = grad[static_cast<size_t>(i)];
            best_rise = i;
        }
    }

    // Falling edge in [mid .. n - 1 - margin]
    int best_fall = mid;
    float min_g = std::numeric_limits<float>::infinity();
    for (int i = mid; i < n - margin; ++i) {
        if (grad[static_cast<size_t>(i)] < min_g) {
            min_g = grad[static_cast<size_t>(i)];
            best_fall = i;
        }
    }

    // Contrast check
    const auto mm = std::minmax_element(smooth.begin(), smooth.end());
    const float contrast = *mm.second - *mm.first;
    if (contrast < 12.0f || max_g <= 1.0f || min_g >= -1.0f) return false;

    auto pk_rise = tools::refinePeakParabolic1D(grad, best_rise);
    std::vector<float> neg_grad(grad.size());
    for (size_t i = 0; i < grad.size(); ++i) neg_grad[i] = -grad[i];
    auto pk_fall = tools::refinePeakParabolic1D(neg_grad, best_fall);

    out_rise_idx = pk_rise.sub_index;
    out_fall_idx = pk_fall.sub_index;

    // Exposure-invariant edge sharpness: average peak gradient normalized by total step contrast
    // Sharp ~1.5px optical edge => ~0.25..0.45; heavily blurred edge => < 0.08
    out_edge_sharpness = 0.5f * (pk_rise.value + pk_fall.value) / std::max(1.0f, contrast);
    return (out_fall_idx > out_rise_idx + 6.0f);
}

// Bilinear sampler with clamped edges for fast local oriented patch probing.
float sampleBilinearClamped(const ImageF32& img, float fx, float fy) {
    const int w = img.width;
    const int h = img.height;
    if (w <= 0 || h <= 0) return 0.0f;
    fx = clampf(fx, 0.0f, static_cast<float>(w - 1));
    fy = clampf(fy, 0.0f, static_cast<float>(h - 1));
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const int x1 = std::min(x0 + 1, w - 1);
    const int y1 = std::min(y0 + 1, h - 1);
    const float ax = fx - static_cast<float>(x0);
    const float ay = fy - static_cast<float>(y0);
    const float v00 = img.at(x0, y0);
    const float v10 = img.at(x1, y0);
    const float v01 = img.at(x0, y1);
    const float v11 = img.at(x1, y1);
    return (1.0f - ay) * ((1.0f - ax) * v00 + ax * v10) +
           ay * ((1.0f - ax) * v01 + ax * v11);
}

// Fast single-pass area-averaged RGB downsampling directly from ImageView to <= max_dim.
void downsampleRgbFromView(const ImageView& frame,
                           const Rect& roi,
                           int max_dim,
                           ImageF32& out_r,
                           ImageF32& out_g,
                           ImageF32& out_b,
                           float& out_scale) {
    const int rx = roi.empty() ? 0 : clampi(roi.x, 0, frame.width - 1);
    const int ry = roi.empty() ? 0 : clampi(roi.y, 0, frame.height - 1);
    const int rw = roi.empty() ? frame.width : clampi(roi.width, 1, frame.width - rx);
    const int rh = roi.empty() ? frame.height : clampi(roi.height, 1, frame.height - ry);

    const int long_side = std::max(rw, rh);
    out_scale = (long_side > max_dim) ? (static_cast<float>(max_dim) / static_cast<float>(long_side)) : 1.0f;
    const int dw = std::max(1, static_cast<int>(std::round(static_cast<float>(rw) * out_scale)));
    const int dh = std::max(1, static_cast<int>(std::round(static_cast<float>(rh) * out_scale)));
    out_scale = static_cast<float>(dw) / static_cast<float>(rw);

    out_r = ImageF32(dw, dh, 0.0f);
    out_g = ImageF32(dw, dh, 0.0f);
    out_b = ImageF32(dw, dh, 0.0f);

    const float inv_sx = static_cast<float>(rw) / static_cast<float>(dw);
    const float inv_sy = static_cast<float>(rh) / static_cast<float>(dh);

    int r_off = 0, g_off = 1, b_off = 2, step_px = 4;
    bool is_gray = false;
    bool is_f32 = false;
    switch (frame.format) {
        case PixelFormat::RGBA8: r_off = 0; g_off = 1; b_off = 2; step_px = 4; break;
        case PixelFormat::RGB8:  r_off = 0; g_off = 1; b_off = 2; step_px = 3; break;
        case PixelFormat::BGRA8: r_off = 2; g_off = 1; b_off = 0; step_px = 4; break;
        case PixelFormat::Gray8: is_gray = true; step_px = 1; break;
        case PixelFormat::GrayF32: is_gray = true; is_f32 = true; step_px = 4; break;
    }

    for (int y = 0; y < dh; ++y) {
        const int sy0 = ry + clampi(static_cast<int>(std::floor(static_cast<float>(y) * inv_sy)), 0, rh - 1);
        const int sy1 = ry + clampi(static_cast<int>(std::ceil(static_cast<float>(y + 1) * inv_sy)), sy0 - ry + 1, rh);
        float* dr = out_r.row(y);
        float* dg = out_g.row(y);
        float* db = out_b.row(y);

        for (int x = 0; x < dw; ++x) {
            const int sx0 = rx + clampi(static_cast<int>(std::floor(static_cast<float>(x) * inv_sx)), 0, rw - 1);
            const int sx1 = rx + clampi(static_cast<int>(std::ceil(static_cast<float>(x + 1) * inv_sx)), sx0 - rx + 1, rw);
            double sr = 0.0, sg = 0.0, sb = 0.0;
            int cnt = 0;
            for (int sy = sy0; sy < sy1; ++sy) {
                const uint8_t* row = frame.data + static_cast<size_t>(sy) * static_cast<size_t>(frame.stride_bytes);
                for (int sx = sx0; sx < sx1; ++sx) {
                    const uint8_t* p = row + static_cast<size_t>(sx) * static_cast<size_t>(step_px);
                    if (is_f32) {
                        const float v = *reinterpret_cast<const float*>(p);
                        sr += v; sg += v; sb += v;
                    } else if (is_gray) {
                        const float v = static_cast<float>(p[0]);
                        sr += v; sg += v; sb += v;
                    } else {
                        sr += static_cast<float>(p[r_off]);
                        sg += static_cast<float>(p[g_off]);
                        sb += static_cast<float>(p[b_off]);
                    }
                    ++cnt;
                }
            }
            const float inv_c = (cnt > 0) ? (1.0f / static_cast<float>(cnt)) : 1.0f;
            dr[x] = static_cast<float>(sr) * inv_c;
            dg[x] = static_cast<float>(sg) * inv_c;
            db[x] = static_cast<float>(sb) * inv_c;
        }
    }
}

float normalizeAngle180(float deg) {
    while (deg <= -180.0f) deg += 360.0f;
    while (deg > 180.0f) deg -= 360.0f;
    return deg;
}

float angleDiffMod180(float a, float b) {
    float d = std::fmod(std::abs(a - b), 180.0f);
    return std::min(d, 180.0f - d);
}

float angleDiffMod360(float a, float b) {
    float d = std::fmod(std::abs(a - b), 360.0f);
    return std::min(d, 360.0f - d);
}

struct ViewfinderGuide {
    bool active = false;
    bool portrait = false;
    bool has_control_side_prior = false; // False when SmartFiducial ("calibrated") auto-disables manual control_side
    fia::computers::LfaControlSide effective_control_side = fia::computers::LfaControlSide::Auto;
    float guide_angle_deg = 0.0f; // 0 (Right), 180 (Left), +90 (Bottom), -90 (Top)
    float tick_x = 0.0f;
    float tick_y = 0.0f;
    float axis_x1 = 0.0f, axis_y1 = 0.0f;
    float axis_x2 = 0.0f, axis_y2 = 0.0f;
    float tick_x1 = 0.0f, tick_y1 = 0.0f;
    float tick_x2 = 0.0f, tick_y2 = 0.0f;
    float perim_x = 0.0f, perim_y = 0.0f;
    float perim_w = 0.0f, perim_h = 0.0f;
};

const char* controlSideToString(fia::computers::LfaControlSide s) {
    switch (s) {
        case fia::computers::LfaControlSide::Right:  return "right";
        case fia::computers::LfaControlSide::Left:   return "left";
        case fia::computers::LfaControlSide::Bottom: return "bottom";
        case fia::computers::LfaControlSide::Top:    return "top";
        case fia::computers::LfaControlSide::Auto:
        default:                                     return "auto";
    }
}

fia::computers::LfaControlSide resolveEffectiveControlSide(const fia::computers::LfaConfig& cfg) {
    // In calibrated SmartFiducial mode, manual control_side is auto/disabled:
    // the 4 fiducial marks (3 Red + 1 Gray BR anchor) resolve orientation automatically!
    if (cfg.calibration_mode == fia::computers::LfaCalibrationMode::SmartFiducial) {
        return fia::computers::LfaControlSide::Auto;
    }
    if (cfg.guide_orientation == fia::computers::LfaGuideOrientation::Portrait) {
        if (cfg.control_side == fia::computers::LfaControlSide::Top) {
            return fia::computers::LfaControlSide::Top;
        }
        return fia::computers::LfaControlSide::Bottom; // Portrait default: Control BELOW Test (+90 deg)
    }
    if (cfg.guide_orientation == fia::computers::LfaGuideOrientation::Landscape) {
        if (cfg.control_side == fia::computers::LfaControlSide::Left) {
            return fia::computers::LfaControlSide::Left;
        }
        return fia::computers::LfaControlSide::Right;  // Landscape default: Control on RIGHT (0 deg)
    }
    return cfg.control_side;
}

float controlSideToAngleDeg(fia::computers::LfaControlSide side) {
    switch (side) {
        case fia::computers::LfaControlSide::Left:   return 180.0f;
        case fia::computers::LfaControlSide::Bottom: return 90.0f;
        case fia::computers::LfaControlSide::Top:    return -90.0f;
        case fia::computers::LfaControlSide::Right:
        case fia::computers::LfaControlSide::Auto:
        default:                                     return 0.0f;
    }
}

struct SmartFiducialGuideGeom {
    bool portrait = false;
    float ppm = 0.0f;
    float sq_px = 0.0f;
    float strip_cx = 0.0f;
    float strip_cy = 0.0f;
    float strip_w_px = 0.0f;
    float strip_h_px = 0.0f;
    std::array<fia::Point2f, 4> corners = {}; // [TL, TR, BL, BR] in oriented raw frame px
};

SmartFiducialGuideGeom computeSmartFiducialGuideGeometry(const fia::computers::LfaConfig& cfg, int img_w, int img_h) {
    SmartFiducialGuideGeom g;
    g.portrait = (cfg.guide_orientation == fia::computers::LfaGuideOrientation::Portrait);
    const float fw = static_cast<float>(std::max(1, img_w));
    const float fh = static_cast<float>(std::max(1, img_h));
    const auto& fc = cfg.fiducial_config;
    const float span_l = std::max(4.0f, fc.rect_l_mm + fc.square_mm);
    const float span_w = std::max(4.0f, fc.rect_w_mm + fc.square_mm);
    const float fill = clampf(cfg.fiducial_guide_fill_frac, 0.15f, 0.85f);

    const float max_x = fill * fw;
    const float max_y = fill * fh;
    g.ppm = g.portrait
        ? std::min(max_x / span_w, max_y / span_l)
        : std::min(max_x / span_l, max_y / span_w);
    g.sq_px = fc.square_mm * g.ppm;

    const float cx = 0.5f * fw;
    const float cy = 0.5f * fh;
    const float hl = 0.5f * fc.rect_l_mm;
    const float hw = 0.5f * fc.rect_w_mm;

    // Landscape: +L = +X (right), +W = +Y (down)
    // Portrait : +L = +Y (down toward Control), +W = -X (left) -> +90 deg CW from Landscape
    g.strip_cx = g.portrait ? (cx + fc.offset_w_mm * g.ppm) : (cx - fc.offset_l_mm * g.ppm);
    g.strip_cy = g.portrait ? (cy - fc.offset_l_mm * g.ppm) : (cy - fc.offset_w_mm * g.ppm);
    const float sw_px = cfg.strip_width_mm * g.ppm;
    const float sl_px = cfg.strip_length_mm * g.ppm;
    g.strip_w_px = g.portrait ? sw_px : sl_px;
    g.strip_h_px = g.portrait ? sl_px : sw_px;

    const float rel_l[4] = {-hl, +hl, -hl, +hl};
    const float rel_w[4] = {-hw, -hw, +hw, +hw};
    for (int i = 0; i < 4; ++i) {
        g.corners[static_cast<size_t>(i)] = {
            g.portrait ? (cx - rel_w[i] * g.ppm) : (cx + rel_l[i] * g.ppm),
            g.portrait ? (cy + rel_l[i] * g.ppm) : (cy + rel_w[i] * g.ppm)
        };
    }
    return g;
}

ViewfinderGuide computeViewfinderGuide(const fia::computers::LfaConfig& cfg, int w, int h) {
    ViewfinderGuide g;
    if (cfg.guide_orientation == fia::computers::LfaGuideOrientation::Auto || w <= 0 || h <= 0) {
        return g;
    }
    g.active = true;
    g.portrait = (cfg.guide_orientation == fia::computers::LfaGuideOrientation::Portrait);
    g.effective_control_side = resolveEffectiveControlSide(cfg);
    g.has_control_side_prior = (g.effective_control_side != fia::computers::LfaControlSide::Auto);
    const float fw = static_cast<float>(w - 1);
    const float fh = static_cast<float>(h - 1);
    const float tn = clampf(cfg.guide_tick_norm, 0.15f, 0.85f);

    // Derive physical analysis-zone perimeter from strip_width_mm and Control-anchored spans
    // (exact same formula as fixed_box_from_control: default 14.0 mm Test + 4.0 mm Control = 18.0 x 4.5 mm)
    float max_test_off_mm = 5.0f;
    if (cfg.test_spacing_mode == fia::computers::LfaTestSpacingMode::StripWidthMult) {
        max_test_off_mm = std::max(4.5f, std::abs(cfg.test_offset_strip_mult) * cfg.strip_width_mm);
    } else {
        for (const auto& tl : cfg.test_lines) {
            max_test_off_mm = std::max(max_test_off_mm, std::abs(tl.offset_mm));
        }
    }
    const float want_test_mm = clampf(max_test_off_mm + 9.0f, 13.0f, cfg.strip_length_mm * 0.80f);
    const float want_other_mm = clampf(4.0f, 3.0f, cfg.strip_length_mm * 0.25f);
    const float strip_w_mm = std::max(1.0f, cfg.strip_width_mm);

    float ctrl_len = clampf(cfg.guide_tick_len_frac, 0.01f, 0.40f) * static_cast<float>(w);
    float ppm_guide = ctrl_len / strip_w_mm;
    float len_test = want_test_mm * ppm_guide;
    float len_other = want_other_mm * ppm_guide;

    // Preserve exact physical aspect ratio while preventing clipping on extreme sensor aspect ratios
    const float axis_span = g.portrait ? (0.86f * fh) : (0.86f * fw);
    if (len_test + len_other > axis_span && (len_test + len_other) > 1.0f) {
        const float shrink = axis_span / (len_test + len_other);
        ctrl_len *= shrink;
        len_test *= shrink;
        len_other *= shrink;
    }
    const float tick_half = 0.5f * ctrl_len;

    if (!g.portrait) {
        const bool ctrl_left = (g.effective_control_side == fia::computers::LfaControlSide::Left);
        g.guide_angle_deg = ctrl_left ? 180.0f : 0.0f;
        g.tick_x = (ctrl_left ? (1.0f - tn) : tn) * fw;
        g.tick_y = 0.5f * fh;
        g.axis_x1 = 0.06f * fw; g.axis_y1 = 0.5f * fh;
        g.axis_x2 = 0.94f * fw; g.axis_y2 = 0.5f * fh;
        g.tick_x1 = g.tick_x;   g.tick_y1 = g.tick_y - tick_half;
        g.tick_x2 = g.tick_x;   g.tick_y2 = g.tick_y + tick_half;
        g.perim_x = ctrl_left ? (g.tick_x - len_other) : (g.tick_x - len_test);
        g.perim_y = g.tick_y - tick_half;
        g.perim_w = len_test + len_other;
        g.perim_h = ctrl_len;
    } else {
        // Portrait default: Control BELOW Test (+Y = +90 deg, tn ~ 0.65); optional Top (-90 deg, 1 - tn ~ 0.35)
        const bool ctrl_top = (g.effective_control_side == fia::computers::LfaControlSide::Top);
        g.guide_angle_deg = ctrl_top ? -90.0f : 90.0f;
        g.tick_x = 0.5f * fw;
        g.tick_y = (ctrl_top ? (1.0f - tn) : tn) * fh;
        g.axis_x1 = 0.5f * fw;  g.axis_y1 = 0.06f * fh;
        g.axis_x2 = 0.5f * fw;  g.axis_y2 = 0.94f * fh;
        g.tick_x1 = g.tick_x - tick_half; g.tick_y1 = g.tick_y;
        g.tick_x2 = g.tick_x + tick_half; g.tick_y2 = g.tick_y;
        g.perim_x = g.tick_x - tick_half;
        g.perim_y = ctrl_top ? (g.tick_y - len_other) : (g.tick_y - len_test);
        g.perim_w = ctrl_len;
        g.perim_h = len_other + len_test;
    }
    return g;
}

// Find sub-pixel parallel window/strip edges around expected half-width `half_h_est`
// from the center of a transverse 1D intensity profile. Supports all 3 real-world LFA wall optics:
//   1. Bare strip on dark bench        (Dark-Out / Dark-Out : +grad top, -grad bot)
//   2. Directional-lit cassette window (Dark-Out / Bright-Out)
//   3. Deeply recessed cassette window (Bright-Out / Bright-Out: shaded membrane inside brighter plastic walls!)
bool findWindowWallsByGradient(const std::vector<float>& prof,
                               float half_h_est,
                               float& out_top_idx,
                               float& out_bot_idx,
                               float& out_sharpness) {
    const int n = static_cast<int>(prof.size());
    if (n < 14 || half_h_est < 3.0f) return false;

    auto smooth = tools::rollGaussian1D(prof, 1.5f);
    auto grad = tools::derivative1D(smooth);
    const float mid = 0.5f * static_cast<float>(n - 1);

    const int top_lo = clampi(static_cast<int>(std::floor(mid - 1.32f * half_h_est)), 2, n / 2 - 2);
    const int top_hi = clampi(static_cast<int>(std::ceil(mid - 0.65f * half_h_est)), top_lo + 1, n / 2 - 1);
    const int bot_lo = clampi(static_cast<int>(std::floor(mid + 0.65f * half_h_est)), n / 2, n - 4);
    const int bot_hi = clampi(static_cast<int>(std::ceil(mid + 1.32f * half_h_est)), bot_lo + 1, n - 3);

    int top_pos_i = top_lo, top_neg_i = top_lo;
    float top_pos_g = -1e9f, top_neg_g = 1e9f;
    for (int i = top_lo; i <= top_hi; ++i) {
        const float g = grad[static_cast<size_t>(i)];
        if (g > top_pos_g) { top_pos_g = g; top_pos_i = i; }
        if (g < top_neg_g) { top_neg_g = g; top_neg_i = i; }
    }

    int bot_neg_i = bot_lo, bot_pos_i = bot_lo;
    float bot_neg_g = 1e9f, bot_pos_g = -1e9f;
    for (int i = bot_lo; i <= bot_hi; ++i) {
        const float g = grad[static_cast<size_t>(i)];
        if (g < bot_neg_g) { bot_neg_g = g; bot_neg_i = i; }
        if (g > bot_pos_g) { bot_pos_g = g; bot_pos_i = i; }
    }

    // Choose boundary polarity on each wall:
    //   - Prefer dark-outside whenever a genuine dark wall/shadow gradient is present (>= 2.2)
    //     so we snap to the INNER edge of a dark recessed bevel rather than its outer plastic rim!
    //   - Fall back cleanly to bright-outside for deeply shaded membranes inside brighter plastic walls.
    const float top_dark_mag = std::max(0.0f, top_pos_g);
    const float top_bright_mag = std::max(0.0f, -top_neg_g);
    const float bot_dark_mag = std::max(0.0f, -bot_neg_g);
    const float bot_bright_mag = std::max(0.0f, bot_pos_g);

    const bool top_is_dark = (top_dark_mag >= 2.2f && top_dark_mag >= 0.40f * top_bright_mag) || (top_dark_mag >= top_bright_mag);
    const bool bot_is_dark = (bot_dark_mag >= 2.2f && bot_dark_mag >= 0.40f * bot_bright_mag) || (bot_dark_mag >= bot_bright_mag);
    const float top_mag = top_is_dark ? top_dark_mag : top_bright_mag;
    const float bot_mag = bot_is_dark ? bot_dark_mag : bot_bright_mag;

    if (std::max(top_mag, bot_mag) < 1.5f || std::min(top_mag, bot_mag) < 0.8f) return false;

    const int best_top = top_is_dark ? top_pos_i : top_neg_i;
    const int best_bot = bot_is_dark ? bot_neg_i : bot_pos_i;

    // Interior membrane mean between best_top and best_bot
    float inner_sum = 0.0f;
    int inner_cnt = 0;
    const int in_lo = clampi(best_top + std::max(2, static_cast<int>(0.20f * half_h_est)), 0, n - 1);
    const int in_hi = clampi(best_bot - std::max(2, static_cast<int>(0.20f * half_h_est)), in_lo, n - 1);
    for (int i = in_lo; i <= in_hi; ++i) {
        inner_sum += smooth[static_cast<size_t>(i)];
        ++inner_cnt;
    }
    const float inner_mean = (inner_cnt > 0) ? (inner_sum / static_cast<float>(inner_cnt)) : 0.0f;

    auto stepHeight = [&](int edge_i, bool is_top, bool is_dark) -> float {
        const int span = std::max(3, static_cast<int>(0.45f * half_h_est));
        const int a = is_top ? clampi(edge_i - span, 0, edge_i) : edge_i;
        const int b = is_top ? edge_i : clampi(edge_i + span, edge_i, n - 1);
        float ext = inner_mean;
        for (int i = a; i <= b; ++i) {
            ext = is_dark ? std::min(ext, smooth[static_cast<size_t>(i)])
                          : std::max(ext, smooth[static_cast<size_t>(i)]);
        }
        return is_dark ? (inner_mean - ext) : (ext - inner_mean);
    };

    const float c_top = stepHeight(best_top, true, top_is_dark);
    const float c_bot = stepHeight(best_bot, false, bot_is_dark);
    if (std::max(c_top, c_bot) < 8.0f || std::min(c_top, c_bot) < 3.5f) return false;

    std::vector<float> neg_grad(grad.size());
    for (size_t i = 0; i < grad.size(); ++i) neg_grad[i] = -grad[i];

    auto pk_top = tools::refinePeakParabolic1D(top_is_dark ? grad : neg_grad, best_top);
    auto pk_bot = tools::refinePeakParabolic1D(bot_is_dark ? neg_grad : grad, best_bot);

    out_top_idx = pk_top.sub_index;
    out_bot_idx = pk_bot.sub_index;
    if (out_bot_idx <= out_top_idx + 5.0f) return false;

    const float s_top = pk_top.value / std::max(12.0f, c_top);
    const float s_bot = pk_bot.value / std::max(12.0f, c_bot);
    out_sharpness = 0.5f * (s_top + s_bot);
    return true;
}

struct OutwardEdgeHit {
    bool valid = false;
    float v_mm = 0.0f;
    float sharpness = 0.0f;
    bool is_dark_out = true;
};

// March outward from `seed_i` in direction `dir` (-1 = left, +1 = right) to find the FIRST
// significant strip wall or window cast-shadow boundary, preventing stronger outer bezel rims
// further out from stealing the strip edge!
OutwardEdgeHit findFirstEdgeOutward1D(const std::vector<float>& smooth,
                                      const std::vector<float>& grad,
                                      const std::vector<float>& neg_grad,
                                      int seed_i,
                                      int dir,
                                      float core_mean,
                                      float half_scan_mm,
                                      float dv_mm,
                                      int min_dist_i,
                                      int max_dist_i) {
    OutwardEdgeHit out;
    const int n_v = static_cast<int>(smooth.size());
    if (n_v < 12 || seed_i < 2 || seed_i > n_v - 3) return out;

    const float g_thresh = std::max(1.8f, 0.014f * core_mean);
    const float step_thresh = std::max(8.5f, 0.060f * core_mean);
    const int out_lo = std::max(1, static_cast<int>(std::round(0.15f / dv_mm)));
    const int out_hi = std::max(out_lo + 1, static_cast<int>(std::round(0.55f / dv_mm)));

    for (int d = min_dist_i; d <= max_dist_i; ++d) {
        const int i = seed_i + dir * d;
        if (i < 2 || i > n_v - 3) break;
        const float g_raw = grad[static_cast<size_t>(i)];
        const float g_abs = std::abs(g_raw);
        if (g_abs < g_thresh) continue;
        if (g_abs < std::abs(grad[static_cast<size_t>(i - 1)]) ||
            g_abs < std::abs(grad[static_cast<size_t>(i + 1)])) {
            continue;
        }

        // Polarity: marching left (-1), dark-outside means rising (+grad); marching right (+1), dark-outside means falling (-grad)
        const bool is_dark_out = (dir < 0) ? (g_raw > 0.0f) : (g_raw < 0.0f);

        // Sustained outer-region step check over [0.15 .. 0.55 mm] past peak (rejects dust specks / thin hairlines)
        float ext_sum = 0.0f;
        int ext_cnt = 0;
        for (int k = out_lo; k <= out_hi; ++k) {
            const int j = clampi(i + dir * k, 0, n_v - 1);
            ext_sum += smooth[static_cast<size_t>(j)];
            ++ext_cnt;
        }
        const float ext_mean = ext_sum / static_cast<float>(std::max(1, ext_cnt));
        const float step_h = is_dark_out ? (core_mean - ext_mean) : (ext_mean - core_mean);
        if (step_h < step_thresh) continue;

        auto pk = tools::refinePeakParabolic1D((g_raw >= 0.0f) ? grad : neg_grad, i);
        out.valid = true;
        out.v_mm = -half_scan_mm + pk.sub_index * dv_mm;
        out.sharpness = pk.value / std::max(12.0f, step_h);
        out.is_dark_out = is_dark_out;
        return out;
    }
    return out;
}

struct TransverseSlice1D {
    float u_mm = 0.0f;
    std::vector<float> smooth;
    std::vector<float> grad;
    std::vector<float> neg_grad;
};

// Locate a guaranteed membrane interior seed index on the Q75 transverse profile across central slices.
// Priority 1: fiducial centerline (v = 0) if bounded by valid first edges (handles bright-in-dark & dark-in-bright).
// Priority 2: best bounded flat bright plateau across +/-2.60 mm (handles heavily shifted stickers).
int findMembraneSeedIndex(const std::vector<TransverseSlice1D>& slices,
                          float strip_w_mm,
                          float half_scan_mm,
                          float dv_mm) {
    if (slices.empty() || slices[0].smooth.empty()) return 0;
    const int n_v = static_cast<int>(slices[0].smooth.size());
    const int n_s = static_cast<int>(slices.size());
    const int s_lo = std::max(0, n_s / 2 - 3);
    const int s_hi = std::min(n_s - 1, n_s / 2 + 3);

    std::vector<float> q75_raw(static_cast<size_t>(n_v), 0.0f);
    std::vector<float> col(static_cast<size_t>(s_hi - s_lo + 1), 0.0f);
    for (int vi = 0; vi < n_v; ++vi) {
        for (int si = s_lo; si <= s_hi; ++si) {
            col[static_cast<size_t>(si - s_lo)] = slices[static_cast<size_t>(si)].smooth[static_cast<size_t>(vi)];
        }
        std::sort(col.begin(), col.end());
        const size_t q_idx = static_cast<size_t>(std::floor(0.75 * static_cast<double>(col.size() - 1)));
        q75_raw[static_cast<size_t>(vi)] = col[q_idx];
    }
    auto q75 = tools::rollGaussian1D(q75_raw, 1.0f);
    auto q75_g = tools::derivative1D(q75);
    std::vector<float> q75_ng(static_cast<size_t>(n_v), 0.0f);
    for (int vi = 0; vi < n_v; ++vi) q75_ng[static_cast<size_t>(vi)] = -q75_g[static_cast<size_t>(vi)];

    const int core_rad = std::max(2, static_cast<int>(std::round(0.18f * strip_w_mm / dv_mm)));
    const int min_d = std::max(2, static_cast<int>(std::round(0.14f * strip_w_mm / dv_mm)));
    const int max_d = std::max(min_d + 4, static_cast<int>(std::round(0.95f * strip_w_mm / dv_mm)));
    const float w_min = 0.50f * strip_w_mm;
    const float w_max = 1.25f * strip_w_mm;

    struct SeedEval {
        bool valid = false;
        bool both_dark_out = false;
        float core_mean = 0.0f;
        float core_rough = 0.0f;
        int mid_i = 0;
    };

    auto evalSeed = [&](int ci) -> SeedEval {
        SeedEval ev;
        if (ci < core_rad + 2 || ci > n_v - core_rad - 3) return ev;
        float m_sum = 0.0f, r_sum = 0.0f;
        int cnt = 0;
        for (int k = ci - core_rad; k <= ci + core_rad; ++k) {
            m_sum += q75[static_cast<size_t>(k)];
            r_sum += std::abs(q75_g[static_cast<size_t>(k)]);
            ++cnt;
        }
        ev.core_mean = m_sum / static_cast<float>(std::max(1, cnt));
        ev.core_rough = r_sum / static_cast<float>(std::max(1, cnt));
        auto eL = findFirstEdgeOutward1D(q75, q75_g, q75_ng, ci, -1, ev.core_mean, half_scan_mm, dv_mm, min_d, max_d);
        auto eR = findFirstEdgeOutward1D(q75, q75_g, q75_ng, ci, +1, ev.core_mean, half_scan_mm, dv_mm, min_d, max_d);
        if (!eL.valid || !eR.valid) return ev;
        const float w_m = eR.v_mm - eL.v_mm;
        if (w_m < w_min || w_m > w_max) return ev;
        ev.valid = true;
        ev.both_dark_out = (eL.is_dark_out && eR.is_dark_out);
        const float mid_mm = 0.5f * (eL.v_mm + eR.v_mm);
        ev.mid_i = clampi(static_cast<int>(std::round((mid_mm + half_scan_mm) / dv_mm)), core_rad + 2, n_v - core_rad - 3);
        return ev;
    };

    const int center_i = n_v / 2;
    const SeedEval c_ev = evalSeed(center_i);
    if (c_ev.valid && c_ev.core_rough <= 4.5f && c_ev.both_dark_out) {
        return c_ev.mid_i;
    }

    // Priority 2: Scan +/-2.60 mm in ~0.24 mm steps for the best bounded flat membrane plateau
    const int scan_lo = clampi(static_cast<int>(std::floor((half_scan_mm - 2.60f) / dv_mm)), core_rad + 2, n_v - core_rad - 3);
    const int scan_hi = clampi(static_cast<int>(std::ceil((half_scan_mm + 2.60f) / dv_mm)), scan_lo, n_v - core_rad - 3);
    const int step_ci = std::max(1, static_cast<int>(std::round(0.24f / dv_mm)));

    int best_mid_i = c_ev.valid ? c_ev.mid_i : center_i;
    float best_sc = -1e9f;
    bool found_dark_out = false;
    float best_dark_mean = 0.0f;

    for (int ci = scan_lo; ci <= scan_hi; ci += step_ci) {
        const SeedEval ev = evalSeed(ci);
        if (!ev.valid) continue;
        const float vc_mm = -half_scan_mm + static_cast<float>(ci) * dv_mm;
        const float sc = ev.core_mean - 6.0f * ev.core_rough - 1.5f * std::abs(vc_mm) + (ev.both_dark_out ? 28.0f : 0.0f);
        if (sc > best_sc) {
            best_sc = sc;
            best_mid_i = ev.mid_i;
            found_dark_out = ev.both_dark_out;
            best_dark_mean = ev.core_mean;
        }
    }

    // If centerline was a valid bright-out shaded membrane (white plastic cassette), only override if Priority 2
    // found a genuinely brighter dark-outside membrane corridor (+25 DN)!
    if (c_ev.valid && c_ev.core_rough <= 4.5f && !(found_dark_out && best_dark_mean > c_ev.core_mean + 25.0f)) {
        return c_ev.mid_i;
    }
    return best_mid_i;
}

} // namespace

LfaComputer::LfaComputer() = default;

static int sanitizeRollingFrames(int n) {
    if (n <= 1) return 1;
    if (n >= 15) return 15;
    // Allowed odd rolling buffer sizes: {1, 3, 5, 7, 9, 11, 13, 15}
    return (n % 2 == 1) ? n : std::min(15, n + 1);
}

LfaComputer::LfaComputer(const LfaConfig& cfg) : cfg_(cfg) {
    cfg_.rolling_frames = sanitizeRollingFrames(cfg_.rolling_frames);
}

void LfaComputer::setConfig(const LfaConfig& cfg) {
    cfg_ = cfg;
    cfg_.rolling_frames = sanitizeRollingFrames(cfg_.rolling_frames);
    reset();
}

void LfaComputer::reset() {
    has_prev_pose_ = false;
    prev_pose_ = {};
    has_prev_fiducials_ = false;
    prev_fiducial_corners_ = {};
    fid_miss_streak_ = 0;
    prev_ctrl_x_ = 0.0f;
    prev_ctrl_y_ = 0.0f;
    prev_len_px_ = 0.0f;
    steady_streak_ = 0;
    miss_streak_ = 0;
    last_buffered_ts_ms_ = -1.0;
    ctrl_signal_history_.clear();
    burst_patches_.clear();
    last_device_id_.clear();
    strip_rel_history_.clear();
    strip_rel_jump_streak_ = 0;
}

bool LfaComputer::configure(std::string_view json_config, std::string& error_out) {
    if (json_config.empty()) return true;

    const auto prev_reg = cfg_.registration_mode;
    const auto prev_orient = cfg_.guide_orientation;
    const auto prev_ctrl_side = cfg_.control_side;
    const auto prev_cal = cfg_.calibration_mode;
    const auto prev_scan = cfg_.scan_mode;

    std::string s;
    double d = 0.0;
    bool b = false;

    if (findJsonString(json_config, "registration_mode", s)) {
        if (s == "auto_strip") cfg_.registration_mode = LfaRegistrationMode::AutoStrip;
        else if (s == "guide_assisted") cfg_.registration_mode = LfaRegistrationMode::GuideAssisted;
        else if (s == "fixed_roi") cfg_.registration_mode = LfaRegistrationMode::FixedRoi;
        else {
            error_out = "Invalid registration_mode: " + s;
            return false;
        }
    }
    if (findJsonString(json_config, "guide_orientation", s)) {
        if (s == "auto") cfg_.guide_orientation = LfaGuideOrientation::Auto;
        else if (s == "landscape") cfg_.guide_orientation = LfaGuideOrientation::Landscape;
        else if (s == "portrait") cfg_.guide_orientation = LfaGuideOrientation::Portrait;
        else {
            error_out = "Invalid guide_orientation: " + s;
            return false;
        }
    }
    if (findJsonString(json_config, "control_side", s)) {
        if (s == "auto" || s == "disabled") cfg_.control_side = LfaControlSide::Auto;
        else if (s == "right") cfg_.control_side = LfaControlSide::Right;
        else if (s == "left") cfg_.control_side = LfaControlSide::Left;
        else if (s == "bottom" || s == "below" || s == "down") cfg_.control_side = LfaControlSide::Bottom;
        else if (s == "top" || s == "above" || s == "up") cfg_.control_side = LfaControlSide::Top;
        else {
            error_out = "Invalid control_side: " + s;
            return false;
        }
    }
    if (findJsonNumber(json_config, "guide_view_zoom", d)) cfg_.guide_view_zoom = clampf(static_cast<float>(d), 1.0f, 4.0f);
    if (findJsonNumber(json_config, "fiducial_guide_fill_frac", d)) cfg_.fiducial_guide_fill_frac = clampf(static_cast<float>(d), 0.15f, 0.85f);
    if (findJsonNumber(json_config, "guide_tick_norm", d)) cfg_.guide_tick_norm = static_cast<float>(d);
    if (findJsonNumber(json_config, "guide_tick_len_frac", d)) cfg_.guide_tick_len_frac = clampf(static_cast<float>(d), 0.01f, 0.40f);
    if (findJsonNumber(json_config, "guide_pos_sigma_frac", d)) cfg_.guide_pos_sigma_frac = clampf(static_cast<float>(d), 0.01f, 0.40f);
    if (findJsonNumber(json_config, "guide_roi_along_frac", d)) cfg_.guide_roi_along_frac = clampf(static_cast<float>(d), 0.04f, 0.60f);
    if (findJsonNumber(json_config, "guide_roi_perp_frac", d)) cfg_.guide_roi_perp_frac = clampf(static_cast<float>(d), 0.02f, 0.60f);
    if (findJsonNumber(json_config, "fiducial_roi_tighten_frac", d)) cfg_.fiducial_roi_tighten_frac = clampf(static_cast<float>(d), 0.15f, 1.0f);
    if (findJsonNumber(json_config, "guide_angle_sigma_deg", d)) cfg_.guide_angle_sigma_deg = static_cast<float>(d);
    if (findJsonNumber(json_config, "guide_max_angle_dev_deg", d)) cfg_.guide_max_angle_dev_deg = static_cast<float>(d);
    if (findJsonString(json_config, "channel", s)) {
        if (s == "R") cfg_.channel = tools::ChannelMode::Red;
        else if (s == "G") cfg_.channel = tools::ChannelMode::Green;
        else if (s == "B") cfg_.channel = tools::ChannelMode::Blue;
        else if (s == "Luma") cfg_.channel = tools::ChannelMode::Luma;
        else if (s == "G/R") cfg_.channel = tools::ChannelMode::GreenOverRed;
        else if (s == "R/G") cfg_.channel = tools::ChannelMode::RedOverGreen;
        else {
            error_out = "Invalid channel: " + s;
            return false;
        }
    }

    if (findJsonString(json_config, "conjugate_color", s)) {
        if (s == "magenta") cfg_.conjugate_color = LfaConjugateColor::Magenta;
        else if (s == "any") cfg_.conjugate_color = LfaConjugateColor::Any;
        else {
            error_out = "Invalid conjugate_color: " + s;
            return false;
        }
    }
    if (findJsonString(json_config, "test_spacing_mode", s)) {
        if (s == "mm") cfg_.test_spacing_mode = LfaTestSpacingMode::Millimeters;
        else if (s == "strip_width_mult") cfg_.test_spacing_mode = LfaTestSpacingMode::StripWidthMult;
        else if (s == "auto") cfg_.test_spacing_mode = LfaTestSpacingMode::Auto;
        else {
            error_out = "Invalid test_spacing_mode: " + s;
            return false;
        }
    }
    if (findJsonString(json_config, "burst_agg_mode", s)) {
        if (s == "image_mean") cfg_.burst_agg_mode = LfaBurstAggMode::ImageMean;
        else if (s == "image_median") cfg_.burst_agg_mode = LfaBurstAggMode::ImageMedian;
        else if (s == "profile_mean") cfg_.burst_agg_mode = LfaBurstAggMode::ProfileMean;
        else if (s == "profile_median") cfg_.burst_agg_mode = LfaBurstAggMode::ProfileMedian;
        else {
            error_out = "Invalid burst_agg_mode: " + s;
            return false;
        }
    }
    if (findJsonString(json_config, "local_bg_mode", s)) {
        if (s == "als") cfg_.local_bg_mode = LfaLocalBgMode::Als;
        else if (s == "warrick" || s == "window_auc") cfg_.local_bg_mode = LfaLocalBgMode::Warrick;
        else {
            error_out = "Invalid local_bg_mode: " + s;
            return false;
        }
    }
    if (findJsonString(json_config, "guide_tick_style", s)) {
        if (s == "dot") cfg_.guide_tick_dot = true;
        else if (s == "tick") cfg_.guide_tick_dot = false;
        else {
            error_out = "Invalid guide_tick_style: " + s;
            return false;
        }
    }
    if (findJsonString(json_config, "guide_color", s)) cfg_.guide_color = s;
    if (findJsonString(json_config, "guide_tick_color", s)) cfg_.guide_tick_color = s;
    if (findJsonNumber(json_config, "guide_line_width", d)) cfg_.guide_line_width = static_cast<float>(d);
    if (findJsonNumber(json_config, "guide_dot_radius", d)) cfg_.guide_dot_radius = static_cast<float>(d);

    if (findJsonNumber(json_config, "strip_length_mm", d)) cfg_.strip_length_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "strip_width_mm", d)) cfg_.strip_width_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "stripe_width_mm", d)) cfg_.stripe_width_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "profile_width_ratio", d)) cfg_.profile_width_ratio = static_cast<float>(d);
    if (findJsonNumber(json_config, "control_guess_norm_x", d)) cfg_.control_guess_norm_x = static_cast<float>(d);
    if (findJsonNumber(json_config, "fixed_px_per_mm", d)) cfg_.fixed_px_per_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "canonical_px_per_mm", d)) cfg_.canonical_px_per_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "test_offset_mm", d)) {
        if (cfg_.test_lines.empty()) cfg_.test_lines.push_back({"T_A", static_cast<float>(d)});
        else cfg_.test_lines[0].offset_mm = static_cast<float>(d);
    }
    if (findJsonNumber(json_config, "test_offset_strip_mult", d)) cfg_.test_offset_strip_mult = static_cast<float>(d);
    if (findJsonNumber(json_config, "test_search_sigma_mm", d)) cfg_.test_search_sigma_mm = std::max(0.25f, static_cast<float>(d));
    if (findJsonNumber(json_config, "test_search_sigma_sw", d)) cfg_.test_search_sigma_mm = std::max(0.25f, static_cast<float>(d) * cfg_.stripe_width_mm);
    if (findJsonNumber(json_config, "test_min_dist_mm", d)) cfg_.test_min_dist_mm = std::max(0.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "test_beta_mode_t", d)) cfg_.test_beta_mode_t = clampf(static_cast<float>(d), 0.05f, 0.95f);
    if (findJsonBool(json_config, "test_use_beta", b)) cfg_.test_use_beta = b;
    if (findJsonNumber(json_config, "test_dist_rank_power", d)) cfg_.test_dist_rank_power = std::max(0.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "magenta_ratio_penalty", d)) cfg_.magenta_ratio_penalty = clampf(static_cast<float>(d), 0.0f, 10.0f);
    if (findJsonBool(json_config, "auto_test_direction", b)) cfg_.auto_test_direction = b;
    if (findJsonNumber(json_config, "min_peak_mad_mult", d)) cfg_.min_peak_mad_mult = std::max(0.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "min_peak_abs_floor", d)) cfg_.min_peak_abs_floor = std::max(0.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "min_line_snr", d)) cfg_.min_line_snr = static_cast<float>(d);
    if (findJsonNumber(json_config, "dist_rank_power", d)) cfg_.dist_rank_power = static_cast<float>(d);
    if (findJsonNumber(json_config, "als_lambda_factor", d)) cfg_.als_lambda_factor = d;
    if (findJsonNumber(json_config, "als_log10_lambda", d)) cfg_.als_log10_lambda = d;
    if (findJsonNumber(json_config, "als_p", d)) cfg_.als_p = d;
    if (findJsonNumber(json_config, "local_als_lambda_mult", d)) cfg_.local_als_lambda_mult = d;
    if (findJsonNumber(json_config, "local_als_p", d)) cfg_.local_als_p = d;
    if (findJsonNumber(json_config, "local_bg_win_mult", d)) cfg_.local_bg_win_mult = static_cast<float>(d);
    // Legacy JSON keys `warrick_subtract_chord` / `window_auc_subtract_chord` ignored:
    // AUC and peak height always reference the Step-2 local ALS baseline (`y = 0`).
    if (findJsonNumber(json_config, "peak_win_mult", d)) cfg_.peak_win_mult = clampf(static_cast<float>(d), 0.8f, 8.0f);
    if (findJsonBool(json_config, "adaptive_peak_window", b)) cfg_.adaptive_peak_window = b;
    if (findJsonNumber(json_config, "adaptive_win_min_mult", d)) cfg_.adaptive_win_min_mult = clampf(static_cast<float>(d), 0.6f, 4.0f);
    if (findJsonNumber(json_config, "adaptive_win_max_mult", d)) cfg_.adaptive_win_max_mult = clampf(static_cast<float>(d), 1.5f, 8.0f);
    if (findJsonNumber(json_config, "adaptive_auc_gain_thresh", d)) cfg_.adaptive_auc_gain_thresh = clampf(static_cast<float>(d), 0.005f, 0.35f);
    if (findJsonNumber(json_config, "peak_edge_precision", d)) cfg_.peak_edge_precision = static_cast<float>(d);
    if (findJsonNumber(json_config, "peak_smooth_mult", d)) cfg_.peak_smooth_mult = static_cast<float>(d);
    if (findJsonBool(json_config, "baseline_clip_negative", b)) cfg_.baseline_clip_negative = b;
    if (findJsonNumber(json_config, "baseline_neg_floor", d)) cfg_.baseline_neg_floor = static_cast<float>(d);
    if (findJsonNumber(json_config, "presmooth_w", d)) cfg_.presmooth_w = static_cast<float>(d);
    if (findJsonNumber(json_config, "noise_level", d)) cfg_.noise_level = static_cast<float>(d);
    if (findJsonNumber(json_config, "suppression_factor", d)) cfg_.suppression_factor = static_cast<float>(d);
    if (findJsonNumber(json_config, "median_window", d)) cfg_.median_window = static_cast<int>(d);
    if (findJsonNumber(json_config, "min_px_per_mm", d)) cfg_.min_px_per_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "max_px_per_mm", d)) cfg_.max_px_per_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "edge_margin_px", d)) cfg_.edge_margin_px = static_cast<float>(d);
    if (findJsonNumber(json_config, "max_tilt_deg", d)) cfg_.max_tilt_deg = static_cast<float>(d);
    if (findJsonBool(json_config, "allow_portrait_90", b)) cfg_.allow_portrait_90 = b;
    if (findJsonNumber(json_config, "min_edge_sharpness", d)) cfg_.min_edge_sharpness = static_cast<float>(d);
    if (findJsonNumber(json_config, "min_focus_var", d)) cfg_.min_focus_var = static_cast<float>(d);
    if (findJsonNumber(json_config, "max_glare_fraction", d)) cfg_.max_glare_fraction = static_cast<float>(d);
    if (findJsonBool(json_config, "fixed_box_from_control", b)) cfg_.fixed_box_from_control = b;
    if (findJsonNumber(json_config, "pose_smooth_alpha", d)) cfg_.pose_smooth_alpha = clampf(static_cast<float>(d), 0.05f, 1.0f);
    if (findJsonNumber(json_config, "lock_required_frames", d)) cfg_.lock_required_frames = static_cast<int>(d);
    if (findJsonNumber(json_config, "lock_max_ctrl_rel_dev", d)) cfg_.lock_max_ctrl_rel_dev = clampf(static_cast<float>(d), 0.005f, 0.50f);
    bool saw_max_culled = false;
    if (findJsonNumber(json_config, "lock_max_culled_outliers", d)) {
        cfg_.lock_max_culled_outliers = clampi(static_cast<int>(std::round(d)), 0, 15);
        saw_max_culled = true;
    }
    if (findJsonBool(json_config, "lock_require_zero_outliers", b)) {
        cfg_.lock_require_zero_outliers = b;
        if (!saw_max_culled && b) cfg_.lock_max_culled_outliers = 0;
    }
    if (findJsonNumber(json_config, "burst_frames", d)) {
        cfg_.burst_frames = std::max(1, static_cast<int>(d));
        if (cfg_.burst_buffer_capacity < cfg_.burst_frames) {
            cfg_.burst_buffer_capacity = cfg_.burst_frames;
        }
    }
    if (findJsonNumber(json_config, "burst_buffer_capacity", d)) {
        cfg_.burst_buffer_capacity = std::max(1, static_cast<int>(d));
    }
    if (findJsonNumber(json_config, "burst_scale_penalty", d)) cfg_.burst_scale_penalty = std::max(0.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "burst_max_scale_dev", d)) cfg_.burst_max_scale_dev = clampf(static_cast<float>(d), 0.0f, 0.25f);
    if (findJsonNumber(json_config, "rolling_frames", d)) {
        cfg_.rolling_frames = sanitizeRollingFrames(static_cast<int>(std::round(d)));
        if (cfg_.burst_buffer_capacity < cfg_.rolling_frames) {
            cfg_.burst_buffer_capacity = cfg_.rolling_frames;
        }
    }
    if (findJsonNumber(json_config, "rolling_outlier_confidence", d)) {
        cfg_.rolling_outlier_confidence = clampf(static_cast<float>(d), 0.0f, 0.9999f);
    }
    if (findJsonNumber(json_config, "rolling_max_cull", d)) {
        cfg_.rolling_max_cull = std::max(0, static_cast<int>(d));
    }
    if (findJsonNumber(json_config, "rotate_cw_deg", d)) cfg_.rotate_cw_deg = static_cast<int>(d);
    if (findJsonBool(json_config, "auto_noise_level", b)) cfg_.auto_noise_level = b;
    if (findJsonNumber(json_config, "plot_y_max", d)) cfg_.plot_y_max = std::max(10.0f, static_cast<float>(d));
    if (findJsonBool(json_config, "plot_asinh", b)) cfg_.plot_asinh = b;
    if (findJsonNumber(json_config, "plot_asinh_cofactor", d)) cfg_.plot_asinh_cofactor = std::max(0.1f, static_cast<float>(d));
    if (findJsonNumber(json_config, "crop_pad_trans_px", d)) cfg_.crop_pad_trans_px = std::max(0.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "crop_pad_long_px", d)) cfg_.crop_pad_long_px = std::max(0.0f, static_cast<float>(d));
    if (findJsonBool(json_config, "include_vectors", b)) cfg_.include_vectors = b;
    if (findJsonBool(json_config, "compute_auc", b)) cfg_.compute_auc = b;

    if (findJsonString(json_config, "calibration_mode", s)) {
        if (s == "legacy") cfg_.calibration_mode = LfaCalibrationMode::Legacy;
        else if (s == "linear_srgb" || s == "linear") cfg_.calibration_mode = LfaCalibrationMode::LinearSrgb;
        else if (s == "smart_fiducial" || s == "fiducial" || s == "calibrated") cfg_.calibration_mode = LfaCalibrationMode::SmartFiducial;
        else {
            error_out = "Invalid calibration_mode: " + s;
            return false;
        }
    }
    if (findJsonString(json_config, "hydration_state", s)) {
        if (s == "wet") cfg_.hydration_state = LfaHydrationState::Wet;
        else if (s == "dry") cfg_.hydration_state = LfaHydrationState::Dry;
        else {
            error_out = "Invalid hydration_state: " + s;
            return false;
        }
    }
    if (findJsonString(json_config, "scan_mode", s)) {
        if (s == "stationary") cfg_.scan_mode = LfaScanMode::Stationary;
        else if (s == "glide_lower_envelope" || s == "glide") cfg_.scan_mode = LfaScanMode::GlideLowerEnvelope;
        else {
            error_out = "Invalid scan_mode: " + s;
            return false;
        }
    }
    // Strip-referenced Smart Fiducial sticker geometry (L along strip flow axis, W across strip width,
    // square_mm = outer side length of one 2x2 fiducial square containing 4 sub-squares of square_mm/2).
    // Legacy aliases (`fiducial_grid_w_mm`, `fiducial_grid_h_mm`, `fiducial_tile_mm`, `fiducial_offset_x/y_mm`) preserved.
    if (findJsonNumber(json_config, "fiducial_grid_w_mm", d)) cfg_.fiducial_config.rect_l_mm = std::max(6.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "fiducial_rect_l_mm", d)) cfg_.fiducial_config.rect_l_mm = std::max(6.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "fiducial_grid_h_mm", d)) cfg_.fiducial_config.rect_w_mm = std::max(4.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "fiducial_rect_w_mm", d)) cfg_.fiducial_config.rect_w_mm = std::max(4.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "fiducial_tile_mm", d)) cfg_.fiducial_config.square_mm = std::max(1.6f, 2.0f * static_cast<float>(d));
    if (findJsonNumber(json_config, "fiducial_square_mm", d)) cfg_.fiducial_config.square_mm = std::max(1.6f, static_cast<float>(d));
    if (findJsonNumber(json_config, "fiducial_offset_x_mm", d)) cfg_.fiducial_config.offset_l_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "fiducial_offset_l_mm", d)) cfg_.fiducial_config.offset_l_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "fiducial_offset_y_mm", d)) cfg_.fiducial_config.offset_w_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "fiducial_offset_w_mm", d)) cfg_.fiducial_config.offset_w_mm = static_cast<float>(d);
    if (findJsonNumber(json_config, "fiducial_search_radius_mm", d)) cfg_.fiducial_config.search_radius_mm = std::max(0.0f, static_cast<float>(d));
    if (findJsonNumber(json_config, "visual_card_white_reflectance", d)) {
        cfg_.visual_scorecard.card_white_reflectance = clampf(static_cast<float>(d), 0.50f, 1.00f);
    }
    if (findJsonNumber(json_config, "glide_lower_quantile", d)) cfg_.glide_lower_quantile = clampf(static_cast<float>(d), 0.05f, 0.50f);

    if (cfg_.registration_mode != prev_reg || cfg_.guide_orientation != prev_orient ||
        cfg_.control_side != prev_ctrl_side || cfg_.calibration_mode != prev_cal || cfg_.scan_mode != prev_scan) {
        reset();
    }

    return true;
}

LfaComputer::StripPoseEstimate LfaComputer::detectStripByControlLine(const ImageView& frame,
                                                                     const ImageF32& gray,
                                                                     const Rect& roi) const {
    StripPoseEstimate est;
    if (frame.empty() || gray.empty()) return est;

    const ViewfinderGuide guide = computeViewfinderGuide(cfg_, gray.width, gray.height);

    // 1. Build a fast 440 px working RGB pyramid directly from the oriented ImageView.
    //    In guided viewfinder mode, focus the search band on the central +/-32% corridor around
    //    the user's chosen guideline so distant desk clutter cannot crowd out the strip!
    Rect search_roi = roi;
    if (search_roi.empty() && guide.active) {
        if (!guide.portrait) {
            const int y0 = clampi(static_cast<int>(std::round(0.18f * static_cast<float>(frame.height))), 0, frame.height - 1);
            const int rh = clampi(static_cast<int>(std::round(0.64f * static_cast<float>(frame.height))), 24, frame.height - y0);
            search_roi = {0, y0, frame.width, rh};
        } else {
            const int x0 = clampi(static_cast<int>(std::round(0.18f * static_cast<float>(frame.width))), 0, frame.width - 1);
            const int rw = clampi(static_cast<int>(std::round(0.64f * static_cast<float>(frame.width))), 24, frame.width - x0);
            search_roi = {x0, 0, rw, frame.height};
        }
    }
    const float roi_off_x = search_roi.empty() ? 0.0f : static_cast<float>(search_roi.x);
    const float roi_off_y = search_roi.empty() ? 0.0f : static_cast<float>(search_roi.y);

    ImageF32 sr, sg, sb;
    float ds_scale = 1.0f;
    downsampleRgbFromView(frame, search_roi, 440, sr, sg, sb, ds_scale);
    if (sg.width < 24 || sg.height < 24) return est;

    // Dual-channel dark-line proposal maps:
    //   (a) `line_map` (440 px): unified dark-line map (catches carbon-black, blue, purple, AND red/pink lines)
    //   (b) `chroma_small` (280 px): pure chromatic dye map (red/pink/magenta/purple/blue lines glow while black
    //       barcodes, QR codes, printed manual text, and gray shadows vanish completely!)
    ImageF32 line_map(sg.width, sg.height);
    ImageF32 chroma_map(sg.width, sg.height);
    for (size_t i = 0; i < sg.size(); ++i) {
        const float r = sr.data[i];
        const float g = sg.data[i];
        const float b = sb.data[i];
        const float red_excess = std::max(0.0f, r - g);
        const float blue_excess = std::max(0.0f, b - g);
        line_map.data[i] = clampf(g - 0.55f * red_excess - 0.35f * blue_excess, -128.0f, 255.0f);
        // Smooth, continuous, exposure-invariant RGB ratio map (no hard color clamping!):
        // Neutral white membrane & neutral gray shadows stay flat at ~255; magenta/red/purple lines dip smoothly.
        const float g_ratio = (g + 16.0f) / (std::max(r, b) + 16.0f);
        chroma_map.data[i] = clampf(255.0f * g_ratio, 0.0f, 255.0f);
    }

    // 2. Multi-scale rotation-invariant 2D Hessian dark-ridge proposals (0..180 deg, wide zoom span)
    const std::vector<float> sigmas = {1.0f, 1.8f, 3.2f, 5.6f};
    auto ridges = tools::detectDarkRidgesMultiScale(line_map, sigmas, 5.5f, 64, &sg, 68.0f);

    // Fast 280 px pure-chroma ridge pass (~1.5 ms) so colored LFA lines are NEVER crowded out by black text/QR/barcodes
    float chroma_ds = 1.0f;
    auto chroma_small = tools::downsampleToMaxDim(chroma_map, 280, chroma_ds);
    auto sg_small = tools::downsampleToMaxDim(sg, 280, chroma_ds);
    const std::vector<float> c_sigmas = {0.9f, 1.8f, 3.4f};
    auto chroma_ridges = tools::detectDarkRidgesMultiScale(chroma_small, c_sigmas, 6.0f, 56, &sg_small, 68.0f);

    for (auto cr : chroma_ridges) {
        cr.x /= chroma_ds;
        cr.y /= chroma_ds;
        cr.sigma /= chroma_ds;
        bool dup = false;
        for (const auto& existing : ridges) {
            const float rad = std::max(4.0f, 1.8f * std::max(cr.sigma, existing.sigma));
            if (std::hypot(cr.x - existing.x, cr.y - existing.y) <= rad &&
                angleDiffMod180(cr.angle_deg, existing.angle_deg) < 25.0f) {
                dup = true;
                break;
            }
        }
        if (!dup) ridges.push_back(cr);
    }
    if (ridges.empty()) return est;

    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;

    struct ScoredAnchor {
        float x_full = 0.0f;
        float y_full = 0.0f;
        float angle_deg = 0.0f; // Along-strip flow direction in (-90, 90]
        float width_full = 0.0f; // Estimated transverse strip/window width H in full-res px
        float line_w_full = 0.0f;
        float dip_g = 0.0f;
        float chroma_purity = 0.0f;
        float score = 0.0f;
        bool has_pair = false;
    };

    std::vector<ScoredAnchor> anchors;
    anchors.reserve(ridges.size());

    // 3. Augmented Multi-Cue Control-Line Context Kernel around each ridge candidate:
    //    (a) Dynamic transverse walk discovering the EXACT full span [v_top, v_bot] (handles thin sharp lines on wide windows!)
    //    (b) Symmetric, smooth, neutral-white nitrocellulose flanks on BOTH sides (kills step edges, barcodes, text)
    //    (c) Flanking parallel strip/window edges at identical +/-H/2 across BOTH flanks (dark OR bright bevel!)
    //    (d) Chromatic dye bonus (lifts red/pink/purple/blue lines above black ink without vetoing carbon-black)
    const float max_v_walk_px = 0.42f * static_cast<float>(std::min(sg.width, sg.height));
    const float min_img_dim = static_cast<float>(std::min(gray.width, gray.height));

    for (const auto& rc : ridges) {
        // In guided viewfinder mode, reject ridges misaligned with the user's chosen orientation!
        // (Eliminates perpendicular printed lines like "ID: ____", barcodes, and box edges.)
        float guide_ang_prior = 1.0f;
        if (guide.active) {
            const float da = angleDiffMod180(rc.angle_deg, guide.guide_angle_deg);
            if (da > cfg_.guide_max_angle_dev_deg) continue;
            const float sig_a = std::max(3.0f, cfg_.guide_angle_sigma_deg);
            guide_ang_prior = 0.15f + 0.85f * std::exp(-0.5f * (da * da) / (sig_a * sig_a));
        }
        const float w = std::max(1.8f, 2.2f * rc.sigma);
        const float dv = std::max(1.0f, 0.35f * w);
        const float rad = rc.angle_deg * kDegToRad;
        const float ux = std::cos(rad);
        const float uy = std::sin(rad);
        const float vx = -uy;
        const float vy = ux;

        // Evaluate symmetric stripe contrast at transverse offset `vo`:
        // Tight flank band [0.95w..1.95w] keeps flanks strictly inside compact cassette windows
        // even when the Control line sits close to the window end-wall!
        auto evalRowDip = [&](float vo, float& out_dip_g, float& out_dip_m) {
            const float bx = rc.x + vo * vx;
            const float by = rc.y + vo * vy;
            float lg = 0.0f, rg = 0.0f, cg = 0.0f;
            float lm = 0.0f, rm = 0.0f, cm = 0.0f;
            const float fu[5] = {0.95f * w, 1.20f * w, 1.45f * w, 1.70f * w, 1.95f * w};
            for (int k = 0; k < 5; ++k) {
                const float dx = fu[k] * ux, dy = fu[k] * uy;
                lg += sampleBilinearClamped(sg, bx - dx, by - dy);
                lm += sampleBilinearClamped(line_map, bx - dx, by - dy);
                rg += sampleBilinearClamped(sg, bx + dx, by + dy);
                rm += sampleBilinearClamped(line_map, bx + dx, by + dy);
            }
            const float cu[3] = {-0.35f * w, 0.0f, 0.35f * w};
            for (int k = 0; k < 3; ++k) {
                const float dx = cu[k] * ux, dy = cu[k] * uy;
                cg += sampleBilinearClamped(sg, bx + dx, by + dy);
                cm += sampleBilinearClamped(line_map, bx + dx, by + dy);
            }
            lg *= 0.2f; rg *= 0.2f; cg /= 3.0f;
            lm *= 0.2f; rm *= 0.2f; cm /= 3.0f;
            out_dip_g = std::min(lg, rg) - cg;
            out_dip_m = std::min(lm, rm) - cm;
        };

        // Refine transverse seed peak near vo = 0
        float best_vo = 0.0f;
        float peak_m = -1e9f, peak_g = -1e9f;
        for (int k = -2; k <= 2; ++k) {
            float dg = 0.0f, dm = 0.0f;
            evalRowDip(static_cast<float>(k) * dv, dg, dm);
            if (dm > peak_m) {
                peak_m = dm;
                peak_g = dg;
                best_vo = static_cast<float>(k) * dv;
            }
        }
        if (peak_m < 8.0f || peak_g < 4.5f) continue;

        // Dynamically walk upward (-v) and downward (+v) until the line cleanly terminates at window/strip edges
        const float ext_thresh = 0.28f * peak_m;
        const int max_steps_v = clampi(static_cast<int>(std::ceil(max_v_walk_px / dv)), 8, 95);

        auto walkEnd = [&](float dir, bool& out_overflow) -> float {
            out_overflow = false;
            int gap = 0;
            float last_good = best_vo;
            for (int st = 1; st <= max_steps_v; ++st) {
                const float vo = best_vo + dir * static_cast<float>(st) * dv;
                const float px = rc.x + vo * vx;
                const float py = rc.y + vo * vy;
                if (px < 2.0f || py < 2.0f || px > sg.width - 3.0f || py > sg.height - 3.0f) {
                    out_overflow = true;
                    break;
                }
                float dg = 0.0f, dm = 0.0f;
                evalRowDip(vo, dg, dm);
                if (dm >= ext_thresh) {
                    last_good = vo;
                    gap = 0;
                } else {
                    ++gap;
                    if (gap > 1) break; // Allow 1-step lint/dust break, stop at real edge
                }
                if (st == max_steps_v) out_overflow = true;
            }
            return last_good;
        };

        bool ovf_top = false, ovf_bot = false;
        const float v_top = walkEnd(-1.0f, ovf_top);
        const float v_bot = walkEnd(+1.0f, ovf_bot);
        if (ovf_top && ovf_bot) continue; // Full-frame stripe / border

        const float h_small = (v_bot - v_top) + dv;
        const float aspect_hw = h_small / w;
        if (h_small < 6.0f || aspect_hw < 1.8f || aspect_hw > 16.5f) continue;

        // Sample interior clean-white flanks & center across 9 evenly spaced rows inside [v_top + 0.15H .. v_bot - 0.15H]
        const float v_in_lo = v_top + 0.15f * h_small;
        const float v_in_hi = v_bot - 0.15f * h_small;
        if (v_in_hi <= v_in_lo) continue;

        constexpr int kInRows = 9;
        std::vector<float> fl_vals, fr_vals, dip_in;
        fl_vals.reserve(kInRows * 5);
        fr_vals.reserve(kInRows * 5);
        dip_in.reserve(kInRows);

        double sum_fl_r = 0.0, sum_fl_g = 0.0, sum_fl_b = 0.0;
        double sum_fr_r = 0.0, sum_fr_g = 0.0, sum_fr_b = 0.0;
        double sum_c_r = 0.0, sum_c_g = 0.0, sum_c_b = 0.0;
        int cnt_f = 0, cnt_c = 0;
        const float fu[5] = {0.95f * w, 1.20f * w, 1.45f * w, 1.70f * w, 1.95f * w};
        const float cu[3] = {-0.30f * w, 0.0f, 0.30f * w};

        for (int r_i = 0; r_i < kInRows; ++r_i) {
            const float vo = v_in_lo + (static_cast<float>(r_i) / static_cast<float>(kInRows - 1)) * (v_in_hi - v_in_lo);
            const float bx = rc.x + vo * vx;
            const float by = rc.y + vo * vy;
            float dg = 0.0f, dm = 0.0f;
            evalRowDip(vo, dg, dm);
            dip_in.push_back(dm);

            for (int k = 0; k < 5; ++k) {
                const float dx = fu[k] * ux, dy = fu[k] * uy;
                const float gl = sampleBilinearClamped(sg, bx - dx, by - dy);
                fl_vals.push_back(gl);
                sum_fl_r += sampleBilinearClamped(sr, bx - dx, by - dy);
                sum_fl_g += gl;
                sum_fl_b += sampleBilinearClamped(sb, bx - dx, by - dy);

                const float gr = sampleBilinearClamped(sg, bx + dx, by + dy);
                fr_vals.push_back(gr);
                sum_fr_r += sampleBilinearClamped(sr, bx + dx, by + dy);
                sum_fr_g += gr;
                sum_fr_b += sampleBilinearClamped(sb, bx + dx, by + dy);
                ++cnt_f;
            }
            for (int k = 0; k < 3; ++k) {
                const float dx = cu[k] * ux, dy = cu[k] * uy;
                sum_c_r += sampleBilinearClamped(sr, bx + dx, by + dy);
                sum_c_g += sampleBilinearClamped(sg, bx + dx, by + dy);
                sum_c_b += sampleBilinearClamped(sb, bx + dx, by + dy);
                ++cnt_c;
            }
        }
        if (cnt_f <= 0 || cnt_c <= 0) continue;

        const float mean_fl = static_cast<float>(sum_fl_g / cnt_f);
        const float mean_fr = static_cast<float>(sum_fr_g / cnt_f);
        const float mean_c = static_cast<float>(sum_c_g / cnt_c);
        const float mean_flank_g = 0.5f * (mean_fl + mean_fr);
        const float mean_flank_r = 0.5f * static_cast<float>((sum_fl_r + sum_fr_r) / cnt_f);
        const float mean_flank_b = 0.5f * static_cast<float>((sum_fl_b + sum_fr_b) / cnt_f);
        const float mean_c_r = static_cast<float>(sum_c_r / cnt_c);
        const float mean_c_b = static_cast<float>(sum_c_b / cnt_c);

        const float min_dip_g = std::min(mean_fl - mean_c, mean_fr - mean_c);
        if (min_dip_g < 5.0f) continue;
        if (std::min(mean_fl, mean_fr) < 78.0f) continue;

        // Whiteness / low-saturation check on the flanking membrane.
        // Smartphone auto-white-balance under cool blue LEDs or warm tungsten can push white nitrocellulose
        // up to ~0.46 RGB spread, so keep the hard gate generous (0.52) and apply a smooth preference penalty.
        const float f_max_c = std::max({mean_flank_r, mean_flank_g, mean_flank_b});
        const float f_min_c = std::min({mean_flank_r, mean_flank_g, mean_flank_b});
        const float flank_sat = (f_max_c - f_min_c) / std::max(1.0f, f_max_c);
        if (flank_sat > (guide.active ? 0.52f : 0.42f)) continue;

        // Flank smoothness & 15th-percentile floor (destroys barcodes, QR codes, and dense printed text!)
        auto calcStdAndP15 = [](std::vector<float>& v, float mean, float& out_std, float& out_p15) {
            double var = 0.0;
            for (float x : v) {
                const double d = static_cast<double>(x - mean);
                var += d * d;
            }
            out_std = static_cast<float>(std::sqrt(var / std::max<size_t>(1, v.size())));
            std::sort(v.begin(), v.end());
            const size_t idx15 = static_cast<size_t>(0.15 * static_cast<double>(v.size() - 1));
            out_p15 = v[idx15];
        };
        float std_fl = 0.0f, p15_fl = 0.0f;
        float std_fr = 0.0f, p15_fr = 0.0f;
        calcStdAndP15(fl_vals, mean_fl, std_fl, p15_fl);
        calcStdAndP15(fr_vals, mean_fr, std_fr, p15_fr);

        const float max_flank_std = std::max(std_fl, std_fr);
        const float flank_clean_ratio = max_flank_std / std::max(8.0f, min_dip_g);
        if (flank_clean_ratio > 0.72f) continue;
        if (std::min(p15_fl, p15_fr) - mean_c < 0.30f * min_dip_g) continue;

        const float lr_asym = std::abs(mean_fl - mean_fr) / std::max(12.0f, min_dip_g);
        if (lr_asym > 0.85f) continue;

        // Transverse uniformity along the control line
        std::sort(dip_in.begin(), dip_in.end());
        const float med_dip_m = dip_in[dip_in.size() / 2];
        int good_rows = 0;
        for (float dv_i : dip_in) {
            if (dv_i >= 0.32f * med_dip_m) ++good_rows;
        }
        const float uniformity = static_cast<float>(good_rows) / static_cast<float>(dip_in.size());
        if (uniformity < 0.72f) continue;

        // Flanking Parallel Strip/Window Edge Cue directly outside v_top and v_bot in BOTH Left & Right flanks!
        auto flankAvgAtV = [&](float vo, float side_sign) -> float {
            const float bx = rc.x + vo * vx;
            const float by = rc.y + vo * vy;
            float s = 0.0f;
            for (int k = 0; k < 5; ++k) {
                const float dx = side_sign * fu[k] * ux;
                const float dy = side_sign * fu[k] * uy;
                s += sampleBilinearClamped(sg, bx + dx, by + dy);
            }
            return s * 0.2f;
        };
        auto wallEdgeSide = [&](float side_sign, bool top_side, float& out_dark, float& out_bright) {
            // Interior brightness near wall (0.15H .. 0.35H inward from v_top or v_bot)
            float in_mean = 0.0f;
            for (int k = 0; k < 3; ++k) {
                const float frac = 0.15f + 0.10f * static_cast<float>(k);
                const float vo = top_side ? (v_top + frac * h_small) : (v_bot - frac * h_small);
                in_mean += flankAvgAtV(vo, side_sign);
            }
            in_mean /= 3.0f;

            // Exterior brightness just outside wall (0.04H .. 0.42H outward from v_top or v_bot)
            float min_out = in_mean;
            float max_out = in_mean;
            for (int k = 0; k < 5; ++k) {
                const float frac = 0.04f + 0.095f * static_cast<float>(k);
                const float vo = top_side ? (v_top - frac * h_small) : (v_bot + frac * h_small);
                const float v = flankAvgAtV(vo, side_sign);
                min_out = std::min(min_out, v);
                max_out = std::max(max_out, v);
            }
            out_dark = in_mean - min_out;
            out_bright = max_out - in_mean;
        };

        float d_lt = 0.0f, b_lt = 0.0f, d_rt = 0.0f, b_rt = 0.0f;
        float d_lb = 0.0f, b_lb = 0.0f, d_rb = 0.0f, b_rb = 0.0f;
        wallEdgeSide(-1.0f, true, d_lt, b_lt);
        wallEdgeSide(+1.0f, true, d_rt, b_rt);
        wallEdgeSide(-1.0f, false, d_lb, b_lb);
        wallEdgeSide(+1.0f, false, d_rb, b_rb);

        const float dark_top = std::min(d_lt, d_rt);
        const float dark_bot = std::min(d_lb, d_rb);
        const float bright_top = std::min(b_lt, b_rt);
        const float bright_bot = std::min(b_lb, b_rb);
        const float step_top = std::max(dark_top, 0.85f * bright_top);
        const float step_bot = std::max(dark_bot, 0.85f * bright_bot);

        // Support ALL 3 physical wall optics:
        //   - Dark/Dark (bare strip on dark surface)
        //   - Dark/Bright (directional-lit cassette window)
        //   - Bright/Bright (deeply recessed shaded membrane surrounded by brighter white plastic housing!)
        const float min_step_max = guide.active ? 9.0f : 12.0f;
        const float min_step_min = guide.active ? 2.5f : 4.0f;
        if (std::max(step_top, step_bot) < min_step_max || std::min(step_top, step_bot) < min_step_min) continue;
        // In unguided mode, require slightly stronger contrast when both walls are bright-out
        if (!guide.active && std::max(dark_top, dark_bot) < 8.0f && std::max(bright_top, bright_bot) < 18.0f) continue;

        const float edge_score =
            clampf(std::min(step_top, step_bot) / 22.0f, 0.25f, 1.5f) *
            clampf(std::max(step_top, step_bot) / 35.0f, 0.35f, 1.5f);

        // Chromatic Dye Cue (magenta / gold-NP / red / pink / purple vs achromatic black cartridge ink)
        const float dR = mean_flank_r - mean_c_r;
        const float dG = mean_flank_g - mean_c;
        const float dB = mean_flank_b - mean_c_b;
        const float max_d = std::max({dR, dG, dB, 1.0f});
        const float min_d = std::min({dR, dG, dB});
        const float chroma_purity = clampf((max_d - std::max(0.0f, min_d)) / std::max(10.0f, max_d), 0.0f, 1.0f);

        // Magenta conjugate check: green channel absorbs strongly relative to red and/or blue!
        // Rejects achromatic black cartridge text, T/C tick marks, QR codes, barcodes, and neutral shadows on RGB frames.
        const bool is_color_frame = (frame.format != PixelFormat::Gray8 && frame.format != PixelFormat::GrayF32);
        const float magenta_excess = std::max(0.0f, dG - std::min(dR, dB));
        const float magenta_purity = clampf(magenta_excess / std::max(10.0f, dG), 0.0f, 1.0f);
        float chroma_mult = 1.0f + 2.8f * chroma_purity;
        if (is_color_frame && cfg_.conjugate_color == LfaConjugateColor::Magenta) {
            const float dye_signal = std::max(magenta_purity, 0.75f * chroma_purity);
            // Hard-reject strongly dark achromatic ink (e.g. black T/C tick marks, printed lines, dark shadows)
            // where R, G, and B all drop nearly equally while real magenta/gold-NP bands absorb preferentially in G!
            if (min_dip_g >= 22.0f && dye_signal < 0.14f) continue;
            chroma_mult = 0.04f + 4.8f * dye_signal;
        }

        // Saturating contrast term so pitch-black printed text (dip=200) cannot overpower a genuine
        // crimson/magenta Control line (dip=45..90) inside a slightly shaded recessed window!
        const float sat_dip = std::sqrt(std::max(1.0f, min_dip_g)) * clampf(min_dip_g / 30.0f, 0.35f, 1.8f);
        const float clean_mult = 1.0f / (1.0f + 2.8f * flank_clean_ratio + 1.1f * lr_asym + 2.5f * flank_sat);
        const float ideal_hw = cfg_.strip_width_mm / std::max(0.25f, cfg_.stripe_width_mm);
        const float aspect_mult = 1.0f / (1.0f + 0.14f * std::abs(aspect_hw - ideal_hw));

        // Recenter onto true midpoint of [v_top, v_bot] in full-res gray coordinates
        const float v_mid_small = 0.5f * (v_top + v_bot);
        const float cx_small = rc.x + v_mid_small * vx;
        const float cy_small = rc.y + v_mid_small * vy;

        ScoredAnchor anc;
        anc.x_full = roi_off_x + cx_small / ds_scale;
        anc.y_full = roi_off_y + cy_small / ds_scale;
        anc.angle_deg = rc.angle_deg;
        anc.width_full = h_small / ds_scale;
        anc.line_w_full = w / ds_scale;
        anc.dip_g = min_dip_g;
        anc.chroma_purity = chroma_purity;

        // Guided rotated elliptical spatial proximity prior + hard elliptical ROI gate around Control guide tick:
        //   (d_along / R_along)^2 + (d_perp / R_perp)^2 <= 1  along guide_angle_deg
        // Strictly defined in raw oriented frame coordinates (invariant to UI viewZoom!).
        // In SmartFiducial fallback (when 4 fiducials have not locked yet), still enforce a symmetric perpendicular
        // ROI gate around the strip centerline so adjacent scorecard bars & T/C tick marks can NEVER be grabbed!
        float guide_pos_prior = 1.0f;
        if (guide.active && min_img_dim > 1.0f) {
            const float g_rad = guide.guide_angle_deg * kDegToRad;
            const float gux = std::cos(g_rad), guy = std::sin(g_rad);
            const float gvx = -guy, gvy = gux;
            const float img_along = guide.portrait ? static_cast<float>(gray.height) : static_cast<float>(gray.width);
            const float img_perp  = guide.portrait ? static_cast<float>(gray.width)  : static_cast<float>(gray.height);
            const float r_along = std::max(20.0f, cfg_.guide_roi_along_frac * img_along);
            const float r_perp  = std::max(14.0f, cfg_.guide_roi_perp_frac  * img_perp);
            const float sig_p = std::max(0.015f, cfg_.guide_pos_sigma_frac) * min_img_dim;
            const float sig_along = std::max(8.0f, 1.00f * sig_p);
            const float sig_perp  = std::max(5.0f, 0.38f * sig_p); // Steep horizontal/transverse penalty rejects side scorecard & T/C ticks!

            if (guide.has_control_side_prior) {
                const float dx_t = anc.x_full - guide.tick_x;
                const float dy_t = anc.y_full - guide.tick_y;
                const float d_along_px = dx_t * gux + dy_t * guy;
                const float d_perp_px  = dx_t * gvx + dy_t * gvy;
                const float ell_r2 = (d_along_px / r_along) * (d_along_px / r_along) +
                                     (d_perp_px  / r_perp)  * (d_perp_px  / r_perp);
                if (ell_r2 > 1.0f) continue;

                const float norm_d2 = (d_along_px / sig_along) * (d_along_px / sig_along) +
                                      (d_perp_px  / sig_perp)  * (d_perp_px  / sig_perp);
                guide_pos_prior = 0.002f + 0.998f * std::exp(-0.5f * norm_d2);
            } else {
                // Free-hand centerline corridor for SmartFiducial fallback:
                // stays generous (+/-18..25% off-center & +/-38% along-axis) so handheld movement always
                // gives smooth tracking feedback while hard achromatic-black rejection blocks printed T/C marks!
                const float dx_c = anc.x_full - 0.5f * static_cast<float>(gray.width - 1);
                const float dy_c = anc.y_full - 0.5f * static_cast<float>(gray.height - 1);
                const float d_along_px = dx_c * gux + dy_c * guy;
                const float d_perp_px  = dx_c * gvx + dy_c * gvy;
                const float r_along_sym = std::max(36.0f, 0.38f * img_along);
                const float r_perp_sym  = std::max(r_perp, 0.22f * img_perp);
                if (cfg_.calibration_mode == LfaCalibrationMode::SmartFiducial) {
                    const auto sg = computeSmartFiducialGuideGeometry(cfg_, gray.width, gray.height);
                    const float exp_strip_w = sg.portrait ? sg.strip_w_px : sg.strip_h_px;
                    // Reject tiny short printed ticks (< 32% of nominal guide strip width -> still permits 0.5x far-handheld!)
                    if (exp_strip_w > 12.0f && anc.width_full < 0.32f * exp_strip_w) continue;
                }
                const float ell_r2 = (d_along_px / r_along_sym) * (d_along_px / r_along_sym) +
                                     (d_perp_px  / r_perp_sym)  * (d_perp_px  / r_perp_sym);
                if (ell_r2 > 1.0f) continue;

                const float sig_perp_free = std::max(sig_perp, 0.09f * min_img_dim);
                const float norm_perp = d_perp_px / sig_perp_free;
                guide_pos_prior = 0.15f + 0.85f * std::exp(-0.5f * norm_perp * norm_perp);
            }
        }

        // Temporal anchor tracking continuity prior (when live tracking is already locked onto a strip,
        // strongly favor the same Control line rather than hopping to neighboring shadows/lines!)
        float temporal_prior = 1.0f;
        if (has_prev_pose_ && min_img_dim > 1.0f && prev_pose_.px_per_mm > 0.5f) {
            const float d_prev = std::hypot(anc.x_full - prev_ctrl_x_, anc.y_full - prev_ctrl_y_) / min_img_dim;
            const float da_prev = angleDiffMod180(anc.angle_deg, prev_pose_.angle_deg);
            const float d_w = std::exp(-0.5f * (d_prev * d_prev) / (0.055f * 0.055f));
            const float a_w = std::exp(-0.5f * (da_prev * da_prev) / (8.0f * 8.0f));
            temporal_prior = 0.18f + 0.82f * d_w * a_w;
        }

        anc.score = sat_dip * edge_score * chroma_mult * clean_mult * aspect_mult * uniformity * guide_ang_prior * guide_pos_prior * temporal_prior;
        anchors.push_back(anc);
    }

    if (anchors.empty()) return est;

    // 4. Cluster collinear candidates belonging to the same strip/window (e.g., C + T pair!).
    //    Two parallel lines sharing the same bounded white corridor get a strong confirmation bonus.
    for (size_t i = 0; i < anchors.size(); ++i) {
        const float rad = anchors[i].angle_deg * kDegToRad;
        const float ux = std::cos(rad), uy = std::sin(rad);
        const float vx = -uy, vy = ux;
        for (size_t j = 0; j < anchors.size(); ++j) {
            if (i == j) continue;
            if (angleDiffMod180(anchors[i].angle_deg, anchors[j].angle_deg) > 14.0f) continue;
            const float w_ratio = std::max(anchors[i].width_full, anchors[j].width_full) /
                                  std::max(1.0f, std::min(anchors[i].width_full, anchors[j].width_full));
            if (w_ratio > 1.55f) continue;
            const float dx = anchors[j].x_full - anchors[i].x_full;
            const float dy = anchors[j].y_full - anchors[i].y_full;
            const float du = std::abs(dx * ux + dy * uy);
            const float dv = std::abs(dx * vx + dy * vy);
            if (dv < 0.45f * anchors[i].width_full &&
                du > 0.45f * anchors[i].width_full &&
                du < 4.2f * anchors[i].width_full) {
                anchors[i].has_pair = true;
                break;
            }
        }
    }
    for (auto& a : anchors) {
        if (a.has_pair) a.score *= 1.45f;
    }

    std::sort(anchors.begin(), anchors.end(),
              [](const ScoredAnchor& a, const ScoredAnchor& b) { return a.score > b.score; });

    // 5. Promote top window hypotheses (up to 6 distinct corridors) to FULL-RESOLUTION parallel-wall
    //    registration + longitudinal window tracing + 1D membrane-corridor cleanliness verification!
    std::vector<ScoredAnchor> top_unique;
    for (const auto& a : anchors) {
        bool same_corridor = false;
        for (const auto& u : top_unique) {
            if (angleDiffMod180(a.angle_deg, u.angle_deg) < 15.0f &&
                std::hypot(a.x_full - u.x_full, a.y_full - u.y_full) < 3.5f * std::max(a.width_full, u.width_full)) {
                same_corridor = true;
                break;
            }
        }
        if (!same_corridor) {
            top_unique.push_back(a);
            if (top_unique.size() >= 6) break;
        }
    }

    StripPoseEstimate best_est;
    float best_full_score = -1.0f;

    for (const auto& cand : top_unique) {
        const float h_est = cand.width_full;
        if (h_est < 10.0f) continue;

        // 5a. Multi-slice full-resolution parallel wall fitting along flanking white membrane
        const float rad0 = cand.angle_deg * kDegToRad;
        const float ux0 = std::cos(rad0), uy0 = std::sin(rad0);
        const float vx0 = -uy0, vy0 = ux0;

        // Estimate local clean white brightness right beside the anchor line
        float flank_samples[4];
        const float f_off = std::max(cand.line_w_full * 1.6f, 0.35f * h_est);
        flank_samples[0] = sampleBilinearClamped(gray, cand.x_full - f_off * ux0, cand.y_full - f_off * uy0);
        flank_samples[1] = sampleBilinearClamped(gray, cand.x_full + f_off * ux0, cand.y_full + f_off * uy0);
        flank_samples[2] = sampleBilinearClamped(gray, cand.x_full - 1.3f * f_off * ux0, cand.y_full - 1.3f * f_off * uy0);
        flank_samples[3] = sampleBilinearClamped(gray, cand.x_full + 1.3f * f_off * ux0, cand.y_full + 1.3f * f_off * uy0);
        std::sort(flank_samples, flank_samples + 4);
        const float mem_white_est = 0.5f * (flank_samples[2] + flank_samples[3]);
        if (mem_white_est < 75.0f) continue;

        const int slice_h = clampi(static_cast<int>(std::round(h_est * 1.9f)), 24, std::max(gray.width, gray.height));
        const int slice_w = clampi(static_cast<int>(std::round(std::max(5.0f, 0.25f * h_est))), 5, 32);
        const float u_mults[] = {-2.2f, -1.6f, -1.15f, -0.75f, -0.45f, -0.30f, 0.30f, 0.45f, 0.75f, 1.15f, 1.6f, 2.2f};

        std::vector<float> slice_widths;
        std::vector<float> slice_sharps;
        std::vector<Point2f> wall_mids; // (v_shift, u_offset) for fitRobustLineXofY(x=v_shift, y=u_offset)
        const float half_sh = 0.5f * static_cast<float>(slice_h - 1);

        for (float um : u_mults) {
            const float u_off = um * h_est;
            const float sx = cand.x_full + u_off * ux0;
            const float sy = cand.y_full + u_off * uy0;
            if (sx < 4.0f || sy < 4.0f || sx > gray.width - 5.0f || sy > gray.height - 5.0f) continue;

            // Skip slices that fall on dark background or dark Test lines
            const float c_val = sampleBilinearClamped(gray, sx, sy);
            if (c_val < 0.78f * mem_white_est) continue;

            auto sp = tools::sampleOrientedPatch(gray, {sx, sy}, cand.angle_deg, slice_w, slice_h);
            std::vector<float> vprof(static_cast<size_t>(slice_h), 0.0f);
            for (int y = 0; y < slice_h; ++y) {
                const float* row = sp.row(y);
                double s = 0.0;
                for (int x = 0; x < slice_w; ++x) s += row[x];
                vprof[static_cast<size_t>(y)] = static_cast<float>(s / slice_w);
            }

            float v_top = 0.0f, v_bot = 0.0f, sharp = 0.0f;
            if (findWindowWallsByGradient(vprof, 0.5f * h_est, v_top, v_bot, sharp)) {
                const float w_meas = v_bot - v_top;
                if (w_meas > 0.55f * h_est && w_meas < 1.55f * h_est) {
                    slice_widths.push_back(w_meas);
                    slice_sharps.push_back(sharp);
                    const float v_shift = 0.5f * (v_top + v_bot) - half_sh;
                    wall_mids.push_back({v_shift, u_off});
                }
            }
        }

        if (slice_widths.size() < 2) continue;

        std::sort(slice_widths.begin(), slice_widths.end());
        std::sort(slice_sharps.begin(), slice_sharps.end());
        const float h_px = slice_widths[slice_widths.size() / 2];
        const float edge_sharp = slice_sharps[slice_sharps.size() / 2];
        const float ppm = h_px / std::max(0.5f, cfg_.strip_width_mm);

        // Refine strip angle & exact transverse centerline via robust line fit to slice midpoints
        float refined_angle = cand.angle_deg;
        float anc_cx = cand.x_full;
        float anc_cy = cand.y_full;

        if (wall_mids.size() >= 3) {
            auto fit = tools::fitRobustLineXofY(wall_mids, std::max(2.0f, 0.08f * h_px));
            if (fit.valid && fit.inliers >= 3 && std::abs(fit.slope) < 0.25f) {
                const float d_ang = std::atan(fit.slope) * kRadToDeg;
                refined_angle = normalizeAngle180(cand.angle_deg + d_ang);
                anc_cx += fit.intercept * vx0;
                anc_cy += fit.intercept * vy0;
            }
        } else {
            // Simple median v-shift when only 2 slices were valid
            const float avg_v = 0.5f * (wall_mids[0].x + wall_mids[1].x);
            anc_cx += avg_v * vx0;
            anc_cy += avg_v * vy0;
        }

        // 5b. Full-Resolution Longitudinal Membrane Window Tracing along refined centerline
        //     Stops at EITHER persistent dark drop (strip end / handle / deep bevel) OR
        //     loss of parallel +/-H/2 window walls (transition from recessed window onto flat white plastic!).
        const float rad1 = refined_angle * kDegToRad;
        const float ux1 = std::cos(rad1), uy1 = std::sin(rad1);
        const float vx1 = -uy1, vy1 = ux1;

        const float max_walk = std::min(
            static_cast<float>(std::max(gray.width, gray.height)),
            1.10f * cfg_.strip_length_mm * ppm);
        const float step_u = clampf(0.015f * h_px, 1.0f, 2.5f);
        const int max_steps = std::max(10, static_cast<int>(std::ceil(max_walk / step_u)));

        auto measureCorridorAt = [&](float u_off, float& out_center, float& out_wall_drop, bool& out_oob) {
            const float px = anc_cx + u_off * ux1;
            const float py = anc_cy + u_off * uy1;
            if (px < 2.0f || py < 2.0f || px > gray.width - 3.0f || py > gray.height - 3.0f) {
                out_oob = true;
                out_center = 0.0f;
                out_wall_drop = 0.0f;
                return;
            }
            out_oob = false;
            // Average 5 samples across inner 45% of membrane width
            float c_sum = 0.0f;
            for (int k = -2; k <= 2; ++k) {
                const float vo = (static_cast<float>(k) * 0.11f) * h_px;
                c_sum += sampleBilinearClamped(gray, px + vo * vx1, py + vo * vy1);
            }
            out_center = c_sum * 0.2f;

            // Check wall boundary contrast (handles BOTH dark shadow walls AND bright illuminated bevels!)
            float min_t = out_center, max_t = out_center;
            float min_b = out_center, max_b = out_center;
            for (int k = 0; k < 4; ++k) {
                const float vm = (0.45f + 0.09f * static_cast<float>(k)) * h_px;
                const float vt = sampleBilinearClamped(gray, px - vm * vx1, py - vm * vy1);
                const float vb = sampleBilinearClamped(gray, px + vm * vx1, py + vm * vy1);
                min_t = std::min(min_t, vt); max_t = std::max(max_t, vt);
                min_b = std::min(min_b, vb); max_b = std::max(max_b, vb);
            }
            const float wt = std::max(out_center - min_t, 0.75f * (max_t - out_center));
            const float wb = std::max(out_center - min_b, 0.75f * (max_b - out_center));
            out_wall_drop = 0.5f * (wt + wb);
        };

        // Measure reference clean membrane brightness & wall drop just beside the anchor line
        std::vector<float> ref_centers, ref_walls;
        for (float um : {-0.75f, -0.50f, -0.35f, 0.35f, 0.50f, 0.75f}) {
            float c = 0.0f, wd = 0.0f;
            bool oob = false;
            measureCorridorAt(um * h_px, c, wd, oob);
            if (!oob && c >= 0.72f * mem_white_est) {
                ref_centers.push_back(c);
                ref_walls.push_back(wd);
            }
        }
        if (ref_centers.empty()) continue;
        std::sort(ref_centers.begin(), ref_centers.end());
        std::sort(ref_walls.begin(), ref_walls.end());
        const float ref_white = ref_centers[ref_centers.size() / 2];
        const float ref_wall = std::max(8.0f, ref_walls[ref_walls.size() / 2]);

        auto traceEnd = [&](float dir, bool& out_hit_border) -> float {
            out_hit_border = false;
            const int max_dark_gap = std::max(2, static_cast<int>(std::round(0.45f * h_px / step_u)));
            const int max_nowall_gap = std::max(2, static_cast<int>(std::round(0.30f * h_px / step_u)));
            int dark_run = 0;
            int nowall_run = 0;
            float last_good_u = 0.0f;

            for (int st = 1; st <= max_steps; ++st) {
                const float u_cur = dir * static_cast<float>(st) * step_u;
                float c = 0.0f, wd = 0.0f;
                bool oob = false;
                measureCorridorAt(u_cur, c, wd, oob);
                if (oob) {
                    out_hit_border = true;
                    break;
                }

                const bool is_dark = (c < 0.72f * ref_white);
                if (is_dark) {
                    ++dark_run;
                    // On narrow Test lines we keep going until dark_run > max_dark_gap
                    if (dark_run > max_dark_gap) break;
                } else {
                    dark_run = 0;
                    const bool has_walls = (wd >= std::max(6.0f, 0.28f * ref_wall));
                    if (!has_walls) {
                        ++nowall_run;
                        if (nowall_run > max_nowall_gap) break;
                    } else {
                        nowall_run = 0;
                        last_good_u = u_cur;
                    }
                }
            }
            return last_good_u;
        };

        bool hit_border_pos = false;
        bool hit_border_neg = false;
        float u_pos = traceEnd(+1.0f, hit_border_pos);
        float u_neg = traceEnd(-1.0f, hit_border_neg);

        // Anchor quantification box length deterministically relative to the Control line & expected
        // Test-line distance so noisy shadows along the strip never cause bounding-box telescoping!
        const float max_phys_len = cfg_.strip_length_mm * ppm;
        float vis_len = u_pos - u_neg;
        if (vis_len < 1.6f * h_px) continue; // Too short to be an LFA membrane window
        bool was_clamped = false;
        if (cfg_.fixed_box_from_control) {
            float max_test_off_mm = 5.0f;
            if (cfg_.test_spacing_mode == LfaTestSpacingMode::StripWidthMult) {
                max_test_off_mm = std::max(4.5f, std::abs(cfg_.test_offset_strip_mult) * cfg_.strip_width_mm);
            } else {
                for (const auto& tl : cfg_.test_lines) {
                    max_test_off_mm = std::max(max_test_off_mm, std::abs(tl.offset_mm));
                }
            }
            // Asymmetric Control-anchored span (applies identically to Landscape & Portrait):
            //   - Test side: clears the entire finite Beta window + Step-2 ALS flank (~14.0 mm default)
            //   - Control (other) side: tight 4.0 mm (~96 px at 24 px/mm) clears Control's outer shoulder
            //     + Step-2 local ALS baseline without extending past the cassette end-wall!
            const float want_test_mm = clampf(max_test_off_mm + 9.0f, 13.0f, cfg_.strip_length_mm * 0.80f);
            const float want_other_mm = clampf(4.0f, 3.0f, cfg_.strip_length_mm * 0.25f);
            float want_neg = -want_test_mm * ppm;
            float want_pos = want_other_mm * ppm;
            // In Guided mode with an active Control-side prior, strictly place the longer Test-side span
            // along the assumed Test direction. When control_side is Auto/disabled (unguided or SmartFiducial),
            // fall back to whichever side of Control has more membrane!
            bool test_on_pos = false;
            if (guide.active && guide.has_control_side_prior) {
                test_on_pos = (angleDiffMod360(refined_angle, guide.guide_angle_deg) > 90.0f);
            } else {
                test_on_pos = (std::abs(u_pos) > std::abs(u_neg) * 1.08f);
            }
            if (test_on_pos) {
                std::swap(want_neg, want_pos);
                want_neg = -want_neg;
                want_pos = -want_pos;
            }
            // Cap both ends tightly to [want_neg, want_pos] (never extend past Control-anchored bounds),
            // while respecting shorter real strip/cassette walls traced by `traceEnd` (never poke into dark desk!).
            u_neg = std::max(u_neg, want_neg);
            u_pos = std::min(u_pos, want_pos);
            vis_len = u_pos - u_neg;
            was_clamped = true;
            if (vis_len < 1.6f * h_px) continue;
        } else if (vis_len > max_phys_len) {
            was_clamped = true;
            float want_neg = -cfg_.control_guess_norm_x * max_phys_len;
            float want_pos = (1.0f - cfg_.control_guess_norm_x) * max_phys_len;
            if (guide.active && guide.has_control_side_prior && angleDiffMod360(refined_angle, guide.guide_angle_deg) > 90.0f) {
                std::swap(want_neg, want_pos);
                want_neg = -want_neg;
                want_pos = -want_pos;
            }
            if (u_neg <= want_neg && u_pos >= want_pos) {
                u_neg = want_neg;
                u_pos = want_pos;
            } else {
                const float half_keep = 0.5f * max_phys_len;
                const float mid_u = 0.5f * (u_neg + u_pos);
                u_neg = std::max(u_neg, mid_u - half_keep);
                u_pos = std::min(u_pos, u_neg + max_phys_len);
            }
            vis_len = u_pos - u_neg;
        }

        float final_angle = refined_angle;
        float u_mid = 0.5f * (u_neg + u_pos);
        float win_cx = anc_cx + u_mid * ux1;
        float win_cy = anc_cy + u_mid * uy1;
        float anc_norm_x = (0.0f - u_neg) / std::max(1.0f, vis_len);

        if (guide.active && guide.has_control_side_prior) {
            if (angleDiffMod360(final_angle, guide.guide_angle_deg) > 90.0f) {
                final_angle = normalizeAngle180(final_angle + 180.0f);
                anc_norm_x = 1.0f - anc_norm_x;
            }
        } else if (std::abs(u_pos) > std::abs(u_neg) * 1.12f) {
            final_angle = normalizeAngle180(refined_angle + 180.0f);
            anc_norm_x = 1.0f - anc_norm_x;
        }

        // 5b-2. Stage-2 High-Confidence Full-Corridor Parallel-Wall Refinement!
        //       Now that we know the full visible strip/window span `vis_len`, resample 15 evenly spaced
        //       full-resolution transverse slices across the ENTIRE window (full lever arm!), jointly
        //       fitting BOTH top and bottom strip/window edges for sub-0.15 deg orientation & exact scale!
        float fine_h_px = h_px;
        float fine_ppm = ppm;
        float fine_sharp = edge_sharp;
        int fine_wall_inliers = static_cast<int>(slice_widths.size());
        {
            const float frad = final_angle * kDegToRad;
            const float fux = std::cos(frad), fuy = std::sin(frad);
            const float fvx = -fuy, fvy = fux;
            const int f_sh = clampi(static_cast<int>(std::round(h_px * 1.85f)), 24, std::max(gray.width, gray.height));
            const int f_sw = clampi(static_cast<int>(std::round(std::max(5.0f, 0.22f * h_px))), 5, 28);
            const float half_fsh = 0.5f * static_cast<float>(f_sh - 1);

            std::vector<Point2f> pts_top, pts_bot, pts_mid;
            std::vector<float> f_widths, f_sharps;
            constexpr int kFineSlices = 15;
            for (int si = 0; si < kFineSlices; ++si) {
                const float frac = 0.08f + 0.84f * (static_cast<float>(si) / static_cast<float>(kFineSlices - 1));
                const float u_rel = (frac - 0.5f) * vis_len;
                const float sx = win_cx + u_rel * fux;
                const float sy = win_cy + u_rel * fuy;
                if (sx < 4.0f || sy < 4.0f || sx > gray.width - 5.0f || sy > gray.height - 5.0f) continue;

                // Skip slices landing directly on dark Control or Test bands
                const float c_val = sampleBilinearClamped(gray, sx, sy);
                if (c_val < 0.78f * ref_white) continue;

                auto sp = tools::sampleOrientedPatch(gray, {sx, sy}, final_angle, f_sw, f_sh);
                std::vector<float> vprof(static_cast<size_t>(f_sh), 0.0f);
                for (int y = 0; y < f_sh; ++y) {
                    const float* row = sp.row(y);
                    double s = 0.0;
                    for (int x = 0; x < f_sw; ++x) s += row[x];
                    vprof[static_cast<size_t>(y)] = static_cast<float>(s / f_sw);
                }

                float vt = 0.0f, vb = 0.0f, sh = 0.0f;
                if (findWindowWallsByGradient(vprof, 0.5f * h_px, vt, vb, sh)) {
                    const float wm = vb - vt;
                    if (wm > 0.72f * h_px && wm < 1.32f * h_px) {
                        pts_top.push_back({vt - half_fsh, u_rel});
                        pts_bot.push_back({vb - half_fsh, u_rel});
                        pts_mid.push_back({0.5f * (vt + vb) - half_fsh, u_rel});
                        f_widths.push_back(wm);
                        f_sharps.push_back(sh);
                    }
                }
            }

            if (pts_mid.size() >= 4) {
                const float mad_tol = std::max(1.5f, 0.05f * h_px);
                auto fit_m = tools::fitRobustLineXofY(pts_mid, mad_tol);
                auto fit_t = tools::fitRobustLineXofY(pts_top, mad_tol);
                auto fit_b = tools::fitRobustLineXofY(pts_bot, mad_tol);

                float use_slope = 0.0f;
                float use_intercept = 0.0f;
                bool use_fit = false;

                if (fit_t.valid && fit_b.valid && fit_t.inliers >= 4 && fit_b.inliers >= 4 &&
                    std::abs(fit_t.slope - fit_b.slope) < 0.07f) {
                    use_slope = 0.5f * (fit_t.slope + fit_b.slope);
                    use_intercept = 0.5f * (fit_t.intercept + fit_b.intercept);
                    fine_wall_inliers = std::min(fit_t.inliers, fit_b.inliers);
                    use_fit = true;
                } else if (fit_m.valid && fit_m.inliers >= 4 && std::abs(fit_m.slope) < 0.18f) {
                    use_slope = fit_m.slope;
                    use_intercept = fit_m.intercept;
                    fine_wall_inliers = fit_m.inliers;
                    use_fit = true;
                }

                if (use_fit && std::abs(use_slope) < 0.18f) {
                    const float d_ang = std::atan(use_slope) * kRadToDeg;
                    final_angle = normalizeAngle180(final_angle + d_ang);
                    win_cx += use_intercept * fvx;
                    win_cy += use_intercept * fvy;
                    std::sort(f_widths.begin(), f_widths.end());
                    std::sort(f_sharps.begin(), f_sharps.end());
                    fine_h_px = f_widths[f_widths.size() / 2];
                    fine_ppm = fine_h_px / std::max(0.5f, cfg_.strip_width_mm);
                    fine_sharp = f_sharps[f_sharps.size() / 2];
                }
            }
        }

        // Project Control tick mark onto the Stage-2 refined oriented window's +u axis
        // (only when a static Control-side tick mark prior is active — disabled in SmartFiducial mode!)
        if (guide.active && guide.has_control_side_prior) {
            const float frad = final_angle * kDegToRad;
            const float fux = std::cos(frad), fuy = std::sin(frad);
            const float tick_u_from_center = (guide.tick_x - win_cx) * fux + (guide.tick_y - win_cy) * fuy;
            const float tick_norm_x = 0.5f + tick_u_from_center / std::max(1.0f, vis_len);
            if (tick_norm_x >= 0.05f && tick_norm_x <= 0.95f) {
                anc_norm_x = tick_norm_x;
            }
        }

        // Check whether the final quantification window corners clip past camera borders
        // (Only treat raw border contact as clipped if the strip wasn't already longer than strip_length_mm!)
        bool clipped = (!was_clamped) && (hit_border_pos || hit_border_neg);
        if (!clipped) {
            const float half_l = 0.5f * vis_len;
            const float half_w = 0.5f * fine_h_px;
            const float frad = final_angle * kDegToRad;
            const float ca = std::cos(frad), sa = std::sin(frad);
            const float sx[4] = {-half_l, half_l, half_l, -half_l};
            const float sy[4] = {-half_w, -half_w, half_w, half_w};
            const float m = cfg_.edge_margin_px;
            for (int i = 0; i < 4; ++i) {
                const float ix = win_cx + sx[i] * ca - sy[i] * sa;
                const float iy = win_cy + sx[i] * sa + sy[i] * ca;
                if (ix < m || iy < m || ix > (gray.width - 1 - m) || iy > (gray.height - 1 - m)) {
                    clipped = true;
                    break;
                }
            }
        }

        // 5c. 1D-vs-2D Membrane Corridor Cleanliness Verification (kills printed text "COVID-19",
        //     QR codes, barcodes, icons, and watch dials!).
        //     A real LFA membrane (even with strong C & T bands!) is nearly piecewise-constant across v
        //     at every u, and mostly bright clean nitrocellulose along [u_neg, u_pos].
        const int n_check = 24;
        float sum_trans_std = 0.0f;
        int quiet_bright_cnt = 0;
        for (int ci = 0; ci < n_check; ++ci) {
            const float frac = (static_cast<float>(ci) + 0.5f) / static_cast<float>(n_check);
            const float u_c = u_neg + frac * vis_len;
            const float px = anc_cx + u_c * ux1;
            const float py = anc_cy + u_c * uy1;
            float vals[7];
            float m_v = 0.0f;
            for (int k = 0; k < 7; ++k) {
                const float vo = ((static_cast<float>(k) - 3.0f) * 0.095f) * h_px; // covers [-0.285H .. +0.285H]
                vals[k] = sampleBilinearClamped(gray, px + vo * vx1, py + vo * vy1);
                m_v += vals[k];
            }
            m_v /= 7.0f;
            float var_v = 0.0f;
            for (int k = 0; k < 7; ++k) {
                const float dv = vals[k] - m_v;
                var_v += dv * dv;
            }
            const float std_v = std::sqrt(var_v / 7.0f);
            sum_trans_std += std_v;
            if (m_v >= 0.78f * ref_white && std_v <= 0.10f * ref_white) {
                ++quiet_bright_cnt;
            }
        }
        const float mean_trans_std_frac = (sum_trans_std / static_cast<float>(n_check)) / std::max(20.0f, ref_white);
        const float quiet_frac = static_cast<float>(quiet_bright_cnt) / static_cast<float>(n_check);

        // Printed text, QR codes, and busy dials have high 2D transverse variance (>0.12) or low quiet white (<0.42).
        // Achromatic (zero-chroma) candidates must meet an even tighter 1D cleanliness bar to prevent
        // false locks on black/gray packaging seams, barcodes, or printed lines while still admitting carbon-black strips.
        const float max_std_allowed = guide.active
            ? ((cand.chroma_purity < 0.10f) ? 0.105f : 0.160f)
            : ((cand.chroma_purity < 0.10f) ? 0.085f : 0.135f);
        if (mean_trans_std_frac > max_std_allowed || quiet_frac < 0.40f) continue;

        // Check wall-width consistency across slices (machined strips/windows have parallel walls!)
        const float w_iqr = (slice_widths.back() - slice_widths.front()) / std::max(1.0f, h_px);
        const float wall_parallel_mult = 1.0f / (1.0f + 2.0f * w_iqr);

        // In guided mode, also reward windows whose refined centerline passes close to the tick mark
        float win_guide_bonus = 1.0f;
        if (guide.active && min_img_dim > 1.0f) {
            const float frad = final_angle * kDegToRad;
            const float fvx = -std::sin(frad), fvy = std::cos(frad);
            const float tick_perp_px = std::abs((guide.tick_x - win_cx) * fvx + (guide.tick_y - win_cy) * fvy);
            const float tick_perp_frac = tick_perp_px / min_img_dim;
            const float sig_p = std::max(0.03f, cfg_.guide_pos_sigma_frac);
            win_guide_bonus = 0.15f + 0.85f * std::exp(-0.5f * (tick_perp_frac * tick_perp_frac) / (sig_p * sig_p));
        }

        // Score full-resolution verified corridor: strongly rewards 1D-clean bounded membrane windows!
        const float vis_aspect = vis_len / std::max(1.0f, h_px);
        const float corridor_bonus = clampf(vis_aspect / 3.2f, 0.5f, 1.35f) *
                                     clampf(static_cast<float>(slice_widths.size()) / 5.0f, 0.5f, 1.25f) *
                                     (1.0f / (1.0f + 14.0f * mean_trans_std_frac)) *
                                     clampf(quiet_frac / 0.65f, 0.5f, 1.35f) *
                                     wall_parallel_mult * win_guide_bonus;
        const float full_score = cand.score * corridor_bonus;

        if (full_score > best_full_score) {
            best_full_score = full_score;
            best_est.found = true;
            best_est.clipped_edge = clipped;
            best_est.pose.valid = true;
            best_est.pose.cx = win_cx;
            best_est.pose.cy = win_cy;
            best_est.pose.angle_deg = final_angle;
            best_est.pose.px_per_mm = fine_ppm;
            best_est.measured_length_px = vis_len;
            best_est.measured_width_px = fine_h_px;
            best_est.edge_sharpness = fine_sharp;
            best_est.wall_inliers = fine_wall_inliers;
            best_est.control_hint_norm_x = clampf(anc_norm_x, 0.15f, 0.85f);
            best_est.candidate_score = full_score;
        }
    }

    return best_est;
}

LfaComputer::StripPoseEstimate LfaComputer::detectStripIlluminationFlattened(const ImageF32& gray) const {
    StripPoseEstimate est;
    if (gray.empty()) return est;

    // 1. Anti-aliased downsample to <= 240 px max dimension
    float ds_scale = 1.0f;
    auto small = tools::downsampleToMaxDim(gray, 240, ds_scale);

    // 2. Illumination flattening: subtract large local box background so steep lighting ramps
    //    and dim exposures never fool Otsu thresholding, while remaining >> strip width even zoomed in!
    const int bg_k = std::max(45, static_cast<int>(std::round(0.75f * static_cast<float>(std::min(small.width, small.height)))));
    auto local_bg = tools::boxFilter(small, bg_k, bg_k);
    ImageF32 flat(small.width, small.height);
    float min_f = std::numeric_limits<float>::infinity();
    float max_f = -std::numeric_limits<float>::infinity();
    for (size_t i = 0; i < small.size(); ++i) {
        const float v = small.data[i] - local_bg.data[i];
        flat.data[i] = v;
        if (v < min_f) min_f = v;
        if (v > max_f) max_f = v;
    }

    // Empty / flat scene guard (no bright strip present above background)
    if ((max_f - min_f) < 18.0f || max_f < 10.0f) return est;

    float thresh = tools::computeOtsuThreshold(flat, min_f, max_f, 256);
    if (thresh < 5.0f) thresh = std::max(5.0f, 0.30f * max_f);

    const int min_area = std::max(30, static_cast<int>(0.004f * static_cast<float>(small.size())));
    auto regions = tools::findConnectedRegions(flat, thresh, min_area, true);
    if (regions.empty()) return est;

    // 3. Select best elongated strip candidate matching expected aspect ratio
    const float expected_aspect = cfg_.strip_length_mm / std::max(0.5f, cfg_.strip_width_mm);
    const float min_aspect = std::max(1.8f, expected_aspect * 0.40f);
    const float max_aspect = expected_aspect * 2.4f;

    const tools::RegionStats* best_reg = nullptr;
    float best_score = -1.0f;
    for (const auto& r : regions) {
        if (r.minor_length < 2.5f) continue;
        const float aspect = r.major_length / r.minor_length;
        if (aspect < min_aspect || aspect > max_aspect) continue;
        // Prefer strong contrast & plausible aspect ratio
        const float aspect_pen = 1.0f / (1.0f + std::abs(aspect - expected_aspect) / expected_aspect);
        const float score = static_cast<float>(r.area) * std::max(1.0f, r.mean_value) * aspect_pen;
        if (score > best_score) {
            best_score = score;
            best_reg = &r;
        }
    }
    if (!best_reg) return est;

    est.found = true;
    est.pose.valid = true;
    est.pose.cx = best_reg->centroid_x / ds_scale;
    est.pose.cy = best_reg->centroid_y / ds_scale;
    est.pose.angle_deg = best_reg->angle_deg;
    est.measured_length_px = best_reg->major_length / ds_scale;
    est.measured_width_px = best_reg->minor_length / ds_scale;
    est.pose.px_per_mm = est.measured_width_px / std::max(0.5f, cfg_.strip_width_mm);

    // 4. Full-resolution sub-pixel derivative-peak refinement of strip width (px_per_mm) & center (cx, cy).
    //    Gradient-peak edge localization is immune to steep shadows and exposure scaling!
    const int probe_h = clampi(static_cast<int>(std::round(est.measured_width_px * 1.9f)), 32, gray.height);
    const int probe_w = clampi(static_cast<int>(std::round(est.measured_length_px * 0.45f)), 32, gray.width);
    auto vprobe = tools::sampleOrientedPatch(gray, {est.pose.cx, est.pose.cy}, est.pose.angle_deg, probe_w, probe_h);
    std::vector<float> y_prof(static_cast<size_t>(probe_h), 0.0f);
    for (int y = 0; y < probe_h; ++y) {
        const float* row = vprobe.row(y);
        double s = 0.0;
        for (int x = 0; x < probe_w; ++x) s += row[x];
        y_prof[static_cast<size_t>(y)] = static_cast<float>(s / probe_w);
    }

    float y_rise = 0.0f, y_fall = 0.0f, v_sharp = 0.0f;
    if (findSubpixelEdgesByGradient(y_prof, y_rise, y_fall, v_sharp)) {
        est.edge_sharpness = v_sharp;
        const float refined_w = y_fall - y_rise;
        if (refined_w > 0.5f * est.measured_width_px && refined_w < 1.6f * est.measured_width_px) {
            est.measured_width_px = refined_w;
            est.pose.px_per_mm = refined_w / std::max(0.5f, cfg_.strip_width_mm);
            const float y_shift = 0.5f * (y_rise + y_fall) - 0.5f * static_cast<float>(probe_h - 1);
            const auto nc = tools::patchToImage(
                {0.5f * static_cast<float>(probe_w - 1), 0.5f * static_cast<float>(probe_h - 1) + y_shift},
                {est.pose.cx, est.pose.cy}, est.pose.angle_deg, probe_w, probe_h);
            est.pose.cx = nc.x;
            est.pose.cy = nc.y;
        }
    }

    // Longitudinal edge refinement
    const int hprobe_len = clampi(static_cast<int>(std::round(est.pose.px_per_mm * cfg_.strip_length_mm * 1.35f)), 60, gray.width);
    const int hprobe_band = clampi(static_cast<int>(std::round(est.measured_width_px * 0.45f)), 8, gray.height);
    auto hprobe = tools::sampleOrientedPatch(gray, {est.pose.cx, est.pose.cy}, est.pose.angle_deg, hprobe_len, hprobe_band);
    std::vector<float> x_prof(static_cast<size_t>(hprobe_len), 0.0f);
    for (int x = 0; x < hprobe_len; ++x) {
        double s = 0.0;
        for (int y = 0; y < hprobe_band; ++y) s += hprobe.at(x, y);
        x_prof[static_cast<size_t>(x)] = static_cast<float>(s / hprobe_band);
    }

    float x_rise = 0.0f, x_fall = 0.0f, h_sharp = 0.0f;
    if (findSubpixelEdgesByGradient(x_prof, x_rise, x_fall, h_sharp)) {
        const float refined_len = x_fall - x_rise;
        if (refined_len > 0.5f * est.measured_length_px && refined_len < 2.2f * est.measured_length_px) {
            est.measured_length_px = refined_len;
            const float x_shift = 0.5f * (x_rise + x_fall) - 0.5f * static_cast<float>(hprobe_len - 1);
            const auto nc = tools::patchToImage(
                {0.5f * static_cast<float>(hprobe_len - 1) + x_shift, 0.5f * static_cast<float>(hprobe_band - 1)},
                {est.pose.cx, est.pose.cy}, est.pose.angle_deg, hprobe_len, hprobe_band);
            est.pose.cx = nc.x;
            est.pose.cy = nc.y;
        }
    }

    // 5. Check whether the physical strip corners clip past the camera edges
    const float half_l = 0.5f * cfg_.strip_length_mm * est.pose.px_per_mm;
    const float half_w = 0.5f * cfg_.strip_width_mm * est.pose.px_per_mm;
    const float rad = est.pose.angle_deg * (3.14159265358979323846f / 180.0f);
    const float ca = std::cos(rad);
    const float sa = std::sin(rad);
    const float sx[4] = {-half_l, half_l, half_l, -half_l};
    const float sy[4] = {-half_w, -half_w, half_w, half_w};
    const float m = cfg_.edge_margin_px;
    for (int i = 0; i < 4; ++i) {
        const float ix = est.pose.cx + sx[i] * ca - sy[i] * sa;
        const float iy = est.pose.cy + sx[i] * sa + sy[i] * ca;
        if (ix < m || iy < m || ix > (gray.width - 1 - m) || iy > (gray.height - 1 - m)) {
            est.clipped_edge = true;
            break;
        }
    }

    return est;
}

LfaComputer::QuantOutput LfaComputer::quantifyCanonicalPatch(const ImageF32& patch,
                                                             float px_per_mm,
                                                             bool refine_tilt,
                                                             float control_guess_norm_x_override,
                                                             const std::vector<float>* chroma_profile,
                                                             bool linear_diff_mode,
                                                             bool lock_center_y) const {
    QuantOutput q;
    if (patch.empty() || px_per_mm <= 0.0f) return q;

    const int sw_px = std::max(5, static_cast<int>(std::round(cfg_.stripe_width_mm * px_per_mm)));
    const int sh_px = std::max(5, static_cast<int>(std::round(std::min(static_cast<float>(patch.height) * 0.6f,
                                                                       static_cast<float>(sw_px) * 1.2f))));
    const bool dark_stripe = (cfg_.channel != tools::ChannelMode::RedOverGreen);

    // 1. O(1)/px IntegralImage stripe matched filter + fast 3-box Gaussian smoothing
    auto filt = tools::stripeMatchedFilter(patch, sw_px, sh_px, dark_stripe);
    // Suppress top/bottom border rows (matching FlowAnalysisScripts::blurStripe)
    const int border_y = clampi(static_cast<int>(0.15f * patch.height), 1, patch.height / 3);
    for (int y = 0; y < border_y; ++y) {
        std::fill(filt.row(y), filt.row(y) + filt.width, 0.0f);
        std::fill(filt.row(patch.height - 1 - y), filt.row(patch.height - 1 - y) + filt.width, 0.0f);
    }
    const float blur_sx = std::max(1.5f, 0.25f * static_cast<float>(sw_px));
    const float blur_sy = std::max(2.0f, 0.50f * static_cast<float>(sh_px));
    auto blur = tools::fastGaussianBlur2D(filt, blur_sx, blur_sy);

    // 2. Find 2D local maxima and rank by value / DistRank^p (matching Flow direct - LAM.ipynb)
    const int min_spacing = std::max(3, static_cast<int>(std::round(cfg_.min_spacing_mult * sw_px)));
    auto peaks = tools::findLocalMaxima2D(blur, min_spacing, cfg_.min_control_response, 2);
    if (peaks.empty()) return q;

    const float guess_norm_x = (control_guess_norm_x_override >= 0.0f && control_guess_norm_x_override <= 1.0f)
        ? control_guess_norm_x_override
        : cfg_.control_guess_norm_x;
    const float gx = guess_norm_x * static_cast<float>(patch.width - 1);
    const float gy = cfg_.control_guess_norm_y * static_cast<float>(patch.height - 1);

    std::vector<float> dists(peaks.size());
    for (size_t i = 0; i < peaks.size(); ++i) {
        const float dx = static_cast<float>(peaks[i].x) - gx;
        const float dy = static_cast<float>(peaks[i].y) - gy;
        dists[i] = std::sqrt(dx * dx + dy * dy);
    }
    auto dist_ranks = tools::computeRanks(dists);

    size_t best_idx = 0;
    double best_score = -1.0;
    const bool guided_tick = (cfg_.guide_orientation != LfaGuideOrientation::Auto) &&
                             (control_guess_norm_x_override >= 0.0f && control_guess_norm_x_override <= 1.0f);
    for (size_t i = 0; i < peaks.size(); ++i) {
        const double denom = std::pow(static_cast<double>(dist_ranks[i]), static_cast<double>(cfg_.dist_rank_power));
        double prox_weight = 1.0;
        if (guided_tick && px_per_mm > 0.5f) {
            // Steep Gaussian prior around Control tick mark to prevent strong Test lines from stealing Control
            const double dx_mm = std::abs(static_cast<double>(peaks[i].x) - static_cast<double>(gx)) / static_cast<double>(px_per_mm);
            prox_weight = 0.02 + 0.98 * std::exp(-0.5 * (dx_mm * dx_mm) / (1.8 * 1.8));
        }
        const double score = (static_cast<double>(peaks[i].value) * prox_weight) / std::max(1.0, denom);
        if (score > best_score) {
            best_score = score;
            best_idx = i;
        }
    }

    const auto& ctrl_pk = peaks[best_idx];
    q.control_response = ctrl_pk.value;

    // 3. Single-seed half-max BFS flood-fill for sub-pixel Control centroid
    auto reg = tools::measureConnectedRegionBFS(blur, ctrl_pk.x, ctrl_pk.y, ctrl_pk.value * 0.5f, true);
    q.control_x_patch = reg.valid ? reg.weighted_cx : static_cast<float>(ctrl_pk.x);
    q.control_y_patch = lock_center_y
        ? (0.5f * static_cast<float>(patch.height - 1))
        : (reg.valid ? reg.weighted_cy : static_cast<float>(ctrl_pk.y));

    // 4. Optional multi-band sub-degree Control-line tilt refinement
    if (refine_tilt && patch.height >= 25) {
        constexpr int kBands = 5;
        const int y_lo = static_cast<int>(0.20f * patch.height);
        const int y_hi = static_cast<int>(0.80f * patch.height);
        const float band_h = static_cast<float>(y_hi - y_lo) / static_cast<float>(kBands);
        const int search_lo = clampi(static_cast<int>(std::round(q.control_x_patch)) - sw_px, 2, patch.width - 3);
        const int search_hi = clampi(static_cast<int>(std::round(q.control_x_patch)) + sw_px, 2, patch.width - 3);

        std::vector<Point2f> band_peaks;
        band_peaks.reserve(kBands);
        for (int b = 0; b < kBands; ++b) {
            const float by = static_cast<float>(y_lo) + (static_cast<float>(b) + 0.5f) * band_h;
            auto lp = tools::extractLineProfile(
                patch, {static_cast<float>(search_lo), by}, {static_cast<float>(search_hi), by},
                std::max(3.0f, band_h * 0.8f), tools::ProfileAgg::Mean);
            auto inv_b = dark_stripe
                ? tools::adjustIntensity(lp.signal, 0.0f, 255.0f, 255.0f, 0.0f)
                : lp.signal;
            auto smooth_b = tools::rollGaussian1D(inv_b, std::max(1.0f, 0.2f * sw_px));
            auto sp = tools::findMaxPeakInWindow1D(smooth_b, 1, static_cast<int>(smooth_b.size()) - 2);
            if (sp.valid) {
                band_peaks.push_back({static_cast<float>(search_lo) + sp.sub_index, by});
            }
        }
        auto fit = tools::fitRobustLineXofY(band_peaks, 2.5f);
        if (fit.valid && fit.inliers == kBands && std::abs(fit.tilt_deg) < 12.0f) {
            // Only apply tilt refinement when all 5 bands form a tight, low-noise line
            float max_res = 0.0f;
            for (const auto& bp : band_peaks) {
                max_res = std::max(max_res, std::abs(bp.x - (fit.intercept + fit.slope * bp.y)));
            }
            if (max_res < 0.8f) {
                q.tilt_refinement_deg = fit.tilt_deg;
            }
        }
    }

    // 5. Extract 1D Line Profile across canonical patch at y = control_y_patch (exact midline when locked!)
    const float band_w = clampf(cfg_.profile_width_ratio * cfg_.strip_width_mm * px_per_mm,
                                3.0f, static_cast<float>(patch.height) * 0.85f);
    const float prof_y = lock_center_y ? q.control_y_patch : std::round(q.control_y_patch);
    auto prof = tools::extractLineProfile(
        patch, {0.0f, prof_y}, {static_cast<float>(patch.width - 1), prof_y},
        band_w, cfg_.profile_agg, cfg_.profile_quantile);
    const int L = static_cast<int>(prof.signal.size());
    if (L < 20) return q;

    // 6. Invert dark absorption bands -> positive peaks (matching FlowAnalysisScripts.py:231-237)
    std::vector<float> z;
    if (cfg_.channel == tools::ChannelMode::RedOverGreen) {
        z = prof.signal;
    } else if (cfg_.channel == tools::ChannelMode::GreenOverRed) {
        z = tools::adjustIntensity(prof.signal, 0.0f, 1.0f, 255.0f, 0.0f);
    } else {
        z = tools::adjustIntensity(prof.signal, 0.0f, 255.0f, 255.0f, 0.0f);
    }

    auto out_q = quantifyFrom1DProfile(z, q.control_x_patch, q.control_y_patch, q.control_response, px_per_mm, false, chroma_profile, linear_diff_mode);
    out_q.tilt_refinement_deg = q.tilt_refinement_deg;
    return out_q;
}

LfaComputer::QuantOutput LfaComputer::quantifyFrom1DProfile(const std::vector<float>& raw_profile,
                                                            float control_x_px,
                                                            float control_y_px,
                                                            float control_response,
                                                            float px_per_mm,
                                                            bool already_flattened,
                                                            const std::vector<float>* chroma_profile,
                                                            bool linear_diff_mode) const {
    QuantOutput q;
    const int L = static_cast<int>(raw_profile.size());
    if (L < 20 || px_per_mm <= 0.0f) return q;

    q.control_x_patch = control_x_px;
    q.control_y_patch = control_y_px;
    q.control_response = control_response;

    const int sw_px = std::max(5, static_cast<int>(std::round(cfg_.stripe_width_mm * px_per_mm)));
    std::vector<float> z = raw_profile;

    // 1. Step-1 Global Asymmetric Least Squares baseline subtraction (removes ~85-90% of fluctuation)
    const double global_lambda = (cfg_.als_log10_lambda > 0.0)
        ? std::pow(10.0, cfg_.als_log10_lambda)
        : (static_cast<double>(sw_px) * cfg_.als_lambda_factor);
    std::vector<float> global_bg(static_cast<size_t>(L), 0.0f);
    std::vector<float> sig_rel;
    if (!already_flattened) {
        auto z2 = tools::baselineALS(z, global_lambda, cfg_.als_p, cfg_.als_max_iter, cfg_.presmooth_w, 0.0f);
        // 2. Baseline-relative contrast stretching (preserves negative excursions when baseline_clip_negative=false
        //    so Step-2 local shoulder baselines do not suffer upward clipping bias!)
        const auto& stretch_src = cfg_.stretch_smoothed ? z2.smoothed : z;
        if (linear_diff_mode) {
            // Calibrated linear reflectance drop with local multiplicative cast-shadow compensation:
            //   - Unshaded membrane (and uniform glare +g): R_bg(x) == R_bg_ref -> local_shade = 1.0 (exact 255*(R_bg - R_cal)!)
            //   - Localized 3D cassette bezel cast shadow darkening one line: R_bg(x) < R_bg_ref -> dividing by
            //     local_shade = clamp(R_bg(x) / R_bg_ref, 0.30, 1.0) analytically cancels the multiplicative shadow!
            const int i_lo = clampi(static_cast<int>(0.08f * static_cast<float>(L)), 0, L - 1);
            const int i_hi = clampi(static_cast<int>(0.92f * static_cast<float>(L)), i_lo, L - 1);
            std::vector<float> r_bg_inner;
            r_bg_inner.reserve(static_cast<size_t>(i_hi - i_lo + 1));
            for (int i = i_lo; i <= i_hi; ++i) {
                r_bg_inner.push_back(std::max(1.0f, 255.0f - z2.baseline[static_cast<size_t>(i)]));
            }
            float r_bg_ref = 215.0f;
            if (!r_bg_inner.empty()) {
                const size_t p85 = std::min(r_bg_inner.size() - 1,
                                            static_cast<size_t>(std::floor(0.85 * static_cast<double>(r_bg_inner.size()))));
                std::nth_element(r_bg_inner.begin(), r_bg_inner.begin() + static_cast<ptrdiff_t>(p85), r_bg_inner.end());
                r_bg_ref = std::max(30.0f, r_bg_inner[p85]);
            }
            sig_rel.resize(static_cast<size_t>(L));
            for (int i = 0; i < L; ++i) {
                const float r_bg_loc = std::max(1.0f, 255.0f - z2.baseline[static_cast<size_t>(i)]);
                const float local_shade = clampf(r_bg_loc / r_bg_ref, 0.30f, 1.0f);
                float v = (stretch_src[static_cast<size_t>(i)] - z2.baseline[static_cast<size_t>(i)]) / local_shade;
                if (cfg_.baseline_clip_negative && v < 0.0f) v = 0.0f;
                sig_rel[static_cast<size_t>(i)] = v;
            }
        } else {
            sig_rel = tools::adjustIntensity(stretch_src, z2.baseline, 255.0f, 0.0f, 255.0f, cfg_.baseline_clip_negative);
        }
        if (!cfg_.baseline_clip_negative && cfg_.baseline_neg_floor > -1e5f) {
            for (float& v : sig_rel) {
                if (v < cfg_.baseline_neg_floor) v = cfg_.baseline_neg_floor;
            }
        }
        global_bg = std::move(z2.baseline);
    } else {
        // Input is already an exposure-normalized, illumination-flattened burst aggregate of sig_rel_raw!
        sig_rel = z;
    }

    // Preserve pre-suppressNoise illumination-flattened 1D profile for clean multi-frame burst aggregation
    q.sig_rel_raw = sig_rel;

    // Estimate quiet background noise floor via rolling MAD plateau (before suppressNoise!)
    q.bg_noise_mad = tools::estimateBackgroundMAD(sig_rel, 5, 7);

    // 3. Optional nonlinear noise suppression (`suppressNoise`)
    const float nl = cfg_.auto_noise_level
        ? std::max(0.5f, cfg_.auto_noise_sigma_mult * q.bg_noise_mad)
        : cfg_.noise_level;
    if (cfg_.suppression_factor > 1.0f || cfg_.median_window > 1) {
        sig_rel = tools::suppressNoise(sig_rel, cfg_.median_window, nl, cfg_.suppression_factor);
    }

    // 4. Local Gaussian peak averaging (`z3`, width = peak_smooth_mult * stripe_width -> default 0.35*w):
    //    maximizes sensitivity while quelling single-pixel noise spikes without requiring exact peak centering!
    const float quant_w = std::max(1.5f, cfg_.peak_smooth_mult * static_cast<float>(sw_px));
    auto z3 = tools::rollGaussian1D(sig_rel, quant_w);

    // 5. Generalized N-line Voronoi search windows & Step-2 localized shoulder ALS baselines!
    struct LineSlot {
        std::string id;
        float offset_mm;
        float expected_x;
        bool is_control;
        bool auto_search;
    };
    std::vector<LineSlot> slots;
    slots.push_back({"C", 0.0f, q.control_x_patch, true, false});

    // When an explicit Control side is active (non-fiducial Guided or manual control_side) OR when
    // SmartFiducial has locked & verified +u toward Control (`linear_diff_mode == true`), strictly search
    // the negative side of Control (-u). Otherwise search toward the longer interior half of the strip.
    const bool force_neg_side = (resolveEffectiveControlSide(cfg_) != LfaControlSide::Auto) || linear_diff_mode;
    const bool use_auto_dir = cfg_.auto_test_direction && !force_neg_side;
    const float dir_to_center = (q.control_x_patch >= 0.5f * static_cast<float>(L)) ? -1.0f : +1.0f;

    if (cfg_.test_spacing_mode == LfaTestSpacingMode::Auto) {
        // Auto-discover the strongest peak in the open Test zone on the assumed/interior side of Control
        const std::string tid = cfg_.test_lines.empty() ? "T_A" : cfg_.test_lines[0].id;
        const float auto_dir = use_auto_dir ? dir_to_center : -1.0f;
        int search_lo = 2, search_hi = L - 3;
        if (auto_dir < 0.0f) {
            search_lo = clampi(static_cast<int>(std::round(0.06f * static_cast<float>(L))), 2, L - 3);
            search_hi = clampi(static_cast<int>(std::floor(q.control_x_patch - 1.8f * static_cast<float>(sw_px))), search_lo, L - 3);
        } else {
            search_lo = clampi(static_cast<int>(std::ceil(q.control_x_patch + 1.8f * static_cast<float>(sw_px))), 2, L - 3);
            search_hi = clampi(static_cast<int>(std::round(0.94f * static_cast<float>(L))), search_lo, L - 3);
        }
        float auto_x = clampf(q.control_x_patch + auto_dir * 5.0f * px_per_mm,
                              static_cast<float>(search_lo), static_cast<float>(search_hi));
        if (search_hi > search_lo + 4) {
            auto pk_auto = tools::findMaxPeakInWindow1D(z3, search_lo, search_hi);
            if (pk_auto.valid) auto_x = pk_auto.sub_index;
        }
        slots.push_back({tid, (auto_x - q.control_x_patch) / px_per_mm, auto_x, false, true});
    } else if (cfg_.test_spacing_mode == LfaTestSpacingMode::StripWidthMult) {
        // Scale-invariant spacing expressed as a multiple of strip/window width!
        // In Guided mode (Landscape / Portrait), strictly one-sided: LEFT in Landscape, DOWN in Portrait.
        const std::string tid = cfg_.test_lines.empty() ? "T_A" : cfg_.test_lines[0].id;
        const float raw_off = cfg_.test_offset_strip_mult * cfg_.strip_width_mm;
        const float off_mm = force_neg_side
            ? -std::abs(raw_off)
            : (use_auto_dir ? (dir_to_center * std::abs(raw_off)) : raw_off);
        slots.push_back({tid, off_mm, q.control_x_patch + off_mm * px_per_mm, false, false});
    } else {
        for (const auto& tl : cfg_.test_lines) {
            const float off_mm = force_neg_side
                ? -std::abs(tl.offset_mm)
                : (use_auto_dir ? (dir_to_center * std::abs(tl.offset_mm)) : tl.offset_mm);
            slots.push_back({tl.id, off_mm, q.control_x_patch + off_mm * px_per_mm, false, false});
        }
    }

    // Finite-support skewed Beta positional prior along the assumed Test direction:
    //   t = 0 at d_min = cfg_.test_min_dist_mm (default 3.5 mm)        -> weight = 0
    //   t = mode_t = cfg_.test_beta_mode_t (default 0.2) at |exp_off| (5.0 mm) -> exact peak weight = 1.0
    //   t = 1 at d_max = d_min + (d_mode - d_min) / mode_t (11.0 mm)   -> weight = 0 (finite 7.5 mm window!)
    // Concentration k = clamp(mode_t*(1 - mode_t)*(L_win / sigma_mm)^2, 2.0, 40.0) matches local Gaussian
    // width `test_search_sigma_mm` at the peak while guaranteeing alpha > 1, beta > 1 (zero at both ends):
    //   W_Beta(t) = ((t / mode_t)^mode_t * ((1 - t) / (1 - mode_t))^(1 - mode_t))^k
    auto evalTestPosWeight = [&](float cand_x_mm, float exp_off_mm) -> double {
        const float dir_sign = (exp_off_mm >= 0.0f) ? 1.0f : -1.0f;
        const float d_mm = cand_x_mm * dir_sign;
        const float d_mode = std::abs(exp_off_mm);
        const float d_min = std::max(0.0f, cfg_.test_min_dist_mm);
        const float mode_t = clampf(cfg_.test_beta_mode_t, 0.05f, 0.95f);
        const float sig_mm = std::max(0.25f, cfg_.test_search_sigma_mm);
        if (cfg_.test_use_beta && d_mode > d_min + 0.1f) {
            const float win_len_mm = (d_mode - d_min) / mode_t;
            const float d_max = d_min + win_len_mm;
            if (d_mm <= d_min || d_mm >= d_max) return 0.0;
            const double t = static_cast<double>(d_mm - d_min) / static_cast<double>(win_len_mm);
            const double tm = static_cast<double>(mode_t);
            const double ratio = static_cast<double>(win_len_mm) / static_cast<double>(sig_mm);
            const double k = std::max(2.0, std::min(40.0, tm * (1.0 - tm) * ratio * ratio));
            const double log_w = k * (tm * std::log(t / tm) + (1.0 - tm) * std::log((1.0 - t) / (1.0 - tm)));
            return std::exp(log_w);
        }
        const double err = static_cast<double>(cand_x_mm - exp_off_mm);
        const double s = static_cast<double>(sig_mm);
        return std::exp(-0.5 * (err * err) / (s * s));
    };

    // Ratio-based magenta color discriminator: `chroma_profile[x]` holds `G / max(R, B)` (~1.0 on neutral
    // white membrane AND neutral gray shadows, <1.0 on magenta/red/pink/purple dye lines!).
    // White-balanced relative ratio `r_rel = r_peak / r_flank` stays ~1.0 on any neutral shadow under
    // any lighting tint, and drops sharply (<0.95 -> 0.30) on true magenta peaks!
    const bool has_chroma = (chroma_profile != nullptr &&
                             static_cast<int>(chroma_profile->size()) == L &&
                             cfg_.conjugate_color == LfaConjugateColor::Magenta &&
                             cfg_.magenta_ratio_penalty > 0.0f);
    auto evalPeakRelGreenRatio = [&](int idx_g) -> float {
        if (!has_chroma) return -1.0f;
        const int r_pk = std::max(1, sw_px / 4);
        const int fl_off = std::max(4, static_cast<int>(std::round(1.8f * static_cast<float>(sw_px))));
        auto avgWin = [&](int c, int rad) -> float {
            const int lo = clampi(c - rad, 0, L - 1);
            const int hi = clampi(c + rad, lo, L - 1);
            double sum = 0.0;
            for (int i = lo; i <= hi; ++i) sum += (*chroma_profile)[static_cast<size_t>(i)];
            return static_cast<float>(sum / static_cast<double>(hi - lo + 1));
        };
        const float r_pk_val = avgWin(idx_g, r_pk);
        const float r_fl_l = avgWin(idx_g - fl_off, r_pk);
        const float r_fl_r = avgWin(idx_g + fl_off, r_pk);
        const float r_bg = std::max(0.15f, std::max(r_fl_l, r_fl_r));
        return std::max(0.05f, r_pk_val / r_bg);
    };

    // Sort by expected_x ascending so Voronoi midpoints work identically for positive or negative offsets
    std::vector<size_t> order(slots.size());
    for (size_t i = 0; i < slots.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return slots[a].expected_x < slots[b].expected_x;
    });

    std::vector<LfaLineMeasurement> all_meas(slots.size());
    const double local_lambda = global_lambda * std::max(0.25, cfg_.local_als_lambda_mult);
    const double local_p = (cfg_.local_als_p > 0.0) ? cfg_.local_als_p : cfg_.als_p;

    // Odd window width for Warrick chord-window shoulder & AUC detection.
    // When `adaptive_peak_window == true`, iteratively sweep odd window widths from narrow
    // (`adaptive_win_min_mult * sw_px`) upward on the strong Control peak and stop at the knee
    // where peak-normalized marginal AUC gain (dAUC_zero / dw) / H_C drops <= `adaptive_auc_gain_thresh`
    // (stopping immediately if chord collision shrinks span or reduces AUC), then apply `w_opt` to ALL lines!
    int w_auc = std::max(5, static_cast<int>(std::round(cfg_.peak_win_mult * static_cast<float>(sw_px))));
    if (w_auc % 2 == 0) ++w_auc;
    w_auc = std::min(w_auc, std::max(5, L - 2));

    if (cfg_.adaptive_peak_window && L >= 24) {
        int w_min = std::max(9, static_cast<int>(std::round(cfg_.adaptive_win_min_mult * static_cast<float>(sw_px))));
        if (w_min % 2 == 0) ++w_min;
        int w_max = std::max(w_min + 4, static_cast<int>(std::round(cfg_.adaptive_win_max_mult * static_cast<float>(sw_px))));
        // Prevent window from colliding with an adjacent Test line
        if (cfg_.test_min_dist_mm > 0.5f) {
            const int sep_cap = static_cast<int>(std::round(0.95f * cfg_.test_min_dist_mm * px_per_mm));
            if (sep_cap > w_min + 4) w_max = std::min(w_max, sep_cap);
        }
        w_max = std::min(w_max, std::max(w_min, L - 4));
        if (w_max % 2 == 0) --w_max;

        const int c_est = clampi(static_cast<int>(std::round(q.control_x_patch)), 2, L - 3);
        const int c_srch = std::max(2, sw_px / 2);
        int c_pk = c_est;
        for (int i = clampi(c_est - c_srch, 1, L - 2); i <= clampi(c_est + c_srch, 1, L - 2); ++i) {
            if (z3[static_cast<size_t>(i)] > z3[static_cast<size_t>(c_pk)]) c_pk = i;
        }
        const float c_height = z3[static_cast<size_t>(c_pk)];

        if (c_height >= 8.0f && w_max > w_min + 2) {
            const int step_w = std::max(2, 2 * std::max(1, static_cast<int>(std::round(0.14f * static_cast<float>(sw_px)))));
            auto evalCenteredAt = [&](int w_try) -> tools::WindowPeakAUC {
                tools::WindowPeakAUC best_wp;
                const int half_t = (w_try - 1) / 2;
                for (int sh = -2; sh <= 2; ++sh) {
                    const int st = c_pk + sh - half_t;
                    if (st < 0 || st + w_try > L) continue;
                    auto wp = tools::evalWindowAUC(z3, st, w_try, false, cfg_.peak_edge_precision);
                    if (!wp.valid || c_pk < wp.x1 || c_pk > wp.x2) continue;
                    if (!best_wp.valid || wp.auc > best_wp.auc) best_wp = wp;
                }
                return best_wp;
            };

            int best_w = w_auc;
            double prev_auc = -1.0;
            int prev_span = -1;
            int prev_w = w_min;
            bool found_knee = false;

            for (int w_try = w_min; w_try <= w_max; w_try += step_w) {
                auto wp = evalCenteredAt(w_try);
                if (!wp.valid) continue;
                const int span = wp.x2 - wp.x1;
                if (prev_auc >= 0.0) {
                    // Chord-collision guard: if expanding `w` caused shoulders to collapse or AUC to drop, stop at prev_w!
                    if (span < prev_span - 2 || wp.auc < prev_auc) {
                        best_w = prev_w;
                        found_knee = true;
                        break;
                    }
                    const double dw = static_cast<double>(w_try - prev_w);
                    const double norm_gain = ((wp.auc - prev_auc) / std::max(1.0, dw)) / static_cast<double>(c_height);
                    if (norm_gain <= static_cast<double>(cfg_.adaptive_auc_gain_thresh)) {
                        best_w = w_try;
                        found_knee = true;
                        break;
                    }
                }
                prev_auc = wp.auc;
                prev_span = span;
                prev_w = w_try;
            }
            if (!found_knee && prev_auc >= 0.0) {
                best_w = prev_w;
            }
            if (best_w % 2 == 0) ++best_w;
            w_auc = clampi(best_w, 9, std::max(9, L - 2));
        }
    }

    q.peak_window_px = w_auc;
    q.peak_window_mm = static_cast<float>(w_auc) / px_per_mm;
    const int half_w_auc = w_auc / 2;
    // Scale Step-2 local ALS shoulder window cleanly so it always clears the active Warrick window
    const float bg_half_w = std::max(cfg_.local_bg_win_mult * static_cast<float>(sw_px),
                                     0.72f * static_cast<float>(w_auc));

    for (size_t oi = 0; oi < order.size(); ++oi) {
        const size_t si = order[oi];
        const auto& sl = slots[si];

        // Voronoi half-space bounds separating adjacent target lines (prevents multi-line crosstalk)
        float vor_lo_f = static_cast<float>(std::max(4, sw_px / 2));
        float vor_hi_f = static_cast<float>(L - 1 - std::max(4, sw_px / 2));
        if (oi > 0) {
            const float mid_left = 0.5f * (slots[order[oi - 1]].expected_x + sl.expected_x);
            vor_lo_f = std::max(vor_lo_f, mid_left);
        }
        if (oi + 1 < order.size()) {
            const float mid_right = 0.5f * (sl.expected_x + slots[order[oi + 1]].expected_x);
            vor_hi_f = std::min(vor_hi_f, mid_right);
        }

        // For Test lines, locate the peak using a finite-support skewed Beta positional prior along the
        // assumed Test direction (0 at d_min = 3.5 mm, peak 1.0 at mode_t = 0.2 -> 5.0 mm, 0 at d_max = 11.0 mm,
        // giving a finite 5 * (5.0 - 3.5) = 7.5 mm search window!). Control line anchoring stays untouched.
        float anchor_x = sl.expected_x;
        bool found_warrick_cand = false;
        int best_warrick_idx = -1;
        const float beta_mode_t = clampf(cfg_.test_beta_mode_t, 0.05f, 0.95f);
        const bool use_beta_win = (!sl.is_control && !sl.auto_search && cfg_.test_use_beta &&
                                   std::abs(sl.offset_mm) > cfg_.test_min_dist_mm + 0.1f);
        const float min_excl_px = use_beta_win
            ? std::max(1.8f * static_cast<float>(sw_px), cfg_.test_min_dist_mm * px_per_mm)
            : (1.8f * static_cast<float>(sw_px));
        const float max_dist_px = use_beta_win
            ? ((cfg_.test_min_dist_mm + (std::abs(sl.offset_mm) - cfg_.test_min_dist_mm) / beta_mode_t) * px_per_mm)
            : static_cast<float>(L);
        if (!sl.is_control && !sl.auto_search && cfg_.test_search_sigma_mm > 0.0f) {
            float z_lo_f = vor_lo_f;
            float z_hi_f = vor_hi_f;
            // Enforce finite Beta search window [d_min, d_max] = [3.5 mm, 11.0 mm] along assumed direction
            if (sl.offset_mm < 0.0f) {
                z_hi_f = std::min(z_hi_f, q.control_x_patch - min_excl_px);
                if (use_beta_win) z_lo_f = std::max(z_lo_f, q.control_x_patch - max_dist_px);
            } else {
                z_lo_f = std::max(z_lo_f, q.control_x_patch + min_excl_px);
                if (use_beta_win) z_hi_f = std::min(z_hi_f, q.control_x_patch + max_dist_px);
            }
            const int z_lo = clampi(static_cast<int>(std::ceil(z_lo_f)), 2, L - 3);
            const int z_hi = clampi(static_cast<int>(std::floor(z_hi_f)), z_lo, L - 3);
            if (z_hi - z_lo >= 6) {
                // Configurable noise-floor threshold (# of MADs + optional floor); defaults to 0.0 for honest noise parity
                const float min_pull_amp = std::max(cfg_.min_peak_mad_mult * q.bg_noise_mad,
                                                    cfg_.min_peak_abs_floor);
                struct ScoredCand {
                    int global_idx;
                    float sub_x;
                    float height;
                };
                std::vector<ScoredCand> scands;

                if (cfg_.local_bg_mode == LfaLocalBgMode::Warrick) {
                    // Unified Warrick Test scan: slide Control's shoulder window `w_auc` across the entire
                    // [3.5, 11.0] mm Beta search region, collecting EVERY valid Warrick chord-window peak!
                    const int z_pad_lo = clampi(z_lo - half_w_auc, 0, L - 1);
                    const int z_pad_hi = clampi(z_hi + half_w_auc, z_pad_lo, L - 1);
                    const int z_pad_n = z_pad_hi - z_pad_lo + 1;
                    const int eff_w = std::min(w_auc, z_pad_n);
                    if (eff_w >= 5) {
                        std::vector<float> z3_pad(z3.begin() + z_pad_lo, z3.begin() + z_pad_hi + 1);
                        // Use subtract_chord=true during candidate discovery so any Step-1 global-ALS
                        // pedestal or residual drift cancels identically across [3.5, 11.0] mm!
                        auto wpks = tools::findPeaksWindowAUC(z3_pad, eff_w, true, cfg_.peak_edge_precision);
                        scands.reserve(wpks.size());
                        for (const auto& wp : wpks) {
                            const int gp = z_pad_lo + wp.peak_index;
                            if (gp < z_lo || gp > z_hi) continue;
                            // Deduplicate by peak_index (keeping first = highest-AUC Warrick window per crest)
                            bool dup = false;
                            for (const auto& ex : scands) {
                                if (ex.global_idx == gp) { dup = true; break; }
                            }
                            if (!dup) {
                                // Use true local peak prominence above the Warrick shoulder chord (`peak_max - chord_at_peak`)
                                // so any Step-1 global-ALS pedestal or residual linear drift cancels identically!
                                const float local_h = std::max(0.0f, wp.peak_max - wp.chord_at_peak);
                                scands.push_back({gp, static_cast<float>(z_pad_lo) + wp.peak_sub_index, local_h});
                            }
                        }
                    }
                } else {
                    std::vector<float> z_sub(z3.begin() + z_lo, z3.begin() + z_hi + 1);
                    const int neigh = std::max(3, sw_px / 2);
                    auto cands = tools::findPeaks1D({}, z_sub, neigh, 0.0f, false, false);
                    scands.reserve(cands.size());
                    for (const auto& c : cands) {
                        const int gp = z_lo + c.index;
                        scands.push_back({gp, static_cast<float>(gp), c.y});
                    }
                }

                if (!scands.empty()) {
                    std::vector<float> dists(scands.size());
                    for (size_t ci = 0; ci < scands.size(); ++ci) {
                        dists[ci] = std::abs(scands[ci].sub_x - sl.expected_x);
                    }
                    std::vector<float> dranks;
                    if (cfg_.test_dist_rank_power > 0.0f) {
                        dranks = tools::computeRanks(dists);
                    }

                    double best_score = -1.0;
                    float best_x = sl.expected_x;
                    int best_idx = -1;
                    float best_val = -1.0f;

                    for (size_t ci = 0; ci < scands.size(); ++ci) {
                        const float val = std::max(0.0f, scands[ci].height);
                        if (val < min_pull_amp) continue;
                        const float cand_x_mm = (scands[ci].sub_x - q.control_x_patch) / px_per_mm;
                        const double pos_w = evalTestPosWeight(cand_x_mm, sl.offset_mm);
                        if (pos_w <= 1e-6) continue;
                        double rank_div = 1.0;
                        if (cfg_.test_dist_rank_power > 0.0f) {
                            rank_div = std::pow(static_cast<double>(dranks[ci]),
                                                static_cast<double>(cfg_.test_dist_rank_power));
                        }
                        const double sc_base = (static_cast<double>(val) * pos_w) / std::max(1.0, rank_div);
                        double chroma_mult = 1.0;
                        if (has_chroma) {
                            const float r_rel = evalPeakRelGreenRatio(scands[ci].global_idx);
                            if (r_rel > 0.0f) {
                                // Pure smooth continuous ratio penalty: score / (G / max(R, B))^p (zero hard thresholds/clamps!)
                                const double ratio_pen = std::pow(static_cast<double>(r_rel),
                                                                  static_cast<double>(cfg_.magenta_ratio_penalty));
                                chroma_mult = 1.0 / std::max(0.05, ratio_pen);
                            }
                        }
                        const double sc = sc_base * chroma_mult;
                        if (sc > best_score) {
                            best_score = sc;
                            best_x = scands[ci].sub_x;
                            best_idx = scands[ci].global_idx;
                            best_val = val;
                        }
                    }
                    if (best_idx >= 0 && best_val >= min_pull_amp) {
                        anchor_x = best_x;
                        if (cfg_.local_bg_mode == LfaLocalBgMode::Warrick) {
                            found_warrick_cand = true;
                            best_warrick_idx = best_idx;
                        }
                    }
                }
            }
        }

        const int win_lo = clampi(static_cast<int>(std::floor(anchor_x - bg_half_w)), 0, L - 1);
        const int win_hi = clampi(static_cast<int>(std::ceil(anchor_x + bg_half_w)), 0, L - 1);
        if (win_hi - win_lo < 5) continue;

        // Constrained local peak refinement window centered on `anchor_x` and clipped to Voronoi + Beta window
        const float half_search = sl.is_control ? (0.5f * sw_px) : (0.5f * bg_half_w);
        float s_lo_f = std::max(anchor_x - half_search, vor_lo_f);
        float s_hi_f = std::min(anchor_x + half_search, vor_hi_f);
        if (!sl.is_control && !sl.auto_search) {
            if (sl.offset_mm < 0.0f) {
                s_hi_f = std::min(s_hi_f, q.control_x_patch - min_excl_px);
                if (use_beta_win) s_lo_f = std::max(s_lo_f, q.control_x_patch - max_dist_px);
            } else {
                s_lo_f = std::max(s_lo_f, q.control_x_patch + min_excl_px);
                if (use_beta_win) s_hi_f = std::min(s_hi_f, q.control_x_patch + max_dist_px);
            }
        }
        if (s_lo_f > s_hi_f) {
            s_lo_f = anchor_x - 2.0f;
            s_hi_f = anchor_x + 2.0f;
        }

        const int s_lo_g = clampi(static_cast<int>(std::ceil(s_lo_f)), 0, L - 1);
        const int s_hi_g = clampi(static_cast<int>(std::floor(s_hi_f)), s_lo_g, L - 1);

        // ALWAYS apply Step-2 localized shoulder ALS baseline first so that `y = 0` is the clean
        // local shoulder baseline (removing any broad residual conjugate pedestal!) for BOTH `als` and `warrick`!
        std::vector<float> local_slice(sig_rel.begin() + win_lo, sig_rel.begin() + win_hi + 1);
        auto local_als = tools::baselineALS(local_slice, local_lambda, local_p, cfg_.als_max_iter, cfg_.presmooth_w, 0.0f);

        const int s_lo = clampi(s_lo_g - win_lo, 0, static_cast<int>(local_slice.size()) - 1);
        const int s_hi = clampi(s_hi_g - win_lo, s_lo, static_cast<int>(local_slice.size()) - 1);

        std::vector<float> diff(local_slice.size());
        for (size_t k = 0; k < local_slice.size(); ++k) {
            diff[k] = z3[static_cast<size_t>(win_lo) + k] - local_als.baseline[k];
        }

        // Build padded local-ALS-subtracted curve for Warrick chord-window peak & shoulder analysis
        const int pad_lo = clampi(s_lo_g - half_w_auc, 0, L - 1);
        const int pad_hi = clampi(s_hi_g + half_w_auc, pad_lo, L - 1);
        std::vector<float> diff_pad(static_cast<size_t>(pad_hi - pad_lo + 1));
        for (int gi = pad_lo; gi <= pad_hi; ++gi) {
            const int bi = clampi(gi - win_lo, 0, static_cast<int>(local_als.baseline.size()) - 1);
            diff_pad[static_cast<size_t>(gi - pad_lo)] = z3[static_cast<size_t>(gi)] - local_als.baseline[static_cast<size_t>(bi)];
        }

        LfaLineMeasurement m;
        m.id = sl.id;
        m.expected_x_mm = sl.offset_mm;
        m.peak_x_mm = sl.offset_mm;
        m.left_x_mm = (static_cast<float>(s_lo_g) - q.control_x_patch) / px_per_mm;
        m.right_x_mm = (static_cast<float>(s_hi_g) - q.control_x_patch) / px_per_mm;

        // Helper: find best Warrick window.auc peak on `diff_pad` whose peak_index lies inside [s_lo_g..s_hi_g].
        // When `use_beta_score == true`, ranks every valid Warrick peak by `height * W_Beta * M_chroma`
        // (matching the full-region scan) instead of unweighted AUC!
        auto findBestWarrickPeakInRange = [&](int target_pk_g, bool require_near_target, bool use_beta_score) -> tools::WindowPeakAUC {
            tools::WindowPeakAUC best;
            const int cn = static_cast<int>(diff_pad.size());
            const int eff_w = std::min(w_auc, cn);
            if (eff_w < 5) return best;
            auto wpks = tools::findPeaksWindowAUC(diff_pad, eff_w, false, cfg_.peak_edge_precision);
            const int near_tol = std::max(2, sw_px / 2);
            double best_sc = -1.0;
            for (const auto& wp : wpks) {
                const int gp = pad_lo + wp.peak_index;
                if (gp < s_lo_g || gp > s_hi_g) continue;
                if (require_near_target && std::abs(gp - target_pk_g) > near_tol) continue;
                if (!use_beta_score) {
                    best = wp;
                    best.x1 += pad_lo;
                    best.x2 += pad_lo;
                    best.peak_index += pad_lo;
                    best.peak_sub_index += static_cast<float>(pad_lo);
                    return best; // Already sorted descending by auc, then peak_max!
                }
                const float val = std::max(0.0f, wp.peak_max - wp.chord_at_peak);
                const float cand_x_mm = (static_cast<float>(pad_lo) + wp.peak_sub_index - q.control_x_patch) / px_per_mm;
                const double pos_w = evalTestPosWeight(cand_x_mm, sl.offset_mm);
                if (pos_w <= 1e-6) continue;
                double chroma_mult = 1.0;
                if (has_chroma) {
                    const float r_rel = evalPeakRelGreenRatio(gp);
                    if (r_rel > 0.0f) {
                        const double ratio_pen = std::pow(static_cast<double>(r_rel),
                                                          static_cast<double>(cfg_.magenta_ratio_penalty));
                        chroma_mult = 1.0 / std::max(0.05, ratio_pen);
                    }
                }
                const double sc = static_cast<double>(val) * pos_w * chroma_mult;
                if (sc > best_sc) {
                    best_sc = sc;
                    best = wp;
                    best.x1 += pad_lo;
                    best.x2 += pad_lo;
                    best.peak_index += pad_lo;
                    best.peak_sub_index += static_cast<float>(pad_lo);
                }
            }
            return best;
        };

        bool has_peak = false;
        if (cfg_.local_bg_mode == LfaLocalBgMode::Warrick) {
            // Pure Warrick method on Step-2 local-ALS-subtracted curve (`y = 0` is the local ALS baseline).
            // No apples-to-oranges fallback: if zero valid Warrick peaks exist, honestly report 0.0 / edges_valid=false.
            tools::WindowPeakAUC wp;
            if (!sl.is_control && !sl.auto_search && cfg_.test_search_sigma_mm > 0.0f) {
                if (found_warrick_cand && best_warrick_idx >= 0) {
                    wp = findBestWarrickPeakInRange(best_warrick_idx, true, false);
                }
                if (!wp.valid) {
                    wp = findBestWarrickPeakInRange(-1, false, true);
                }
            } else {
                wp = findBestWarrickPeakInRange(-1, false, false);
            }
            if (wp.valid) {
                has_peak = true;
                const int local_pk_i = clampi(wp.peak_index - win_lo, 0, static_cast<int>(local_als.baseline.size()) - 1);
                const float local_bg = local_als.baseline[static_cast<size_t>(local_pk_i)];
                m.peak_x_mm = (wp.peak_sub_index - q.control_x_patch) / px_per_mm;
                m.left_x_mm = (static_cast<float>(wp.x1) - q.control_x_patch) / px_per_mm;
                m.right_x_mm = (static_cast<float>(wp.x2) - q.control_x_patch) / px_per_mm;
                m.edges_valid = true;
                m.peak_hi = z3[static_cast<size_t>(wp.peak_index)];
                m.peak_lo = local_bg;
                m.signal = std::max(0.0f, m.peak_hi - m.peak_lo);
                // Raw pixel-unit AUC along canonical x-axis (no guessed-scale division error!)
                m.auc = std::max(0.0, wp.auc);
            }
        } else {
            // Classic two-step ALS peak height + Warrick shoulder edges [left_x_mm, right_x_mm]
            auto pk = tools::findMaxPeakInWindow1D(diff, s_lo, s_hi);
            if (pk.valid) {
                has_peak = true;
                const int global_i = win_lo + pk.index;
                const float peak_x_px = static_cast<float>(win_lo) + pk.sub_index;
                m.peak_x_mm = (peak_x_px - q.control_x_patch) / px_per_mm;
                m.peak_hi = z3[static_cast<size_t>(global_i)];
                m.peak_lo = local_als.baseline[static_cast<size_t>(pk.index)];
                m.signal = std::max(0.0f, m.peak_hi - m.peak_lo);

                auto wp = findBestWarrickPeakInRange(global_i, true, false);
                int auc_lo_l = s_lo;
                int auc_hi_l = s_hi;
                if (wp.valid) {
                    m.left_x_mm = (static_cast<float>(wp.x1) - q.control_x_patch) / px_per_mm;
                    m.right_x_mm = (static_cast<float>(wp.x2) - q.control_x_patch) / px_per_mm;
                    m.edges_valid = true;
                    auc_lo_l = clampi(wp.x1 - win_lo, 0, static_cast<int>(diff.size()) - 1);
                    auc_hi_l = clampi(wp.x2 - win_lo, auc_lo_l, static_cast<int>(diff.size()) - 1);
                }

                if (cfg_.compute_auc) {
                    std::vector<float> pos_diff(diff.size());
                    for (size_t k = 0; k < diff.size(); ++k) pos_diff[k] = std::max(0.0f, diff[k]);
                    m.auc = tools::trapezoidAUC({}, pos_diff, auc_lo_l, auc_hi_l);
                }
            }
        }

        if (has_peak) {
            // Compute SNR & vicinity-boosted line call confidence in [0, 1]
            const float noise_floor = std::max(0.5f, q.bg_noise_mad);
            m.snr = m.signal / noise_floor;
            const float snr_norm = m.snr / std::max(1.0f, cfg_.min_line_snr);
            const float snr_conf = 1.0f - std::exp(-0.5f * snr_norm * snr_norm);
            float spacing_conf = 1.0f;
            if (!sl.is_control) {
                if (sl.auto_search) {
                    spacing_conf = 0.85f;
                } else {
                    spacing_conf = 0.25f + 0.75f * static_cast<float>(evalTestPosWeight(m.peak_x_mm, m.expected_x_mm));
                }
            }
            float chroma_conf = 1.0f;
            if (!sl.is_control && has_chroma && m.signal > 1.0f) {
                const int pk_idx_g = clampi(static_cast<int>(std::round(q.control_x_patch + m.peak_x_mm * px_per_mm)), 0, L - 1);
                const float r_rel = evalPeakRelGreenRatio(pk_idx_g);
                if (r_rel > 0.0f) {
                    const double ratio_pen = std::pow(static_cast<double>(r_rel),
                                                      static_cast<double>(cfg_.magenta_ratio_penalty));
                    const float amp_w = m.signal / (m.signal + 18.0f); // Smooth C-infinity weight in [0..1)
                    chroma_conf = static_cast<float>(1.0 + amp_w * (0.25 - 0.55 * std::min(1.5, ratio_pen)));
                }
            }
            m.confidence = clampf(snr_conf * spacing_conf * chroma_conf, 0.0f, 1.0f);
        }
        all_meas[si] = m;
    }

    q.control = all_meas[0];
    q.control.ratio_to_control = 1.0f;
    q.control.auc_ratio_to_control = 1.0;

    // Anchor coordinate origin strictly on the 1D-refined Control peak (instead of coarse 2D BFS centroid)
    // so q.control_x_patch, q.x_mm = 0, and back-projected image overlays align to the exact sub-pixel!
    const float ctrl_shift_mm = q.control.peak_x_mm;
    if (std::isfinite(ctrl_shift_mm) && std::abs(ctrl_shift_mm) < 2.0f) {
        const float refined_cx = clampf(q.control_x_patch + ctrl_shift_mm * px_per_mm, 0.0f, static_cast<float>(L - 1));
        const float applied_mm = (refined_cx - q.control_x_patch) / px_per_mm;
        q.control_x_patch = refined_cx;
        q.control.peak_x_mm -= applied_mm;
        q.control.left_x_mm -= applied_mm;
        q.control.right_x_mm -= applied_mm;
        for (size_t i = 1; i < all_meas.size(); ++i) {
            all_meas[i].peak_x_mm -= applied_mm;
            all_meas[i].left_x_mm -= applied_mm;
            all_meas[i].right_x_mm -= applied_mm;
        }
    }

    const float c_sig = q.control.signal;
    const double c_auc = q.control.auc;
    for (size_t i = 1; i < all_meas.size(); ++i) {
        auto m = all_meas[i];
        m.ratio_to_control = (c_sig > 1e-6f) ? (m.signal / c_sig) : 0.0f;
        m.auc_ratio_to_control = (c_auc > 1e-6) ? (m.auc / c_auc) : 0.0;
        q.tests.push_back(m);
    }

    // Store physical x_mm axis + profile series
    q.x_mm.resize(static_cast<size_t>(L));
    for (int i = 0; i < L; ++i) {
        q.x_mm[static_cast<size_t>(i)] = (static_cast<float>(i) - q.control_x_patch) / px_per_mm;
    }
    q.raw_profile = std::move(z);
    q.global_bg = std::move(global_bg);
    q.sig_rel = std::move(sig_rel);
    q.smoothed = std::move(z3);
    q.valid = true;
    return q;
}

std::string LfaComputer::buildDataJson(const Pose2D& pose, const QuantOutput& q,
                                       float focus_var, float glare_frac,
                                       const RollingStats& rolling,
                                       float strip_len_px, float strip_wid_px,
                                       float ctrl_world_x, float ctrl_world_y,
                                       const CalibrationStats* cal) const {
    const bool emit_auc = cfg_.compute_auc || (cfg_.local_bg_mode == LfaLocalBgMode::Warrick);
    const float ctrl_norm_x = (q.x_mm.size() > 1)
        ? clampf(q.control_x_patch / static_cast<float>(q.x_mm.size() - 1), 0.0f, 1.0f)
        : 0.66f;
    std::string out;
    out.reserve(800);
    out += "{\"pose\":{\"valid\":";
    out += pose.valid ? "true" : "false";
    out += ",\"cx\":"; appendNum(out, pose.cx, 2);
    out += ",\"cy\":"; appendNum(out, pose.cy, 2);
    out += ",\"control_x\":"; appendNum(out, ctrl_world_x, 2);
    out += ",\"control_y\":"; appendNum(out, ctrl_world_y, 2);
    out += ",\"angle_deg\":"; appendNum(out, pose.angle_deg, 3);
    out += ",\"px_per_mm\":"; appendNum(out, pose.px_per_mm, 3);
    out += ",\"strip_length_px\":"; appendNum(out, strip_len_px, 1);
    out += ",\"strip_width_px\":"; appendNum(out, strip_wid_px, 1);
    out += ",\"control_norm_x\":"; appendNum(out, ctrl_norm_x, 4);
    out += "},\"display\":{\"plot_y_max\":"; appendNum(out, cfg_.plot_y_max, 1);
    out += ",\"plot_asinh\":"; out += cfg_.plot_asinh ? "true" : "false";
    out += ",\"plot_asinh_cofactor\":"; appendNum(out, cfg_.plot_asinh_cofactor, 2);
    out += ",\"crop_pad_trans_px\":"; appendNum(out, cfg_.crop_pad_trans_px, 1);
    out += ",\"crop_pad_long_px\":"; appendNum(out, cfg_.crop_pad_long_px, 1);
    out += ",\"profile_width_ratio\":"; appendNum(out, cfg_.profile_width_ratio, 3);
    out += "},\"quality\":{\"focus_var\":"; appendNum(out, focus_var, 2);
    out += ",\"glare_fraction\":"; appendNum(out, glare_frac, 4);
    out += ",\"bg_noise_mad\":"; appendNum(out, q.bg_noise_mad, 3);
    out += ",\"peak_window_px\":"; out += std::to_string(q.peak_window_px);
    out += ",\"peak_window_mm\":"; appendNum(out, q.peak_window_mm, 2);
    out += ",\"burst_frames\":"; out += std::to_string(rolling.used_frames);
    out += ",\"rolling_buffer_count\":"; out += std::to_string(rolling.buffer_count);
    out += ",\"rolling_target\":"; out += std::to_string(rolling.target_frames);
    out += ",\"rolling_culled\":"; out += std::to_string(rolling.culled_frames);
    out += ",\"key_frame_index\":"; out += std::to_string(rolling.key_frame_index);
    if (cal != nullptr) {
        auto calModeStr = [](LfaCalibrationMode m) -> const char* {
            switch (m) {
                case LfaCalibrationMode::LinearSrgb: return "linear_srgb";
                case LfaCalibrationMode::SmartFiducial: return "smart_fiducial";
                case LfaCalibrationMode::Legacy: default: return "legacy";
            }
        };
        out += "},\"calibration\":{\"mode\":\""; out += calModeStr(cal->requested_mode);
        out += "\",\"applied\":"; out += cal->applied ? "true" : "false";
        out += ",\"fallback\":\""; out += jsonEscape(cal->fallback);
        out += "\",\"hydration_state\":\""; out += (cal->hydration_state == LfaHydrationState::Dry) ? "dry" : "wet";
        out += "\",\"scan_mode\":\""; out += (cal->scan_mode == LfaScanMode::GlideLowerEnvelope) ? "glide_lower_envelope" : "stationary";
        out += "\",\"control_side\":\""; out += controlSideToString(cal->requested_control_side);
        out += "\",\"effective_control_side\":\""; out += controlSideToString(cal->effective_control_side);
        out += "\",\"fiducials_flipped_180\":"; out += cal->fiducials_flipped_180 ? "true" : "false";
        out += ",\"fiducials_upstream\":"; out += cal->fiducials_upstream ? "true" : "false";
        out += ",\"fiducials_found\":"; out += std::to_string(cal->fiducials_found);
        out += ",\"psf_sigma_mm\":"; appendNum(out, cal->psf_sigma_mm, 3);
        out += ",\"ccm_fit_rmse\":"; appendNum(out, cal->ccm_fit_rmse, 4);
        out += ",\"shading_asymmetry\":"; appendNum(out, cal->shading_asymmetry, 4);
        out += ",\"black_asymmetry\":"; appendNum(out, cal->black_asymmetry, 2);
        out += ",\"perspective_tilt_deg\":"; appendNum(out, cal->perspective_tilt_deg, 2);
        out += ",\"strip_offset_u_mm\":"; appendNum(out, cal->strip_offset_u_mm, 3);
        out += ",\"strip_offset_v_mm\":"; appendNum(out, cal->strip_offset_v_mm, 3);
        out += ",\"strip_skew_deg\":"; appendNum(out, cal->strip_skew_deg, 2);
        out += ",\"view_angle_deg\":"; appendNum(out, cal->view_angle_deg, 2);
        out += ",\"angle_span_deg\":"; appendNum(out, rolling.angle_span_deg, 2);
        out += ",\"glare_slope_pct\":"; appendNum(out, rolling.glare_slope_pct, 2);
        out += ",\"blank_reflectance\":"; appendNum(out, cal->blank_reflectance, 4);
        out += ",\"fiducial_consistency_ok\":"; out += cal->fiducial_consistency_ok ? "true" : "false";
        out += ",\"glare_warning\":"; out += cal->glare_warning ? "true" : "false";
        out += ",\"strip_p98_rgb\":"; appendNum(out, cal->strip_p98_rgb, 1);
        out += ",\"w90_max_rgb\":"; appendNum(out, cal->w90_max_rgb, 1);
        out += ",\"w90_twist_pct\":"; appendNum(out, cal->w90_twist_pct, 2);
        out += ",\"k05_spread_pct\":"; appendNum(out, cal->k05_spread_pct, 2);
        out += ",\"crf_loo_max_pct\":"; appendNum(out, cal->crf_loo_max_pct, 2);
        out += ",\"neutral_chroma_dev_pct\":"; appendNum(out, cal->neutral_chroma_dev_pct, 2);
        out += ",\"dynamic_range_dn\":"; appendNum(out, cal->dynamic_range_dn, 1);
        out += ",\"warning_code\":\""; out += jsonEscape(cal->warning_code);
        out += "\",\"warning_message\":\""; out += jsonEscape(cal->warning_message);
        out += "\",\"device_id\":\""; out += jsonEscape(cal->device_id);
        out += "\"";
    }
    out += "},\"device_id\":\"";
    out += jsonEscape((cal != nullptr) ? cal->device_id : std::string{});
    out += "\",\"control\":{\"id\":\"C\",\"signal\":"; appendNum(out, q.control.signal, 3);
    out += ",\"peak_hi\":"; appendNum(out, q.control.peak_hi, 3);
    out += ",\"peak_lo\":"; appendNum(out, q.control.peak_lo, 3);
    out += ",\"peak_x_mm\":"; appendNum(out, q.control.peak_x_mm, 3);
    out += ",\"left_x_mm\":"; appendNum(out, q.control.left_x_mm, 3);
    out += ",\"right_x_mm\":"; appendNum(out, q.control.right_x_mm, 3);
    out += ",\"edges_valid\":"; out += q.control.edges_valid ? "true" : "false";
    out += ",\"visual_score\":"; appendNum(out, q.control.visual_score, 2);
    if (emit_auc) {
        out += ",\"auc\":"; appendNum(out, q.control.auc, 2);
    }
    out += ",\"matched_response\":"; appendNum(out, q.control_response, 2);
    out += "},\"lines\":[";
    for (size_t i = 0; i < q.tests.size(); ++i) {
        if (i > 0) out.push_back(',');
        const auto& t = q.tests[i];
        out += "{\"id\":\""; out += jsonEscape(t.id);
        out += "\",\"signal\":"; appendNum(out, t.signal, 3);
        out += ",\"ratio_to_control\":"; appendNum(out, t.ratio_to_control, 4);
        out += ",\"peak_hi\":"; appendNum(out, t.peak_hi, 3);
        out += ",\"peak_lo\":"; appendNum(out, t.peak_lo, 3);
        out += ",\"expected_x_mm\":"; appendNum(out, t.expected_x_mm, 2);
        out += ",\"peak_x_mm\":"; appendNum(out, t.peak_x_mm, 3);
        out += ",\"left_x_mm\":"; appendNum(out, t.left_x_mm, 3);
        out += ",\"right_x_mm\":"; appendNum(out, t.right_x_mm, 3);
        out += ",\"edges_valid\":"; out += t.edges_valid ? "true" : "false";
        out += ",\"snr\":"; appendNum(out, t.snr, 2);
        out += ",\"confidence\":"; appendNum(out, t.confidence, 3);
        if (emit_auc) {
            out += ",\"auc\":"; appendNum(out, t.auc, 2);
            out += ",\"auc_ratio_to_control\":"; appendNum(out, t.auc_ratio_to_control, 4);
        }
        out += ",\"visual_score\":"; appendNum(out, t.visual_score, 2);
        out.push_back('}');
    }
    out += "]}";
    return out;
}

void LfaComputer::appendOverlays(ResultPacket& pkt, const Pose2D& pose, int patch_w, int patch_h,
                                 float step, float canon_ppm, const QuantOutput* q,
                                 const std::string& box_color,
                                 float overlay_ctrl_x_patch,
                                 float overlay_ctrl_y_patch,
                                 float overlay_scale_to_ref) const {
    auto toImg = [&](const OverlayPrimitive& ov) {
        return tools::transformOverlayPatchToImage(ov, {pose.cx, pose.cy}, pose.angle_deg, patch_w, patch_h, step, step);
    };

    // Strip bounding box (automatically becomes rotated 4-corner polygon in image coordinates!)
    pkt.overlays.push_back(toImg(OverlayPrimitive::makeRect(
        0.0f, 0.0f, static_cast<float>(patch_w - 1), static_cast<float>(patch_h - 1),
        "strip_box", box_color, 2.5f, false)));

    if (!q || !q->valid) return;

    const float px_per_mm = (canon_ppm > 0.5f) ? canon_ppm : cfg_.canonical_px_per_mm;
    const float half_band = 0.5f * cfg_.profile_width_ratio * cfg_.strip_width_mm * px_per_mm;
    const float cx = (overlay_ctrl_x_patch >= 0.0f) ? overlay_ctrl_x_patch : q->control_x_patch;
    const float cy = (overlay_ctrl_y_patch >= 0.0f) ? overlay_ctrl_y_patch : q->control_y_patch;
    const float inv_scale = (overlay_scale_to_ref > 0.5f && overlay_scale_to_ref < 2.0f)
        ? (1.0f / overlay_scale_to_ref)
        : 1.0f;

    // Scan corridor centerline + dashed upper/lower bounds
    pkt.overlays.push_back(toImg(OverlayPrimitive::makeLine(
        0.0f, cy, static_cast<float>(patch_w - 1), cy, "scan_center", "#38bdf8", 1.5f, false)));
    pkt.overlays.push_back(toImg(OverlayPrimitive::makeLine(
        0.0f, cy - half_band, static_cast<float>(patch_w - 1), cy - half_band, "scan_bound", "#38bdf8", 1.0f, true)));
    pkt.overlays.push_back(toImg(OverlayPrimitive::makeLine(
        0.0f, cy + half_band, static_cast<float>(patch_w - 1), cy + half_band, "scan_bound", "#38bdf8", 1.0f, true)));

    // Place clean single-letter C and T labels on the SAME side of the LFA strip,
    // offset one reference letter height (1.2x baseFont) further away from the line
    // so the 2x-sized letters sit cleanly off to the side of the strip:
    //   - Portrait (horizontal lines): both anchored cleanly to the RIGHT of the strip
    //   - Landscape (vertical lines): both anchored cleanly ABOVE the strip
    const float min_dim = static_cast<float>(std::max(1, std::min(pkt.width, pkt.height)));
    const float base_font = std::max(12.0f, std::round(min_dim * 0.022f));
    const float ref_letter_h = std::round(base_font * 1.2f);
    auto placeSameSideLabel = [ref_letter_h](const OverlayPrimitive& img_line, float& lx, float& ly) {
        if (img_line.coords.size() < 4) return;
        const float x0 = img_line.coords[0], y0 = img_line.coords[1];
        const float x1 = img_line.coords[2], y1 = img_line.coords[3];
        if (std::abs(y1 - y0) >= std::abs(x1 - x0)) {
            const bool p0_top = (y0 <= y1);
            lx = (p0_top ? x0 : x1) - 0.65f * ref_letter_h;
            ly = (p0_top ? y0 : y1) - (10.0f + ref_letter_h);
        } else {
            const bool p1_right = (x1 >= x0);
            lx = (p1_right ? x1 : x0) + (10.0f + ref_letter_h);
            ly = (p1_right ? y1 : y0) + 0.72f * ref_letter_h;
        }
    };

    // Control line marker (exact sub-pixel 1D peak in the live frame's patch) + clean "C" label
    {
        auto ctrl_line = toImg(OverlayPrimitive::makeLine(
            cx, 0.0f, cx, static_cast<float>(patch_h - 1),
            "control_line", "#ef4444", 2.5f, false, ""));
        float lx = 0.0f, ly = 0.0f;
        placeSameSideLabel(ctrl_line, lx, ly);
        pkt.overlays.push_back(std::move(ctrl_line));
        pkt.overlays.push_back(OverlayPrimitive::makeText(lx, ly, "C", "control_line_label", "#b91c1c"));
    }

    // Test line markers (exact round-trip from 1D profile back to live patch) + clean "T" label on same side
    const bool single_test = (q->tests.size() == 1);
    for (const auto& t : q->tests) {
        const float rel_mm = t.peak_x_mm - q->control.peak_x_mm;
        const float tx = cx + rel_mm * px_per_mm * inv_scale;
        auto img_line = toImg(OverlayPrimitive::makeLine(
            tx, 0.0f, tx, static_cast<float>(patch_h - 1),
            "test_line", "#a855f7", 2.0f, false, ""));
        float lx = 0.0f, ly = 0.0f;
        placeSameSideLabel(img_line, lx, ly);
        pkt.overlays.push_back(std::move(img_line));
        pkt.overlays.push_back(OverlayPrimitive::makeText(
            lx, ly, single_test ? "T" : t.id, "test_line_label", "#7e22ce"));
    }
}

void LfaComputer::appendViewfinderGuideOverlays(ResultPacket& pkt, int img_w, int img_h) const {
    const float res_scale = clampf(static_cast<float>(std::min(img_w, img_h)) / 720.0f, 0.75f, 2.0f);

    // In SmartFiducial mode, replace the Control-line tick mark with the elongated LFA strip rectangle
    // plus the 4 fiducial guide square outlines (using the exact same computeSmartFiducialGuideGeometry
    // as Tier-1 upstream search, strictly in raw-frame pixel coordinates and invariant to UI viewZoom!).
    if (cfg_.calibration_mode == LfaCalibrationMode::SmartFiducial) {
        const auto sg = computeSmartFiducialGuideGeometry(cfg_, img_w, img_h);
        const float half_sq = 0.5f * sg.sq_px;
        const float guide_lw = std::max(1.5f, 2.2f * res_scale);

        // Elongated LFA strip rectangle (clear visual orientation indicator for Portrait vs Landscape)
        pkt.overlays.push_back(OverlayPrimitive::makeRect(
            sg.strip_cx - 0.5f * sg.strip_w_px,
            sg.strip_cy - 0.5f * sg.strip_h_px,
            sg.strip_w_px,
            sg.strip_h_px,
            "guide_perimeter", "rgba(226,232,240,0.85)", std::max(1.5f, 1.8f * res_scale), true));

        // 4 Fiducial corner guide squares [TL, TR, BL, BR]: no cluttering text labels;
        // cyan/blue uniquely highlights the all-gray orientation anchor corner.
        const char* roles[4] = {"guide_fid_tl", "guide_fid_tr", "guide_fid_bl", "guide_fid_br"};
        const char* colors[4] = {"rgba(239,68,68,0.92)", "rgba(239,68,68,0.92)", "rgba(239,68,68,0.92)", "rgba(56,189,248,0.95)"};
        for (int i = 0; i < 4; ++i) {
            const float fx = sg.corners[static_cast<size_t>(i)].x;
            const float fy = sg.corners[static_cast<size_t>(i)].y;
            pkt.overlays.push_back(OverlayPrimitive::makeRect(
                fx - half_sq, fy - half_sq, sg.sq_px, sg.sq_px,
                roles[i], colors[i], guide_lw, true, ""));
        }
        return;
    }

    const ViewfinderGuide g = computeViewfinderGuide(cfg_, img_w, img_h);
    if (!g.active) return;
    // Scale thickness smoothly with image resolution (UI view zoom keeps strokes crisp via FIAViewport/viewBox)
    const float lw = cfg_.guide_line_width * res_scale;
    const float dot_r = cfg_.guide_dot_radius * res_scale;

    // 1. Thin solid blue outer perimeter marking the LFA analysis zone (helps hold a consistent distance)
    if (g.perim_w > 4.0f && g.perim_h > 4.0f) {
        const float perim_lw = std::max(1.5f, lw * 0.42f);
        pkt.overlays.push_back(OverlayPrimitive::makeRect(
            g.perim_x, g.perim_y, g.perim_w, g.perim_h,
            "guide_perimeter", cfg_.guide_perimeter_color, perim_lw, false));
    }
    // 2. Bold dashed yellow centerline emitted symmetrically outward from the Control intersection
    pkt.overlays.push_back(OverlayPrimitive::makeLine(
        g.tick_x, g.tick_y, g.axis_x1, g.axis_y1,
        "guide_axis", cfg_.guide_color, lw, true));
    pkt.overlays.push_back(OverlayPrimitive::makeLine(
        g.tick_x, g.tick_y, g.axis_x2, g.axis_y2,
        "guide_axis", cfg_.guide_color, lw, true));
    // Control-line guide: same thickness `lw`, pleasant blue, 100% mirror-symmetric dashing about centerline
    if (cfg_.guide_tick_dot) {
        pkt.overlays.push_back(OverlayPrimitive::makeCircle(
            g.tick_x, g.tick_y, dot_r,
            "guide_tick", cfg_.guide_tick_color, lw, false, ""));
        auto center_pt = OverlayPrimitive::makePoint(
            g.tick_x, g.tick_y, "guide_tick_center", cfg_.guide_tick_color);
        center_pt.stroke_width = lw * 0.5f;
        pkt.overlays.push_back(std::move(center_pt));
    } else {
        // 5 exact mirror-symmetric opaque blue dashes across [-tick_half, +tick_half] centered on (tick_x, tick_y),
        // emitted AFTER `guide_axis` so the blue Control guide renders cleanly ON TOP of the yellow centerline.
        const float dx = 0.5f * (g.tick_x2 - g.tick_x1);
        const float dy = 0.5f * (g.tick_y2 - g.tick_y1);
        const float segs[5][2] = {
            {-1.000f, -0.744f},
            {-0.564f, -0.308f},
            {-0.128f,  0.128f},
            { 0.308f,  0.564f},
            { 0.744f,  1.000f}
        };
        for (int s = 0; s < 5; ++s) {
            pkt.overlays.push_back(OverlayPrimitive::makeLine(
                g.tick_x + segs[s][0] * dx, g.tick_y + segs[s][0] * dy,
                g.tick_x + segs[s][1] * dx, g.tick_y + segs[s][1] * dy,
                "guide_tick", cfg_.guide_tick_color, lw, false, ""));
        }
    }
}

ResultPacket LfaComputer::compute(const ImageView& frame, const FrameMeta& meta) {
    using Clock = std::chrono::steady_clock;
    const auto t_start = Clock::now();

    ResultPacket pkt;
    pkt.analyzer_id = id();
    pkt.analyzer_version = version();
    pkt.frame_index = meta.frame_index;
    pkt.timestamp_ms = meta.timestamp_ms;
    pkt.width = frame.width;
    pkt.height = frame.height;

    if (frame.empty()) {
        pkt.status.state = StatusState::Error;
        pkt.status.ok = false;
        pkt.status.codes = {"EMPTY_FRAME"};
        pkt.status.message = "Input image frame is empty.";
        return pkt;
    }

    auto finish = [&](ResultPacket& p) -> ResultPacket {
        p.elapsed_ms = std::chrono::duration<double, std::milli>(Clock::now() - t_start).count();
        return p;
    };

    // 1. Extract target channel (with optional ROI / 90-deg rotation in FixedRoi or GuideAssisted)
    const bool use_roi = (cfg_.registration_mode != LfaRegistrationMode::AutoStrip) && !cfg_.roi.empty();
    const int rot = (cfg_.registration_mode == LfaRegistrationMode::FixedRoi) ? cfg_.rotate_cw_deg : 0;
    auto gray = tools::extractChannel(frame, cfg_.channel, use_roi ? cfg_.roi : Rect{}, rot);
    if (gray.empty()) {
        pkt.status.state = StatusState::Error;
        pkt.status.codes = {"INVALID_ROI"};
        pkt.status.message = "ROI produced an empty image.";
        return finish(pkt);
    }

    // 2. Determine strip pose & scale (px_per_mm)
    //    In SmartFiducial ("calibrated") mode, run UPSTREAM standalone 4-corner fiducial registration FIRST
    //    (zero strip dependency, resolves all 4 rotations 0/90/180/270 deg + exact metric homography H!),
    //    then refine strip centerline & Control peak inside the tightened elliptical Control ROI!
    StripPoseEstimate est;
    tools::SmartFiducialModel sf_model_up;
    float cons_du_mm = 0.0f;
    float cons_dv_mm = 0.0f;
    float cons_dtheta_deg = 0.0f;
    constexpr float kDegToRad = 0.017453292519943295f;
    constexpr float kRadToDeg = 57.29577951308232f;

    // Unified rigid strip-in-fiducial metric transform through H:
    //   u_s = (du + u_p) * cos(dtheta) - v_p * sin(dtheta)
    //   v_s = dv + (du + u_p) * sin(dtheta) + v_p * cos(dtheta)
    auto mapStripToImg = [](const tools::Homography3x3& Hm,
                            float du_mm, float dv_mm, float dtheta_deg,
                            float u_p, float v_p) -> Point2f {
        const float r = dtheta_deg * kDegToRad;
        const float cr = std::cos(r);
        const float sr = std::sin(r);
        const float s_u = du_mm + u_p;
        const float u_s = s_u * cr - v_p * sr;
        const float v_s = dv_mm + s_u * sr + v_p * cr;
        return Hm.map({u_s, v_s});
    };

    if (cfg_.registration_mode == LfaRegistrationMode::FixedRoi) {
        est.found = true;
        est.pose.valid = true;
        est.pose.cx = 0.5f * static_cast<float>(gray.width - 1);
        est.pose.cy = 0.5f * static_cast<float>(gray.height - 1);
        est.pose.angle_deg = 0.0f;
        est.pose.px_per_mm = cfg_.fixed_px_per_mm;
        est.measured_length_px = static_cast<float>(gray.width);
        est.measured_width_px = static_cast<float>(gray.height);
    } else {
        if (cfg_.calibration_mode == LfaCalibrationMode::SmartFiducial) {
            // Tier-0 fast temporal tracker (< 0.5 ms, perspective-exact) -> Tier-1 full-frame Integral-Image detector
            const auto& fc = cfg_.fiducial_config;
            const auto sg = computeSmartFiducialGuideGeometry(cfg_, frame.width, frame.height);
            if (has_prev_fiducials_) {
                sf_model_up = tools::detectSmartFiducialFromSeed(frame, prev_fiducial_corners_, fc, 0.32f);
            }
            if (!sf_model_up.valid) {
                sf_model_up = tools::detectSmartFiducialUpstream(frame, fc, &sg.corners, sg.sq_px);
            }
            if (sf_model_up.valid && sf_model_up.metric_to_img.valid &&
                sf_model_up.inferred_strip_pose.valid && sf_model_up.inferred_strip_pose.px_per_mm > 2.0f) {
                prev_fiducial_corners_ = sf_model_up.corners_img;
                has_prev_fiducials_ = true;
                fid_miss_streak_ = 0;

                // Flush stale consensus & rolling buffers immediately on barcoded cassette switch
                if (!sf_model_up.device_id.empty() && !last_device_id_.empty() &&
                    sf_model_up.device_id != last_device_id_) {
                    strip_rel_history_.clear();
                    strip_rel_jump_streak_ = 0;
                    burst_patches_.clear();
                    ctrl_signal_history_.clear();
                    steady_streak_ = 0;
                }

                // Stage 2a: Homography-Rectified Parallel Lit-Corridor Snapping (fia::tools::snapCorridorEdgesInPatch)
                // Samples 13 longitudinal slices directly through the exact 4-fiducial metric homography H
                // (removing camera tilt & perspective trapezoid distortion; Red channel for Magenta conjugates
                // so C/T bands stay transparent), finds the guaranteed membrane interior seed (supporting up to
                // +/-2.5 mm sticker shift), and snaps both opposing lit-corridor walls outward with parallel=true
                // using ContinuousRadonNewton (saturated Local Radon first-ridge + coupled 3x3 Catmull-Rom Newton).
                const auto& H = sf_model_up.metric_to_img;
                const float strip_w_mm = std::max(1.0f, cfg_.strip_width_mm);
                const float strip_l_mm = std::max(4.0f, cfg_.strip_length_mm);
                const float half_w_mm = 0.5f * strip_w_mm;
                const float half_scan_mm = half_w_mm + 3.25f;
                const float dv_step = 0.12f;
                const int n_v = clampi(static_cast<int>(std::round(2.0f * half_scan_mm / dv_step)) + 1, 55, 111);
                const float dv_mm = (2.0f * half_scan_mm) / static_cast<float>(n_v - 1);

                constexpr int kSlices = 13;
                const float u_span = 0.42f * strip_l_mm;
                const bool use_red_for_edges =
                    (cfg_.conjugate_color == LfaConjugateColor::Magenta) &&
                    (frame.format == PixelFormat::RGBA8 || frame.format == PixelFormat::RGB8 ||
                     frame.format == PixelFormat::BGRA8);
                const int bpp_e = (frame.format == PixelFormat::RGB8) ? 3 : 4;
                const int r_ch_e = (frame.format == PixelFormat::BGRA8) ? 2 : 0;
                auto sampleEdgeCh = [&](float x, float y) -> float {
                    if (!use_red_for_edges) return sampleBilinearClamped(gray, x, y);
                    const float fx = clampf(x, 0.0f, static_cast<float>(frame.width - 1));
                    const float fy = clampf(y, 0.0f, static_cast<float>(frame.height - 1));
                    const int x0 = static_cast<int>(std::floor(fx));
                    const int y0 = static_cast<int>(std::floor(fy));
                    const int x1 = std::min(x0 + 1, frame.width - 1);
                    const int y1 = std::min(y0 + 1, frame.height - 1);
                    const float ax = fx - static_cast<float>(x0);
                    const float ay = fy - static_cast<float>(y0);
                    const uint8_t* r0 = frame.data + static_cast<size_t>(y0) * frame.stride_bytes;
                    const uint8_t* r1 = frame.data + static_cast<size_t>(y1) * frame.stride_bytes;
                    const float v00 = static_cast<float>(r0[static_cast<size_t>(x0) * bpp_e + r_ch_e]);
                    const float v10 = static_cast<float>(r0[static_cast<size_t>(x1) * bpp_e + r_ch_e]);
                    const float v01 = static_cast<float>(r1[static_cast<size_t>(x0) * bpp_e + r_ch_e]);
                    const float v11 = static_cast<float>(r1[static_cast<size_t>(x1) * bpp_e + r_ch_e]);
                    return (1.0f - ax) * (1.0f - ay) * v00 + ax * (1.0f - ay) * v10 +
                           (1.0f - ax) * ay * v01 + ax * ay * v11;
                };

                ImageF32 edge_patch(kSlices, n_v, 0.0f);
                std::vector<TransverseSlice1D> slices(kSlices);
                std::vector<float> vprof(static_cast<size_t>(n_v), 0.0f);
                for (int si = 0; si < kSlices; ++si) {
                    const float frac = -1.0f + 2.0f * static_cast<float>(si) / static_cast<float>(kSlices - 1);
                    const float u_k = frac * u_span;
                    for (int vi = 0; vi < n_v; ++vi) {
                        const float vm = -half_scan_mm + static_cast<float>(vi) * dv_mm;
                        const Point2f p0 = H.map({u_k - 0.20f, vm});
                        const Point2f p1 = H.map({u_k,         vm});
                        const Point2f p2 = H.map({u_k + 0.20f, vm});
                        const float v_avg = (
                            sampleEdgeCh(p0.x, p0.y) +
                            sampleEdgeCh(p1.x, p1.y) +
                            sampleEdgeCh(p2.x, p2.y)) * (1.0f / 3.0f);
                        vprof[static_cast<size_t>(vi)] = v_avg;
                        edge_patch.at(si, vi) = v_avg;
                    }
                    auto& sl = slices[static_cast<size_t>(si)];
                    sl.u_mm = u_k;
                    sl.smooth = tools::rollGaussian1D(vprof, 1.4f);
                }

                // Locate guaranteed bright-membrane interior seed (handles +/-2.5 mm shifted stickers!)
                const int seed_0 = findMembraneSeedIndex(slices, strip_w_mm, half_scan_mm, dv_mm);
                const float seed_v_mm = -half_scan_mm + static_cast<float>(seed_0) * dv_mm;

                tools::EdgeSnapConfig es_cfg;
                es_cfg.method = tools::EdgeSnapMethod::ContinuousRadonNewton;
                es_cfg.input_mode = tools::EdgeInputMode::RawIntensity;
                es_cfg.polarity = tools::EdgePolarity::StartAny;
                es_cfg.nearest_edge = true;
                es_cfg.parallel = true; // Strictly parallel lit-corridor co-optimization in homography plane H!
                es_cfg.max_angle_deg = 8.5f;
                es_cfg.angle_steps = 11;
                es_cfg.min_offset = 0.14f * strip_w_mm;
                es_cfg.max_offset = 0.95f * strip_w_mm;
                es_cfg.step_v = dv_mm;
                es_cfg.smooth_sigma_steps = 1.4f;
                es_cfg.outer_step_lo = 0.15f;
                es_cfg.outer_step_hi = 0.55f;
                es_cfg.edge_saturation = 22.0f;
                es_cfg.spatial_window = tools::SpatialWindowMode::TukeyTaper;
                es_cfg.tukey_taper_frac = 0.25f;
                es_cfg.endpoint_floor = 0.25f;
                es_cfg.robust_mode = tools::RobustWeightMode::Cauchy;
                es_cfg.robust_delta = 0.25f;
                es_cfg.consistency_weighting = true;
                es_cfg.min_corridor_width = 0.50f * strip_w_mm;
                es_cfg.max_corridor_width = 1.25f * strip_w_mm;

                const auto cor = tools::snapCorridorEdgesInPatch(
                    edge_patch, 2.0f * u_span, -half_scan_mm, dv_mm, seed_v_mm, es_cfg);

                bool edge_fit_ok = false;
                float raw_dv_mm = 0.0f;
                float raw_dtheta_deg = 0.0f;
                float med_sharp = 0.28f;

                if (cor.valid) {
                    raw_dv_mm = cor.mid_offset;
                    raw_dtheta_deg = cor.mid_angle_deg;
                    edge_fit_ok = true;
                    const float s_l = cor.left.edge_strength / std::max(12.0f, cor.left.step_contrast);
                    const float s_r = cor.right.edge_strength / std::max(12.0f, cor.right.step_contrast);
                    med_sharp = std::max(0.18f, 0.5f * (s_l + s_r));
                } else {
                    // Single-wall fallback if one corridor wall is completely destroyed
                    const auto rL = tools::snapSingleEdgeInPatch(edge_patch, 2.0f * u_span, -half_scan_mm, dv_mm, seed_v_mm, -1, es_cfg);
                    const auto rR = tools::snapSingleEdgeInPatch(edge_patch, 2.0f * u_span, -half_scan_mm, dv_mm, seed_v_mm, +1, es_cfg);
                    if (rL.valid && (!rR.valid || rL.uniformity >= rR.uniformity)) {
                        raw_dv_mm = rL.offset + half_w_mm;
                        raw_dtheta_deg = rL.angle_deg;
                        med_sharp = std::max(0.18f, rL.edge_strength / std::max(12.0f, rL.step_contrast));
                        edge_fit_ok = true;
                    } else if (rR.valid) {
                        raw_dv_mm = rR.offset - half_w_mm;
                        raw_dtheta_deg = rR.angle_deg;
                        med_sharp = std::max(0.18f, rR.edge_strength / std::max(12.0f, rR.step_contrast));
                        edge_fit_ok = true;
                    }
                }

                raw_dv_mm = clampf(raw_dv_mm, -2.60f, 2.60f);
                raw_dtheta_deg = clampf(raw_dtheta_deg, -8.5f, 8.5f);

                // Stage 2b: Longitudinal Control-Line Registration along the Fitted Midline
                // Uses fiducial-predicted initial guess ctrl_exp_u_mm, 5-row transverse averaging,
                // magenta chroma weighting, and unbiased parabolic sub-mm peak refinement!
                const float ctrl_exp_u_mm = (cfg_.control_guess_norm_x - 0.5f) * strip_l_mm;
                float min_test_sep_mm = 5.0f;
                for (const auto& tl : cfg_.test_lines) {
                    if (std::abs(tl.offset_mm) > 1.0f) min_test_sep_mm = std::min(min_test_sep_mm, std::abs(tl.offset_mm));
                }
                const float r_along_mm = clampf(0.58f * min_test_sep_mm, 1.8f, 2.6f);
                const float u_lo = std::max(-(0.50f * strip_l_mm + 2.8f), ctrl_exp_u_mm - r_along_mm);
                const float u_hi = std::min(+(0.50f * strip_l_mm + 2.8f), ctrl_exp_u_mm + r_along_mm);
                const float du_step = 0.15f;
                const int n_u = clampi(static_cast<int>(std::round((u_hi - u_lo) / du_step)) + 1, 15, 65);
                const float u_step = (u_hi - u_lo) / static_cast<float>(std::max(1, n_u - 1));

                const bool use_rgb_chroma =
                    (cfg_.conjugate_color == LfaConjugateColor::Magenta) &&
                    (frame.format == PixelFormat::RGBA8 || frame.format == PixelFormat::RGB8 ||
                     frame.format == PixelFormat::BGRA8);
                const int bpp_u = (frame.format == PixelFormat::RGB8) ? 3 : 4;
                const int r_i_u = (frame.format == PixelFormat::BGRA8) ? 2 : 0;
                const int b_i_u = (frame.format == PixelFormat::BGRA8) ? 0 : 2;
                auto sampleRgbU = [&](Point2f pt, float& out_r, float& out_g, float& out_b) {
                    const int px = clampi(static_cast<int>(std::round(pt.x)), 0, frame.width - 1);
                    const int py = clampi(static_cast<int>(std::round(pt.y)), 0, frame.height - 1);
                    const uint8_t* ptr = frame.data + static_cast<size_t>(py) * frame.stride_bytes + static_cast<size_t>(px) * bpp_u;
                    out_r = static_cast<float>(ptr[r_i_u]);
                    out_g = static_cast<float>(ptr[1]);
                    out_b = static_cast<float>(ptr[b_i_u]);
                };

                const float flank_off_mm = 1.5f * cfg_.stripe_width_mm;
                const float v_rows[5] = {
                    -0.30f * strip_w_mm, -0.15f * strip_w_mm, 0.0f, +0.15f * strip_w_mm, +0.30f * strip_w_mm
                };
                std::vector<float> ctrl_raw_sc(static_cast<size_t>(n_u), 0.0f);
                int best_ui = n_u / 2;
                float best_prior_sc = -1e9f;
                float best_raw_dip = 0.0f;
                const float prior_sig = std::max(2.0f, 0.85f * r_along_mm);

                for (int ui = 0; ui < n_u; ++ui) {
                    const float sm = u_lo + static_cast<float>(ui) * u_step;
                    float g_c_sum = 0.0f, g_f_sum = 0.0f;
                    float rc_s = 0.0f, gc_s = 0.0f, bc_s = 0.0f;
                    float rf_s = 0.0f, gf_s = 0.0f, bf_s = 0.0f;
                    for (float vr : v_rows) {
                        const Point2f pc = mapStripToImg(H, 0.0f, raw_dv_mm, raw_dtheta_deg, sm, vr);
                        const Point2f pl = mapStripToImg(H, 0.0f, raw_dv_mm, raw_dtheta_deg, sm - flank_off_mm, vr);
                        const Point2f pr = mapStripToImg(H, 0.0f, raw_dv_mm, raw_dtheta_deg, sm + flank_off_mm, vr);
                        g_c_sum += sampleBilinearClamped(gray, pc.x, pc.y);
                        g_f_sum += 0.5f * (sampleBilinearClamped(gray, pl.x, pl.y) + sampleBilinearClamped(gray, pr.x, pr.y));
                        if (use_rgb_chroma) {
                            float r0 = 0, g0 = 0, b0 = 0, r1 = 0, g1 = 0, b1 = 0, r2 = 0, g2 = 0, b2 = 0;
                            sampleRgbU(pc, r0, g0, b0);
                            sampleRgbU(pl, r1, g1, b1);
                            sampleRgbU(pr, r2, g2, b2);
                            rc_s += r0; gc_s += g0; bc_s += b0;
                            rf_s += 0.5f * (r1 + r2); gf_s += 0.5f * (g1 + g2); bf_s += 0.5f * (b1 + b2);
                        }
                    }
                    const float dip = (g_f_sum - g_c_sum) * 0.2f;
                    float chroma_w = 1.0f;
                    if (use_rgb_chroma && dip > 2.0f) {
                        const float dR_u = (rf_s - rc_s) * 0.2f;
                        const float dG_u = (gf_s - gc_s) * 0.2f;
                        const float dB_u = (bf_s - bc_s) * 0.2f;
                        const float m_pur = clampf(std::max(0.0f, dG_u - std::min(dR_u, dB_u)) / std::max(10.0f, dG_u), 0.0f, 1.0f);
                        chroma_w = 0.15f + 1.85f * m_pur;
                    }
                    const float raw_sc = std::max(0.0f, dip) * chroma_w;
                    ctrl_raw_sc[static_cast<size_t>(ui)] = raw_sc;

                    const float du_n = (sm - ctrl_exp_u_mm) / prior_sig;
                    const float ell_w = std::exp(-0.5f * du_n * du_n);
                    const float prior_sc = raw_sc * (0.20f + 0.80f * ell_w);
                    if (prior_sc > best_prior_sc) {
                        best_prior_sc = prior_sc;
                        best_ui = ui;
                        best_raw_dip = dip;
                    }
                }

                float raw_du_mm = 0.0f;
                const bool ctrl_found = (best_raw_dip >= 4.0f);
                if (ctrl_found) {
                    // Refine peak on unweighted raw_sc so the fiducial prior introduces ZERO spatial pull bias!
                    auto pk_u = tools::refinePeakParabolic1D(ctrl_raw_sc, best_ui);
                    const float u_ctrl_mm = u_lo + pk_u.sub_index * u_step;
                    raw_du_mm = clampf(u_ctrl_mm - ctrl_exp_u_mm, -2.60f, 2.60f);
                }

                // Stage 3: Sliding 3-DOF Metric Consensus Filter (du_ctrl, dv_strip, dtheta_deg)
                // Stabilizes handheld micro-jitter while smoothly tracking 3D recessed-window parallax
                // and flushing within 2 frames on un-barcoded cassette switches!
                auto computeConsensusMedian = [&]() {
                    if (strip_rel_history_.empty()) return;
                    const size_t nh = strip_rel_history_.size();
                    std::vector<float> hu(nh), hv(nh), ht(nh);
                    for (size_t i = 0; i < nh; ++i) {
                        hu[i] = strip_rel_history_[i].du_ctrl_mm;
                        hv[i] = strip_rel_history_[i].dv_strip_mm;
                        ht[i] = strip_rel_history_[i].dtheta_deg;
                    }
                    std::sort(hu.begin(), hu.end());
                    std::sort(hv.begin(), hv.end());
                    std::sort(ht.begin(), ht.end());
                    cons_du_mm = hu[nh / 2];
                    cons_dv_mm = hv[nh / 2];
                    cons_dtheta_deg = ht[nh / 2];
                };

                if (edge_fit_ok || ctrl_found) {
                    computeConsensusMedian();
                    const float cur_du = ctrl_found ? raw_du_mm : cons_du_mm;
                    const float cur_dv = edge_fit_ok ? raw_dv_mm : cons_dv_mm;
                    const float cur_dt = edge_fit_ok ? raw_dtheta_deg : cons_dtheta_deg;

                    const bool has_hist = !strip_rel_history_.empty();
                    const float err_u = (has_hist && ctrl_found) ? std::abs(cur_du - cons_du_mm) : 0.0f;
                    const float err_v = (has_hist && edge_fit_ok) ? std::abs(cur_dv - cons_dv_mm) : 0.0f;
                    const float err_t = (has_hist && edge_fit_ok) ? std::abs(cur_dt - cons_dtheta_deg) : 0.0f;
                    const bool is_jump = has_hist && (err_u > 0.60f || err_v > 0.60f || err_t > 2.5f);

                    if (is_jump) {
                        ++strip_rel_jump_streak_;
                        if (strip_rel_jump_streak_ >= 2) {
                            strip_rel_history_.clear();
                            strip_rel_jump_streak_ = 0;
                            strip_rel_history_.push_back({cur_du, cur_dv, cur_dt});
                        }
                    } else {
                        strip_rel_jump_streak_ = 0;
                        const int rel_cap = clampi(cfg_.rolling_frames, 5, 9);
                        while (static_cast<int>(strip_rel_history_.size()) >= rel_cap) {
                            strip_rel_history_.pop_front();
                        }
                        strip_rel_history_.push_back({cur_du, cur_dv, cur_dt});
                    }
                    computeConsensusMedian();
                } else {
                    computeConsensusMedian();
                }

                // Compute exact strip-frame pose & longitudinal ppm_along for 1:1 Canvas2D thumbnail alignment!
                const Point2f shifted_c = mapStripToImg(H, cons_du_mm, cons_dv_mm, cons_dtheta_deg, 0.0f, 0.0f);
                const Point2f p_u_pos = mapStripToImg(H, cons_du_mm, cons_dv_mm, cons_dtheta_deg, +1.0f, 0.0f);
                const Point2f p_u_neg = mapStripToImg(H, cons_du_mm, cons_dv_mm, cons_dtheta_deg, -1.0f, 0.0f);
                const float dux = 0.5f * (p_u_pos.x - p_u_neg.x);
                const float duy = 0.5f * (p_u_pos.y - p_u_neg.y);
                const float ppm_along = std::max(2.0f, std::hypot(dux, duy));
                const float strip_angle_deg = std::atan2(duy, dux) * kRadToDeg;

                est.found = true;
                est.clipped_edge = false;
                est.pose.valid = true;
                est.pose.cx = shifted_c.x;
                est.pose.cy = shifted_c.y;
                est.pose.angle_deg = normalizeAngle180(strip_angle_deg);
                est.pose.px_per_mm = ppm_along;
                est.measured_length_px = strip_l_mm * ppm_along;
                est.measured_width_px = strip_w_mm * ppm_along;
                est.edge_sharpness = med_sharp;
                est.wall_inliers = 10; // Exact homography + two-edge midline — no noisy ink-tilt wobble!
                const float residual_ctrl_u = ctrl_found ? (raw_du_mm - cons_du_mm) : 0.0f;
                est.control_hint_norm_x = clampf(cfg_.control_guess_norm_x + residual_ctrl_u / strip_l_mm, 0.12f, 0.90f);
            }
        }

        if (!est.found) {
            // Fallback / standard path: Control-line-anchored multi-scale detector with rotated elliptical Control ROI!
            est = detectStripByControlLine(frame, gray, use_roi ? cfg_.roi : Rect{});
        }
    }

    if (!est.found || !est.pose.valid) {
        steady_streak_ = 0;
        ++miss_streak_;
        if (miss_streak_ >= 3) {
            has_prev_pose_ = false;
            has_prev_fiducials_ = false;
            fid_miss_streak_ = 0;
            ctrl_signal_history_.clear();
            burst_patches_.clear();
            last_buffered_ts_ms_ = -1.0;
            last_device_id_.clear();
            strip_rel_history_.clear();
            strip_rel_jump_streak_ = 0;
        }
        pkt.status.state = StatusState::Searching;
        pkt.status.ok = false;
        pkt.status.stable = false;
        pkt.status.confidence = 0.0f;
        pkt.status.codes = {"NO_STRIP_FOUND"};
        pkt.status.message = (cfg_.calibration_mode == LfaCalibrationMode::SmartFiducial)
            ? "Align 4 fiducial squares into guide boxes"
            : ((cfg_.guide_orientation != LfaGuideOrientation::Auto)
                ? "Align strip along center line with C at tick mark"
                : "Place LFA strip in view");
        if (cfg_.calibration_mode == LfaCalibrationMode::SmartFiducial ||
            cfg_.guide_orientation != LfaGuideOrientation::Auto) {
            appendViewfinderGuideOverlays(pkt, gray.width, gray.height);
        } else {
            const float gw = 0.65f * static_cast<float>(gray.width);
            const float gh = gw * (cfg_.strip_width_mm / std::max(1.0f, cfg_.strip_length_mm));
            pkt.overlays.push_back(OverlayPrimitive::makeRect(
                0.5f * (gray.width - gw), 0.5f * (gray.height - gh), gw, gh,
                "guide_box", "#94a3b8", 2.0f, true, "Align strip here"));
        }
        return finish(pkt);
    }

    // Velocity-adaptive temporal pose smoothing across consecutive live video frames:
    // eliminates single-frame bounding-box micro-jitter on strip-only fallback, while bypassing EMA
    // completely when 4-corner SmartFiducial homography H already provides exact <0.2 px current-frame pose
    // (eliminates lag between the homography-sampled profile and the live thumbnail/strip overlay!).
    if (cfg_.registration_mode != LfaRegistrationMode::FixedRoi &&
        !sf_model_up.valid &&
        has_prev_pose_ && cfg_.pose_smooth_alpha < 0.999f) {
        const float min_dim = static_cast<float>(std::min(gray.width, gray.height));
        const float shift = std::hypot(est.pose.cx - prev_pose_.cx, est.pose.cy - prev_pose_.cy);
        float d_ang = normalizeAngle180(est.pose.angle_deg - prev_pose_.angle_deg);
        const float d_scale = std::abs(est.pose.px_per_mm - prev_pose_.px_per_mm) / std::max(1.0f, prev_pose_.px_per_mm);
        if (shift < 0.14f * min_dim && std::abs(d_ang) < 12.0f && d_scale < 0.18f) {
            const float motion = std::max({shift / 12.0f, std::abs(d_ang) / 4.0f, d_scale / 0.08f});
            const float alpha = clampf(
                cfg_.pose_smooth_alpha + 0.55f * clampf(motion - 0.35f, 0.0f, 1.0f),
                cfg_.pose_smooth_alpha, 0.85f);
            est.pose.cx = prev_pose_.cx + alpha * (est.pose.cx - prev_pose_.cx);
            est.pose.cy = prev_pose_.cy + alpha * (est.pose.cy - prev_pose_.cy);
            est.pose.angle_deg = normalizeAngle180(prev_pose_.angle_deg + alpha * d_ang);
            est.pose.px_per_mm = prev_pose_.px_per_mm + alpha * (est.pose.px_per_mm - prev_pose_.px_per_mm);
            if (prev_len_px_ > 10.0f && est.measured_length_px > 10.0f) {
                est.measured_length_px = prev_len_px_ + alpha * (est.measured_length_px - prev_len_px_);
            }
        }
    }

    // Canonical strip grid dimensions:
    // Use full strip_length_mm on bare strips (constant size for burst averaging),
    // or quantize to clean 2mm steps for compact recessed cassette windows so dark end-walls stay outside the patch.
    const float canon_ppm = (cfg_.registration_mode == LfaRegistrationMode::FixedRoi)
        ? est.pose.px_per_mm
        : cfg_.canonical_px_per_mm;
    float eff_len_mm = cfg_.strip_length_mm;
    if (cfg_.registration_mode != LfaRegistrationMode::FixedRoi && est.pose.px_per_mm > 0.5f) {
        const float vis_mm = est.measured_length_px / est.pose.px_per_mm;
        if (vis_mm < 0.85f * cfg_.strip_length_mm) {
            eff_len_mm = clampf(std::round(vis_mm * 0.5f) * 2.0f, 8.0f, cfg_.strip_length_mm);
        }
        // Hysteresis-lock canonical length to active rolling buffer so +/-0.2mm jitter across a
        // 2mm quantization boundary never clears the rolling buffer mid-stream!
        if (!burst_patches_.empty() && canon_ppm > 0.5f) {
            const float buf_len_mm = static_cast<float>(burst_patches_.back().patch.width) / canon_ppm;
            if (std::abs(eff_len_mm - buf_len_mm) <= 3.0f || std::abs(vis_mm - buf_len_mm) <= 3.0f) {
                eff_len_mm = buf_len_mm;
            }
        }
    }
    const int canon_w = (cfg_.registration_mode == LfaRegistrationMode::FixedRoi)
        ? gray.width
        : std::max(80, static_cast<int>(std::round(eff_len_mm * canon_ppm)));
    const int canon_h = (cfg_.registration_mode == LfaRegistrationMode::FixedRoi)
        ? gray.height
        : std::max(24, static_cast<int>(std::round(cfg_.strip_width_mm * canon_ppm)));
    const float step = est.pose.px_per_mm / std::max(1e-3f, canon_ppm);

    // 3. Quality Gates (Scale, Clipping, Tilt, Glare, Focus)
    std::vector<std::string> degraded_codes;
    std::string hint;

    if (cfg_.registration_mode != LfaRegistrationMode::FixedRoi) {
        if (est.pose.px_per_mm < cfg_.min_px_per_mm) {
            degraded_codes.push_back("TOO_FAR");
            hint = "Move camera closer to strip";
        } else if (est.pose.px_per_mm > cfg_.max_px_per_mm) {
            degraded_codes.push_back("TOO_CLOSE");
            hint = "Move camera back from strip";
        }
        if (est.clipped_edge) {
            degraded_codes.push_back("CLIPPED_EDGE");
            if (hint.empty()) hint = "Center strip inside frame";
        }
        float tilt_err = std::abs(est.pose.angle_deg);
        if (cfg_.allow_portrait_90) {
            float m90 = std::fmod(tilt_err, 90.0f);
            tilt_err = std::min(m90, 90.0f - m90);
        } else {
            tilt_err = std::min(tilt_err, std::abs(180.0f - tilt_err));
        }
        if (tilt_err > cfg_.max_tilt_deg) {
            degraded_codes.push_back("TILT_EXCESSIVE");
            if (hint.empty()) hint = "Straighten strip";
        }
    }

    // Hard one-sided orientation invariant when a static Control side is active
    // (Landscape: Right 0 deg / Left 180 deg; Portrait: Bottom +90 deg default / Top -90 deg).
    // Automatically disabled in calibrated SmartFiducial mode so fiducial marks resolve 180-deg flip!
    const LfaControlSide eff_ctrl_side = resolveEffectiveControlSide(cfg_);
    if (cfg_.registration_mode != LfaRegistrationMode::FixedRoi &&
        eff_ctrl_side != LfaControlSide::Auto) {
        const float target_ang = controlSideToAngleDeg(eff_ctrl_side);
        if (angleDiffMod360(est.pose.angle_deg, target_ang) > 90.0f) {
            est.pose.angle_deg = normalizeAngle180(est.pose.angle_deg + 180.0f);
        }
    }

    // Sample full-resolution rectified canonical strip patch
    ImageF32 patch = (cfg_.registration_mode == LfaRegistrationMode::FixedRoi)
        ? gray
        : tools::sampleOrientedPatch(gray, {est.pose.cx, est.pose.cy}, est.pose.angle_deg, canon_w, canon_h, step, step);

    // Glare check on inner membrane region (ignoring outermost 10% border)
    const Rect inner_roi = {
        static_cast<int>(0.08f * patch.width),
        static_cast<int>(0.15f * patch.height),
        static_cast<int>(0.84f * patch.width),
        static_cast<int>(0.70f * patch.height)
    };
    const float glare_frac = tools::computeSaturationFraction(patch, cfg_.glare_thresh, inner_roi);
    if (glare_frac > cfg_.max_glare_fraction) {
        degraded_codes.push_back("GLARE_SATURATED");
        if (hint.empty()) hint = "Glare on membrane — tilt slightly";
    }

    // Focus check: exposure-invariant normalized strip-edge sharpness (AutoStrip/Guide)
    // or Laplacian variance (FixedRoi)
    float focus_var = 0.0f;
    bool low_focus = false;
    if (cfg_.registration_mode == LfaRegistrationMode::FixedRoi) {
        focus_var = tools::computeLaplacianVariance(patch, inner_roi);
        low_focus = (focus_var < cfg_.min_focus_var);
    } else {
        focus_var = est.edge_sharpness * 100.0f; // Express cleanly on ~0..40 scale
        low_focus = (est.edge_sharpness < cfg_.min_edge_sharpness);
    }
    if (low_focus) {
        degraded_codes.push_back("LOW_FOCUS");
        if (hint.empty()) hint = "Out of focus / motion blur — hold steady";
    }

    if (!degraded_codes.empty()) {
        steady_streak_ = 0;
        has_prev_pose_ = false;
        ctrl_signal_history_.clear();
        pkt.status.state = StatusState::Degraded;
        pkt.status.ok = false;
        pkt.status.stable = false;
        pkt.status.confidence = 0.45f;
        pkt.status.codes = std::move(degraded_codes);
        pkt.status.message = hint;
        pkt.data_json = "null";
        appendViewfinderGuideOverlays(pkt, gray.width, gray.height);
        appendOverlays(pkt, est.pose, canon_w, canon_h, step, canon_ppm, nullptr, "#f59e0b"); // Yellow tracking warning box
        return finish(pkt);
    }

    // Fast 1D RGB Ratio Profile `r(x) = clamp(G / max(1, max(R, B)), 0, 1.25)` along the strip centerline:
    // stays flat at ~1.0 across neutral gray cassette shadows regardless of brightness, and dips <1.0 on magenta dye!
    auto sampleChromaProfile = [&](const Pose2D& p) -> std::vector<float> {
        std::vector<float> prof;
        const bool is_color = (frame.format == PixelFormat::RGBA8 ||
                               frame.format == PixelFormat::RGB8 ||
                               frame.format == PixelFormat::BGRA8);
        if (!is_color || cfg_.conjugate_color != LfaConjugateColor::Magenta || canon_w < 20) {
            return prof;
        }
        const int bpp = (frame.format == PixelFormat::RGB8) ? 3 : 4;
        const int r_idx = (frame.format == PixelFormat::BGRA8) ? 2 : 0;
        const int g_idx = 1;
        const int b_idx = (frame.format == PixelFormat::BGRA8) ? 0 : 2;
        const float rad = p.angle_deg * 0.017453292519943295f;
        const float ux = std::cos(rad), uy = std::sin(rad);
        const float vx = -uy, vy = ux;
        const float half_w = 0.5f * static_cast<float>(canon_w - 1);
        const float half_band = 0.28f * static_cast<float>(canon_h) * step;
        const float half_band_mm = 0.28f * cfg_.strip_width_mm;
        const bool use_homog_c = (sf_model_up.valid && sf_model_up.metric_to_img.valid);
        prof.resize(static_cast<size_t>(canon_w), 1.0f);
        for (int xi = 0; xi < canon_w; ++xi) {
            const float u = (static_cast<float>(xi) - half_w) * step;
            const float u_mm = (static_cast<float>(xi) - half_w) / std::max(1e-3f, canon_ppm);
            const float bx = p.cx + u * ux;
            const float by = p.cy + u * uy;
            float sum_r = 0.0f, sum_g = 0.0f, sum_b = 0.0f;
            for (int k = -2; k <= 2; ++k) {
                int px = 0, py = 0;
                if (use_homog_c) {
                    const float v_p_mm = (static_cast<float>(k) * 0.5f) * half_band_mm;
                    const Point2f ip = mapStripToImg(sf_model_up.metric_to_img, cons_du_mm, cons_dv_mm, cons_dtheta_deg, u_mm, v_p_mm);
                    px = clampi(static_cast<int>(std::round(ip.x)), 0, frame.width - 1);
                    py = clampi(static_cast<int>(std::round(ip.y)), 0, frame.height - 1);
                } else {
                    const float v = (static_cast<float>(k) * 0.5f) * half_band;
                    px = clampi(static_cast<int>(std::round(bx + v * vx)), 0, frame.width - 1);
                    py = clampi(static_cast<int>(std::round(by + v * vy)), 0, frame.height - 1);
                }
                const uint8_t* ptr = frame.data + static_cast<size_t>(py) * static_cast<size_t>(frame.stride_bytes) +
                                     static_cast<size_t>(px) * static_cast<size_t>(bpp);
                sum_r += static_cast<float>(ptr[r_idx]);
                sum_g += static_cast<float>(ptr[g_idx]);
                sum_b += static_cast<float>(ptr[b_idx]);
            }
            // Smooth regularized ratio (+80 over 5-px sum = +16/px) avoids division noise on very dark lines
            // without any hard clamping jitter!
            prof[static_cast<size_t>(xi)] = (sum_g + 80.0f) / (std::max(sum_r, sum_b) + 80.0f);
        }
        return prof;
    };

    std::vector<float> chroma_prof = (cfg_.registration_mode == LfaRegistrationMode::FixedRoi)
        ? std::vector<float>{}
        : sampleChromaProfile(est.pose);
    const std::vector<float>* chroma_ptr = chroma_prof.empty() ? nullptr : &chroma_prof;

    // 3b. Opt-in Radiometric Calibration (SmartFiducial or fiducial-free LinearSrgb -> Calibrated AUC_lin)
    //     When calibration_mode == Legacy (default), this entire block is bypassed for 100% legacy parity.
    CalibrationStats cal_stats;
    cal_stats.requested_mode = cfg_.calibration_mode;
    cal_stats.hydration_state = cfg_.hydration_state;
    cal_stats.scan_mode = cfg_.scan_mode;
    cal_stats.requested_control_side = cfg_.control_side;
    cal_stats.effective_control_side = eff_ctrl_side;
    {
        // Perpendicular view angle alpha(t) from strip center vs frame center (for glide-scan diagnostics)
        const float rad_v = est.pose.angle_deg * 0.017453292519943295f;
        const float vx = -std::sin(rad_v), vy = std::cos(rad_v);
        const float d_perp = (est.pose.cx - 0.5f * static_cast<float>(frame.width)) * vx +
                             (est.pose.cy - 0.5f * static_cast<float>(frame.height)) * vy;
        const float f_px = 0.78f * static_cast<float>(std::max(frame.width, frame.height));
        cal_stats.view_angle_deg = std::atan2(d_perp, std::max(1.0f, f_px)) * 57.29577951308232f;
    }

    tools::SmartFiducialModel sf_model;
    bool use_linear_diff = false;

    auto sampleCalibratedLinearPatch = [&](const Pose2D& p) -> ImageF32 {
        ImageF32 out(canon_w, canon_h, 0.0f);
        const bool is_rgb = (frame.format == PixelFormat::RGBA8 || frame.format == PixelFormat::RGB8 ||
                             frame.format == PixelFormat::BGRA8);
        const int bpp = (frame.format == PixelFormat::RGB8) ? 3 : 4;
        const int r_idx = (frame.format == PixelFormat::BGRA8) ? 2 : 0;
        const int g_idx = 1;
        const int b_idx = (frame.format == PixelFormat::BGRA8) ? 0 : 2;
        const float rad_p = p.angle_deg * 0.017453292519943295f;
        const float ux = std::cos(rad_p), uy = std::sin(rad_p);
        const float vx = -uy, vy = ux;
        const float hw = 0.5f * static_cast<float>(canon_w - 1);
        const float hh = 0.5f * static_cast<float>(canon_h - 1);

        auto selectChannel = [&](const std::array<float, 3>& rgb_lin) -> float {
            switch (cfg_.channel) {
                case tools::ChannelMode::Red: return 255.0f * rgb_lin[0];
                case tools::ChannelMode::Blue: return 255.0f * rgb_lin[2];
                case tools::ChannelMode::Luma:
                    return 255.0f * (0.2126f * rgb_lin[0] + 0.7152f * rgb_lin[1] + 0.0722f * rgb_lin[2]);
                case tools::ChannelMode::GreenOverRed:
                    return rgb_lin[1] / std::max(1e-3f, rgb_lin[0]);
                case tools::ChannelMode::RedOverGreen:
                    return rgb_lin[0] / std::max(1e-3f, rgb_lin[1]);
                case tools::ChannelMode::Green:
                default:
                    return 255.0f * rgb_lin[1];
            }
        };

        std::vector<float> inner_max_rgb;
        inner_max_rgb.reserve(static_cast<size_t>(canon_w * canon_h));
        int inner_total = 0;
        int inner_hard_clip = 0;
        const int ix_lo = static_cast<int>(0.08f * static_cast<float>(canon_w));
        const int ix_hi = static_cast<int>(0.92f * static_cast<float>(canon_w));
        const int iy_lo = static_cast<int>(0.15f * static_cast<float>(canon_h));
        const int iy_hi = static_cast<int>(0.85f * static_cast<float>(canon_h));
        const float hard_clip_dn = cfg_.fiducial_config.hard_clip_dn;

        for (int yi = 0; yi < canon_h; ++yi) {
            const float v = (static_cast<float>(yi) - hh) * step;
            const float v_p_mm = (static_cast<float>(yi) - hh) / std::max(1e-3f, canon_ppm);
            const bool in_y = (yi >= iy_lo && yi < iy_hi);
            float* dst_row = out.row(yi);
            for (int xi = 0; xi < canon_w; ++xi) {
                float sx = 0.0f, sy = 0.0f;
                if (sf_model.valid && sf_model.detected_upstream && sf_model.metric_to_img.valid) {
                    // Perspective-free metric homography warp composed with consensus strip-in-fiducial pose!
                    const float u_p_mm = (static_cast<float>(xi) - hw) / std::max(1e-3f, canon_ppm);
                    const Point2f ip = mapStripToImg(sf_model.metric_to_img, cons_du_mm, cons_dv_mm, cons_dtheta_deg, u_p_mm, v_p_mm);
                    sx = clampf(ip.x, 0.0f, static_cast<float>(frame.width - 1));
                    sy = clampf(ip.y, 0.0f, static_cast<float>(frame.height - 1));
                } else {
                    const float u = (static_cast<float>(xi) - hw) * step;
                    sx = clampf(p.cx + u * ux + v * vx, 0.0f, static_cast<float>(frame.width - 1));
                    sy = clampf(p.cy + u * uy + v * vy, 0.0f, static_cast<float>(frame.height - 1));
                }
                if (!is_rgb) {
                    const float g = tools::sampleBilinear(gray, sx, sy);
                    if (in_y && xi >= ix_lo && xi < ix_hi) {
                        inner_max_rgb.push_back(g);
                        ++inner_total;
                        if (g >= hard_clip_dn) ++inner_hard_clip;
                    }
                    const float gl = tools::srgbByteToLinear01(g);
                    dst_row[xi] = 255.0f * gl;
                    continue;
                }
                const int x0 = static_cast<int>(std::floor(sx));
                const int y0 = static_cast<int>(std::floor(sy));
                const int x1 = std::min(x0 + 1, frame.width - 1);
                const int y1 = std::min(y0 + 1, frame.height - 1);
                const float ax = sx - static_cast<float>(x0);
                const float ay = sy - static_cast<float>(y0);
                const uint8_t* p00 = frame.data + static_cast<size_t>(y0) * frame.stride_bytes + static_cast<size_t>(x0) * bpp;
                const uint8_t* p10 = frame.data + static_cast<size_t>(y0) * frame.stride_bytes + static_cast<size_t>(x1) * bpp;
                const uint8_t* p01 = frame.data + static_cast<size_t>(y1) * frame.stride_bytes + static_cast<size_t>(x0) * bpp;
                const uint8_t* p11 = frame.data + static_cast<size_t>(y1) * frame.stride_bytes + static_cast<size_t>(x1) * bpp;
                const float w00 = (1.0f - ax) * (1.0f - ay);
                const float w10 = ax * (1.0f - ay);
                const float w01 = (1.0f - ax) * ay;
                const float w11 = ax * ay;
                const float r = w00 * p00[r_idx] + w10 * p10[r_idx] + w01 * p01[r_idx] + w11 * p11[r_idx];
                const float g = w00 * p00[g_idx] + w10 * p10[g_idx] + w01 * p01[g_idx] + w11 * p11[g_idx];
                const float b = w00 * p00[b_idx] + w10 * p10[b_idx] + w01 * p01[b_idx] + w11 * p11[b_idx];
                if (in_y && xi >= ix_lo && xi < ix_hi) {
                    const float mrgb = std::max({r, g, b});
                    inner_max_rgb.push_back(mrgb);
                    ++inner_total;
                    if (mrgb >= hard_clip_dn) ++inner_hard_clip;
                }
                const std::array<float, 3> rgb_lin = sf_model.valid
                    ? sf_model.calibrateByteRGB(r, g, b)
                    : std::array<float, 3>{tools::srgbByteToLinear01(r), tools::srgbByteToLinear01(g), tools::srgbByteToLinear01(b)};
                dst_row[xi] = selectChannel(rgb_lin);
            }
        }
        if (!inner_max_rgb.empty()) {
            const size_t idx98 = std::min(inner_max_rgb.size() - 1,
                                          static_cast<size_t>(std::floor(0.98 * static_cast<double>(inner_max_rgb.size()))));
            std::nth_element(inner_max_rgb.begin(), inner_max_rgb.begin() + static_cast<ptrdiff_t>(idx98), inner_max_rgb.end());
            cal_stats.strip_p98_rgb = inner_max_rgb[idx98];
            cal_stats.strip_hard_clip_frac = static_cast<float>(inner_hard_clip) / static_cast<float>(std::max(1, inner_total));
        }
        return out;
    };

    if (cfg_.calibration_mode != LfaCalibrationMode::Legacy) {
        if (cfg_.calibration_mode == LfaCalibrationMode::SmartFiducial &&
            cfg_.registration_mode != LfaRegistrationMode::FixedRoi) {
            if (sf_model_up.valid) {
                sf_model = std::move(sf_model_up);
            } else {
                sf_model = tools::detectSmartFiducialLabel(frame, est.pose, est.pose.px_per_mm, cfg_.fiducial_config);
            }
            cal_stats.fiducials_found = sf_model.fiducials_found;
            cal_stats.fiducials_upstream = sf_model.detected_upstream;
            if (sf_model.valid) {
                prev_fiducial_corners_ = sf_model.corners_img;
                has_prev_fiducials_ = true;
                fid_miss_streak_ = 0;
                cal_stats.applied = true;
                cal_stats.fiducials_flipped_180 = sf_model.flipped_180;
                cal_stats.psf_sigma_mm = sf_model.psf_sigma_mm;
                cal_stats.ccm_fit_rmse = sf_model.ccm_fit_rmse;
                cal_stats.shading_asymmetry = sf_model.shading_asymmetry;
                cal_stats.black_asymmetry = sf_model.black_asymmetry;
                cal_stats.perspective_tilt_deg = sf_model.perspective_tilt_deg;
                if (sf_model.detected_upstream) {
                    cal_stats.strip_offset_u_mm = cons_du_mm;
                    cal_stats.strip_offset_v_mm = cons_dv_mm;
                    cal_stats.strip_skew_deg = cons_dtheta_deg;
                }
                cal_stats.fiducial_consistency_ok = sf_model.consistency_ok;
                cal_stats.glare_warning = sf_model.glare_warning;
                cal_stats.hard_clipped = sf_model.hard_clipped;
                cal_stats.w90_max_rgb = sf_model.w90_max_rgb;
                cal_stats.w90_twist_pct = 100.0f * sf_model.w90_twist_frac;
                cal_stats.k05_spread_pct = 100.0f * sf_model.k05_spread_frac;
                cal_stats.crf_loo_max_pct = 100.0f * sf_model.crf_loo_max_frac;
                cal_stats.neutral_chroma_dev_pct = 100.0f * sf_model.neutral_chroma_dev;
                cal_stats.dynamic_range_dn = sf_model.dynamic_range_dn;
                cal_stats.warning_code = sf_model.warning_code;
                cal_stats.warning_message = sf_model.warning_message;
                if (!sf_model.device_id.empty()) {
                    if (!last_device_id_.empty() && sf_model.device_id != last_device_id_) {
                        // Switched to a different barcoded cassette -> flush stale rolling frames immediately!
                        burst_patches_.clear();
                        ctrl_signal_history_.clear();
                        strip_rel_history_.clear();
                        strip_rel_jump_streak_ = 0;
                        steady_streak_ = 0;
                    }
                    last_device_id_ = sf_model.device_id;
                }
                cal_stats.device_id = !sf_model.device_id.empty() ? sf_model.device_id : last_device_id_;
                use_linear_diff = true;
                // Fiducial-driven orientation & pose snap on fallback path: once all 4 fiducials solve
                // exact metric homography H, snap pose & Control hint cleanly so strong Test lines (T >= C)
                // can never leave est.pose anchored upside-down on the Test line!
                if (!sf_model.detected_upstream) {
                    if (sf_model.inferred_strip_pose.valid) {
                        est.pose = sf_model.inferred_strip_pose;
                        est.control_hint_norm_x = cfg_.control_guess_norm_x;
                    } else if (sf_model.flipped_180) {
                        est.pose.angle_deg = normalizeAngle180(est.pose.angle_deg + 180.0f);
                        if (est.control_hint_norm_x >= 0.0f && est.control_hint_norm_x <= 1.0f) {
                            est.control_hint_norm_x = 1.0f - est.control_hint_norm_x;
                        }
                    }
                    chroma_prof = sampleChromaProfile(est.pose);
                    chroma_ptr = chroma_prof.empty() ? nullptr : &chroma_prof;
                }
            } else {
                ++fid_miss_streak_;
                if (fid_miss_streak_ >= 4) {
                    has_prev_fiducials_ = false;
                }
                cal_stats.applied = true;
                cal_stats.fallback = "linear_srgb";
                use_linear_diff = false; // Without label exposure anchor, keep baseline-relative scaling in LinearSrgb!
            }
        } else {
            cal_stats.applied = true;
            use_linear_diff = false;
        }
        patch = sampleCalibratedLinearPatch(est.pose);
    }

    // 4. Quantify canonical patch + guarded sub-degree Control-line tilt refinement.
    //    When Stage-2 full-corridor wall fitting already achieved high confidence (>= 6 parallel wall inliers),
    //    do NOT let a naturally slanted hand-printed Control ink band pull the box off the physical strip edges!
    const bool allow_ink_tilt = (cfg_.registration_mode != LfaRegistrationMode::FixedRoi) && (est.wall_inliers < 6);
    const bool lock_midline_y = (sf_model.valid && sf_model.detected_upstream && sf_model.metric_to_img.valid);
    auto q = quantifyCanonicalPatch(patch, canon_ppm, allow_ink_tilt, est.control_hint_norm_x, chroma_ptr, use_linear_diff, lock_midline_y);
    if (q.valid && allow_ink_tilt &&
        std::abs(q.tilt_refinement_deg) > 0.35f && std::abs(q.tilt_refinement_deg) < 4.0f) {
        est.pose.angle_deg = normalizeAngle180(est.pose.angle_deg + q.tilt_refinement_deg);
        patch = (cfg_.calibration_mode != LfaCalibrationMode::Legacy)
            ? sampleCalibratedLinearPatch(est.pose)
            : tools::sampleOrientedPatch(gray, {est.pose.cx, est.pose.cy}, est.pose.angle_deg, canon_w, canon_h, step, step);
        chroma_prof = sampleChromaProfile(est.pose);
        chroma_ptr = chroma_prof.empty() ? nullptr : &chroma_prof;
        q = quantifyCanonicalPatch(patch, canon_ppm, false, est.control_hint_norm_x, chroma_ptr, use_linear_diff, lock_midline_y);
    }

    if (q.valid && !q.global_bg.empty()) {
        std::vector<float> bg_sorted = q.global_bg;
        std::sort(bg_sorted.begin(), bg_sorted.end());
        const float med_z_bg = bg_sorted[bg_sorted.size() / 2];
        cal_stats.blank_reflectance = clampf((255.0f - med_z_bg) / 255.0f, 0.0f, 1.25f);
    }

    // Stationary glare & highlight-headroom check inside the fiducial/strip bounds (SmartFiducial mode)
    if (cfg_.calibration_mode == LfaCalibrationMode::SmartFiducial && sf_model.valid) {
        const auto& fc = cfg_.fiducial_config;
        if (cal_stats.strip_hard_clip_frac > 0.01f) {
            cal_stats.hard_clipped = true;
            cal_stats.glare_warning = true;
            if (cal_stats.warning_code.empty()) {
                cal_stats.warning_code = "GLARE_SATURATED";
                cal_stats.warning_message = "Bright glare clipped on strip — shift phone angle slightly";
            }
        }
        if (cal_stats.hard_clipped) {
            steady_streak_ = 0;
            ctrl_signal_history_.clear();
            pkt.status.state = StatusState::Degraded;
            pkt.status.ok = false;
            pkt.status.stable = false;
            pkt.status.confidence = 0.45f;
            pkt.status.codes = {cal_stats.warning_code.empty() ? "GLARE_SATURATED" : cal_stats.warning_code};
            pkt.status.message = cal_stats.warning_message.empty()
                ? "Bright glare clipped — shift phone angle slightly"
                : cal_stats.warning_message;
            pkt.data_json = "null";
            appendViewfinderGuideOverlays(pkt, gray.width, gray.height);
            appendOverlays(pkt, est.pose, canon_w, canon_h, step, canon_ppm, nullptr, "#f59e0b");
            return finish(pkt);
        }
        if (!cal_stats.glare_warning) {
            if (cal_stats.strip_p98_rgb >= fc.warn_clip_dn) {
                cal_stats.glare_warning = true;
                cal_stats.warning_code = "GLARE_APPROACHING_CLIP";
                cal_stats.warning_message = "Bright glare approaching clip — shift phone angle slightly";
            } else if (cal_stats.blank_reflectance > fc.strip_glare_rbg_max ||
                       (sf_model.w90_max_rgb > 20.0f &&
                        cal_stats.strip_p98_rgb > sf_model.w90_max_rgb + fc.strip_glare_excess_dn)) {
                cal_stats.glare_warning = true;
                cal_stats.warning_code = "STRIP_GLARE";
                cal_stats.warning_message = "Glare on strip — shift phone angle slightly";
            }
        }
    }

    if (!q.valid || q.control.signal < cfg_.min_control_signal) {
        steady_streak_ = 0;
        ++miss_streak_;
        if (miss_streak_ >= 3) {
            has_prev_pose_ = false;
            has_prev_fiducials_ = false;
            fid_miss_streak_ = 0;
            ctrl_signal_history_.clear();
            burst_patches_.clear();
            last_buffered_ts_ms_ = -1.0;
            last_device_id_.clear();
            strip_rel_history_.clear();
            strip_rel_jump_streak_ = 0;
        }
        pkt.status.state = StatusState::Searching;
        pkt.status.ok = false;
        pkt.status.stable = false;
        pkt.status.confidence = 0.25f;
        pkt.status.codes = {"NO_CONTROL_LINE"};
        pkt.status.message = "Strip seen, waiting for valid Control line";
        pkt.data_json = "null";
        appendViewfinderGuideOverlays(pkt, gray.width, gray.height);
        appendOverlays(pkt, est.pose, canon_w, canon_h, step, canon_ppm, nullptr, "#94a3b8");
        return finish(pkt);
    }

    // 5. Update temporal tracking anchor for next frame's smooth pose continuity.
    //    When exact 4-corner fiducial homography H was used to warp the canonical patch, map
    //    (control_x_patch, control_y_patch) directly through H so `pose.control_x/control_y`
    //    (and therefore the live thumbnail crop!) locks pixel-for-pixel onto x = 0 in the profile!
    miss_streak_ = 0;
    prev_pose_ = est.pose;
    prev_len_px_ = est.measured_length_px;
    if (sf_model.valid && sf_model.detected_upstream && sf_model.metric_to_img.valid && canon_ppm > 1e-3f) {
        const float u_c_mm = (q.control_x_patch - 0.5f * static_cast<float>(patch.width - 1)) / canon_ppm;
        const float v_c_mm = (q.control_y_patch - 0.5f * static_cast<float>(patch.height - 1)) / canon_ppm;
        const Point2f ctrl_img = mapStripToImg(sf_model.metric_to_img, cons_du_mm, cons_dv_mm, cons_dtheta_deg, u_c_mm, v_c_mm);
        prev_ctrl_x_ = ctrl_img.x;
        prev_ctrl_y_ = ctrl_img.y;
    } else {
        const float rad_c = est.pose.angle_deg * 0.017453292519943295f;
        const float u_c = (q.control_x_patch - 0.5f * static_cast<float>(patch.width - 1)) * step;
        const float v_c = (q.control_y_patch - 0.5f * static_cast<float>(patch.height - 1)) * step;
        prev_ctrl_x_ = est.pose.cx + u_c * std::cos(rad_c) - v_c * std::sin(rad_c);
        prev_ctrl_y_ = est.pose.cy + u_c * std::sin(rad_c) + v_c * std::cos(rad_c);
    }
    has_prev_pose_ = true;

    // Buffer valid canonical patch + Control-anchored 1D profiles for rolling/burst aggregation!
    // Skip pushing duplicate video frames OR glared/fiducial-warning frames so they never poison the rolling average.
    const bool is_dup_ts = (meta.timestamp_ms > 0.0 && std::abs(meta.timestamp_ms - last_buffered_ts_ms_) < 1e-6);
    const int cap = std::max(cfg_.burst_buffer_capacity, std::max(cfg_.burst_frames, cfg_.rolling_frames));
    if (cap > 0 && !is_dup_ts && !cal_stats.glare_warning) {
        if (!burst_patches_.empty() &&
            (burst_patches_.front().patch.width != patch.width || burst_patches_.front().patch.height != patch.height)) {
            burst_patches_.clear();
            ctrl_signal_history_.clear();
        }
        if (static_cast<int>(burst_patches_.size()) >= cap) {
            burst_patches_.pop_front();
        }
        burst_patches_.push_back({
            patch, q.raw_profile, q.sig_rel_raw, chroma_prof,
            q.control_x_patch, q.control_y_patch, q.control_response,
            est.pose, focus_var, glare_frac, cal_stats.view_angle_deg, cal_stats.blank_reflectance,
            sf_model.valid,
            meta.frame_index, meta.timestamp_ms, frame.width, frame.height
        });
        if (meta.timestamp_ms > 0.0) {
            last_buffered_ts_ms_ = meta.timestamp_ms;
        }
    }

    // 5b. Real-time Rolling 1D Profile Aggregation (when rolling_frames > 1)
    //     Preserve the CURRENT live frame's refined (control_x_patch, control_y_patch) so live
    //     C/T overlay lines stay locked pixel-for-pixel onto the live camera image!
    const float live_ctrl_x_patch = q.control_x_patch;
    const float live_ctrl_y_patch = q.control_y_patch;
    QuantOutput q_out = std::move(q);
    RollingStats rolling_stats;
    rolling_stats.used_frames = 1;
    rolling_stats.buffer_count = static_cast<int>(burst_patches_.size());
    rolling_stats.target_frames = std::max(1, cfg_.rolling_frames);
    rolling_stats.culled_frames = 0;
    rolling_stats.key_frame_index = meta.frame_index;

    if (cfg_.rolling_frames > 1 && !cal_stats.glare_warning && burst_patches_.size() >= 2) {
        const int avail = static_cast<int>(burst_patches_.size());
        const int n_roll = std::min(avail, cfg_.rolling_frames);
        std::vector<const BufferedPatch*> roll_frames;
        roll_frames.reserve(static_cast<size_t>(n_roll));
        for (int i = avail - n_roll; i < avail; ++i) {
            const auto& bp = burst_patches_[static_cast<size_t>(i)];
            if (bp.patch.width == patch.width && bp.patch.height == patch.height) {
                roll_frames.push_back(&bp);
            }
        }
        if (roll_frames.size() >= 2) {
            RollingStats rs;
            rs.target_frames = cfg_.rolling_frames;
            QuantOutput q_roll = aggregateBufferedProfiles(roll_frames, canon_ppm, rs);
            if (q_roll.valid) {
                q_out = std::move(q_roll);
                rolling_stats = rs;
            }
        }
    }

    // 5c. Control-Driven Result-Based Steadiness Lock (`Tracking` -> `Locked`):
    //     Depends ONLY on Control peak % range (never blocked by blank-membrane test-zone noise on negatives!)
    //     plus enough frames buffered (and 4 fiducials locked when in SmartFiducial mode with fiducials present).
    const int lock_win = (cfg_.rolling_frames > 1)
        ? cfg_.rolling_frames
        : std::max(1, cfg_.lock_required_frames);
    if (!is_dup_ts || ctrl_signal_history_.empty()) {
        ctrl_signal_history_.push_back(q_out.control.signal);
        while (static_cast<int>(ctrl_signal_history_.size()) > lock_win) {
            ctrl_signal_history_.pop_front();
        }
    }
    bool ctrl_steady = false;
    const int steady_check_n = (cfg_.rolling_frames > 1)
        ? std::min(lock_win, 5)
        : lock_win;
    if (static_cast<int>(ctrl_signal_history_.size()) >= steady_check_n) {
        const size_t start_i = ctrl_signal_history_.size() - static_cast<size_t>(steady_check_n);
        std::vector<float> sorted_c(ctrl_signal_history_.begin() + static_cast<ptrdiff_t>(start_i),
                                    ctrl_signal_history_.end());
        std::sort(sorted_c.begin(), sorted_c.end());
        const float med_c = sorted_c[sorted_c.size() / 2];
        const float denom_c = std::max(15.0f, med_c);
        float max_rel_dev = 0.0f;
        for (float v : sorted_c) {
            max_rel_dev = std::max(max_rel_dev, std::abs(v - med_c) / denom_c);
        }
        ctrl_steady = (max_rel_dev <= cfg_.lock_max_ctrl_rel_dev);
    }
    const int max_allowed_culled = cfg_.lock_require_zero_outliers ? 0 : std::max(0, cfg_.lock_max_culled_outliers);
    const int min_retained = std::max(1, lock_win - max_allowed_culled);
    const bool retained_ok = (cfg_.rolling_frames <= 1) || (rolling_stats.used_frames >= min_retained);
    const bool rolling_full_ok = (cfg_.rolling_frames <= 1 || rolling_stats.buffer_count >= cfg_.rolling_frames);
    const bool fiducials_lock_ok =
        (cfg_.calibration_mode != LfaCalibrationMode::SmartFiducial) || sf_model.valid;
    const bool locked = ctrl_steady && retained_ok && rolling_full_ok && !cal_stats.glare_warning && fiducials_lock_ok;
    if (cal_stats.glare_warning) {
        ctrl_signal_history_.clear();
    }
    steady_streak_ = locked ? lock_win : static_cast<int>(ctrl_signal_history_.size());

    // 5d. Translate calibrated peak drop -> continuous decimal Flow Flip Visual Score (0.0 .. 9.0)
    auto scoreLine = [&](LfaLineMeasurement& m) {
        if (use_linear_diff) {
            // SmartFiducial calibrated absolute linear reflectance drop (glare-invariant!):
            // normalize against matte scorecard white paper reflectance (default 0.90)
            const float norm_drop = m.signal / std::max(1.0f, 255.0f * cfg_.visual_scorecard.card_white_reflectance);
            m.visual_score = cfg_.visual_scorecard.mapLinearDropToScore(norm_drop);
        } else if (cfg_.calibration_mode != LfaCalibrationMode::Legacy) {
            // LinearSrgb baseline-normalized linear drop (already 255 * dG_lin)
            m.visual_score = cfg_.visual_scorecard.mapLinearDropToScore(m.signal / 255.0f);
        } else {
            // Legacy sRGB baseline-normalized drop (maps via sRGB scorecard knots)
            m.visual_score = cfg_.visual_scorecard.mapSrgbDropToScore(m.signal / 255.0f);
        }
    };
    scoreLine(q_out.control);
    for (auto& tm : q_out.tests) scoreLine(tm);

    // 6. Populate universal ResultPacket (`schema_version: "1.0"`)
    pkt.status.state = locked ? StatusState::Locked : StatusState::Tracking;
    pkt.status.ok = true;
    pkt.status.stable = locked;
    pkt.status.confidence = cal_stats.glare_warning
        ? 0.45f
        : clampf(0.5f + 0.5f * std::min(1.0f, q_out.control.signal / 40.0f), 0.0f, 1.0f);
    if (cal_stats.glare_warning) {
        if (!cal_stats.warning_code.empty()) pkt.status.codes.push_back(cal_stats.warning_code);
        pkt.status.message = cal_stats.warning_message.empty()
            ? "Glare detected — shift phone angle slightly"
            : cal_stats.warning_message;
    } else if (!fiducials_lock_ok) {
        pkt.status.codes.push_back("FIDUCIALS_NOT_FOUND");
        pkt.status.message = "Align 4 fiducial squares";
    } else {
        pkt.status.message = locked ? "Locked" : "Tracking strip — hold steady";
    }
    last_cal_stats_ = cal_stats;
    pkt.data_json = buildDataJson(est.pose, q_out, focus_var, glare_frac, rolling_stats,
                                  static_cast<float>(canon_w) * step, static_cast<float>(canon_h) * step,
                                  prev_ctrl_x_, prev_ctrl_y_, &cal_stats);

    appendViewfinderGuideOverlays(pkt, gray.width, gray.height);
    appendOverlays(pkt, est.pose, canon_w, canon_h, step, canon_ppm, &q_out,
                   cal_stats.glare_warning ? "#f59e0b" : (locked ? "#22c55e" : "#38bdf8"),
                   live_ctrl_x_patch, live_ctrl_y_patch, rolling_stats.latest_scale_to_ref);
    if (sf_model.valid && sf_model.metric_to_img.valid) {
        const auto& fc = cfg_.fiducial_config;
        const float hl = 0.5f * fc.rect_l_mm;
        const float hw = 0.5f * fc.rect_w_mm;
        const float t = fc.subTileMm();
        const float cx_m[4] = {fc.offset_l_mm - hl, fc.offset_l_mm + hl, fc.offset_l_mm - hl, fc.offset_l_mm + hl};
        const float cy_m[4] = {fc.offset_w_mm - hw, fc.offset_w_mm - hw, fc.offset_w_mm + hw, fc.offset_w_mm + hw};
        const char* corner_ids[4] = {"fid_tl", "fid_tr", "fid_bl", "fid_br"};
        for (int i = 0; i < 4; ++i) {
            std::vector<Point2f> sq_pts = {
                sf_model.metric_to_img.map({cx_m[i] - t, cy_m[i] - t}),
                sf_model.metric_to_img.map({cx_m[i] + t, cy_m[i] - t}),
                sf_model.metric_to_img.map({cx_m[i] + t, cy_m[i] + t}),
                sf_model.metric_to_img.map({cx_m[i] - t, cy_m[i] + t})
            };
            pkt.overlays.push_back(OverlayPrimitive::makePolygon(std::move(sq_pts), corner_ids[i], "#06b6d4", 2.0f, false));
        }
    }

    if (cfg_.include_vectors) {
        pkt.vectors.push_back({"x_mm", std::move(q_out.x_mm)});
        pkt.vectors.push_back({"raw", std::move(q_out.raw_profile)});
        pkt.vectors.push_back({"bg", std::move(q_out.global_bg)});
        pkt.vectors.push_back({"sig_rel", std::move(q_out.sig_rel)});
        pkt.vectors.push_back({"smooth", std::move(q_out.smoothed)});
    }

    return finish(pkt);
}

LfaComputer::QuantOutput LfaComputer::aggregateBufferedProfiles(
    const std::vector<const BufferedPatch*>& frames,
    float canon_ppm,
    RollingStats& stats_out) const {
    QuantOutput q;
    if (frames.empty()) return q;

    const int N = static_cast<int>(frames.size());
    stats_out.buffer_count = N;
    stats_out.used_frames = N;
    stats_out.culled_frames = 0;
    stats_out.key_frame_index = frames.back()->frame_index;

    // Choose the median-scale frame in the window as the ground-truth reference scale
    std::vector<size_t> scale_idx(frames.size());
    for (size_t i = 0; i < frames.size(); ++i) scale_idx[i] = i;
    std::sort(scale_idx.begin(), scale_idx.end(), [&](size_t a, size_t b) {
        return frames[a]->pose.px_per_mm < frames[b]->pose.px_per_mm;
    });
    const BufferedPatch* ref = frames[scale_idx[frames.size() / 2]];
    const int L = static_cast<int>(ref->sig_rel.size());
    if (L < 20) return q;

    const float xc_ref = ref->control_x_patch;
    const float sw_px = std::max(5.0f, cfg_.stripe_width_mm * canon_ppm);

    auto sample1DLinear = [](const std::vector<float>& v, float x) -> float {
        const int n = static_cast<int>(v.size());
        if (n <= 0) return 0.0f;
        x = clampf(x, 0.0f, static_cast<float>(n - 1));
        const int i0 = static_cast<int>(std::floor(x));
        const int i1 = std::min(i0 + 1, n - 1);
        const float a = x - static_cast<float>(i0);
        return v[static_cast<size_t>(i0)] * (1.0f - a) + v[static_cast<size_t>(i1)] * a;
    };

    // Two-Phase Regularized 1D Profile Registration on illumination-flattened `sig_rel_raw`:
    //   Phase 1: Sub-pixel shift-only alignment (s = 1.0) locking each Control peak dead-on to xc_ref
    //   Phase 2: Anchored at u = 0 (Control peak), optimize scale s in [1 - max_dev, 1 + max_dev]
    //            minimizing full-profile MSE_norm(s) + burst_scale_penalty * (s - 1)^2
    std::vector<std::vector<float>> aligned_sig(frames.size(), std::vector<float>(static_cast<size_t>(L), 0.0f));
    const int m_lo = clampi(static_cast<int>(std::round(0.06f * static_cast<float>(L))), 1, L - 2);
    const int m_hi = clampi(static_cast<int>(std::round(0.94f * static_cast<float>(L))), m_lo + 1, L - 2);

    for (size_t fi = 0; fi < frames.size(); ++fi) {
        const BufferedPatch* bp = frames[fi];
        if (bp == ref || static_cast<int>(bp->sig_rel.size()) != L) {
            aligned_sig[fi] = bp->sig_rel;
            continue;
        }

        // Phase 1: Fine sub-pixel Control-peak shift alignment (no scaling)
        const float half_ctrl = 2.0f * sw_px;
        const int c_lo = clampi(static_cast<int>(std::floor(xc_ref - half_ctrl)), 1, L - 2);
        const int c_hi = clampi(static_cast<int>(std::ceil(xc_ref + half_ctrl)), c_lo + 1, L - 2);
        const float max_shift = std::max(4.0f, 0.55f * sw_px);

        float best_shift = 0.0f;
        double best_ctrl_err = std::numeric_limits<double>::infinity();
        for (float ds = -max_shift; ds <= max_shift + 1e-4f; ds += 0.25f) {
            const float xc_try = bp->control_x_patch + ds;
            double err = 0.0;
            int cnt = 0;
            for (int x = c_lo; x <= c_hi; ++x) {
                const float u = static_cast<float>(x) - xc_ref;
                const float xs = xc_try + u;
                if (xs < 0.0f || xs > static_cast<float>(L - 1)) continue;
                const float d = ref->sig_rel[static_cast<size_t>(x)] - sample1DLinear(bp->sig_rel, xs);
                err += static_cast<double>(d) * static_cast<double>(d);
                ++cnt;
            }
            if (cnt > 0 && (err / cnt) < best_ctrl_err) {
                best_ctrl_err = err / cnt;
                best_shift = ds;
            }
        }
        const float xc_aligned = bp->control_x_patch + best_shift;

        // Phase 2: Control-anchored regularized scaling (anchored at u = 0).
        // When both frames were rectified via exact 4-corner fiducial homography, exact physical scale is
        // already known — bypass 1D profile stretching completely (`s = 1.0`)!
        float best_scale = 1.0f;
        const bool exact_fiducial_scale = (bp->fiducial_metric_scale && ref->fiducial_metric_scale);
        if (!exact_fiducial_scale && cfg_.burst_max_scale_dev > 1e-4f && cfg_.burst_scale_penalty < 1e5f) {
            auto evalProfileMSE = [&](float s) -> double {
                double err = 0.0;
                int cnt = 0;
                for (int x = m_lo; x <= m_hi; ++x) {
                    const float u = static_cast<float>(x) - xc_ref;
                    const float xs = xc_aligned + u / s;
                    if (xs < 0.0f || xs > static_cast<float>(L - 1)) continue;
                    const float d = ref->sig_rel[static_cast<size_t>(x)] - sample1DLinear(bp->sig_rel, xs);
                    err += static_cast<double>(d) * static_cast<double>(d);
                    ++cnt;
                }
                return (cnt > 0) ? (err / static_cast<double>(cnt)) : 1e12;
            };

            const double mse_unit = std::max(1.0, evalProfileMSE(1.0f));
            double best_cost = 1.0;
            const float max_dev = cfg_.burst_max_scale_dev;
            const float step_s = std::max(0.0025f, max_dev / 16.0f);

            for (float ds = -max_dev; ds <= max_dev + 1e-5f; ds += step_s) {
                const float s = 1.0f + ds;
                const double mse_norm = evalProfileMSE(s) / mse_unit;
                const double reg_pen = static_cast<double>(cfg_.burst_scale_penalty) * static_cast<double>(ds) * static_cast<double>(ds);
                const double cost = mse_norm + reg_pen;
                if (cost < best_cost) {
                    best_cost = cost;
                    best_scale = s;
                }
            }
        }

        for (int x = 0; x < L; ++x) {
            const float u = static_cast<float>(x) - xc_ref;
            const float xs = xc_aligned + u / best_scale;
            aligned_sig[fi][static_cast<size_t>(x)] = sample1DLinear(bp->sig_rel, xs);
        }
        if (fi + 1 == frames.size()) {
            stats_out.latest_scale_to_ref = best_scale;
        }
    }

    // Optional Rosner Generalized ESD statistical outlier culling relative to pointwise median profile
    std::vector<bool> keep(frames.size(), true);
    const bool use_esd = (cfg_.rolling_outlier_confidence > 0.0f && frames.size() >= 4);
    std::vector<float> agg_sig(static_cast<size_t>(L), 0.0f);

    if (use_esd) {
        // Compute robust pointwise median reference M(x)
        std::vector<float> med_ref(static_cast<size_t>(L), 0.0f);
        std::vector<float> col(frames.size());
        const size_t mid = frames.size() / 2;
        for (int x = 0; x < L; ++x) {
            for (size_t fi = 0; fi < frames.size(); ++fi) col[fi] = aligned_sig[fi][static_cast<size_t>(x)];
            std::sort(col.begin(), col.end());
            med_ref[static_cast<size_t>(x)] = (frames.size() % 2 == 1)
                ? col[mid]
                : 0.5f * (col[mid - 1] + col[mid]);
        }

        // Compute per-frame RMSE discrepancy d_i against pointwise median M(x)
        std::vector<float> d_rmse(frames.size(), 0.0f);
        const int span = std::max(1, m_hi - m_lo + 1);
        for (size_t fi = 0; fi < frames.size(); ++fi) {
            double ss = 0.0;
            for (int x = m_lo; x <= m_hi; ++x) {
                const double diff = static_cast<double>(aligned_sig[fi][static_cast<size_t>(x)]) -
                                    static_cast<double>(med_ref[static_cast<size_t>(x)]);
                ss += diff * diff;
            }
            d_rmse[fi] = static_cast<float>(std::sqrt(ss / static_cast<double>(span)));
        }

        // Floor sub-1-DN sensor quantization jitter (<= 0.65 DN on 0..255 scale) so ultra-clean & negative
        // rolling bursts never suffer false-positive ESD culling while real glare/smudge outliers still trigger!
        std::vector<float> d_esd(d_rmse.size());
        for (size_t fi = 0; fi < d_rmse.size(); ++fi) d_esd[fi] = std::max(0.65f, d_rmse[fi]);
        auto esd = tools::detectUpperOutliersESD(d_esd, cfg_.rolling_outlier_confidence, cfg_.rolling_max_cull, 0.20f);
        stats_out.culled_frames = esd.outlier_count;
        int retained = 0;
        for (size_t fi = 0; fi < frames.size(); ++fi) {
            keep[fi] = !esd.is_outlier[fi];
            if (keep[fi]) ++retained;
        }
        stats_out.used_frames = std::max(1, retained);

        // Compute angular span & glare slope across buffered glide frames
        float ang_min = frames[0]->view_angle_deg, ang_max = frames[0]->view_angle_deg;
        double sum_a = 0.0, sum_r = 0.0;
        for (const auto* bp : frames) {
            ang_min = std::min(ang_min, bp->view_angle_deg);
            ang_max = std::max(ang_max, bp->view_angle_deg);
            sum_a += static_cast<double>(bp->view_angle_deg);
            sum_r += static_cast<double>(bp->blank_reflectance);
        }
        stats_out.angle_span_deg = ang_max - ang_min;
        if (stats_out.angle_span_deg > 1.0f && frames.size() >= 3) {
            const double ma = sum_a / static_cast<double>(frames.size());
            const double mr = sum_r / static_cast<double>(frames.size());
            double cov = 0.0, var_a = 0.0;
            for (const auto* bp : frames) {
                const double da = static_cast<double>(bp->view_angle_deg) - ma;
                const double dr = static_cast<double>(bp->blank_reflectance) - mr;
                cov += da * dr;
                var_a += da * da;
            }
            if (var_a > 1e-6 && mr > 0.05) {
                const double slope = cov / var_a; // reflectance change per degree
                stats_out.glare_slope_pct = static_cast<float>(
                    100.0 * std::abs(slope) * static_cast<double>(stats_out.angle_span_deg) / mr);
            }
        }

        if (cfg_.scan_mode == LfaScanMode::GlideLowerEnvelope && frames.size() >= 3) {
            // In inverted absorbance drop space (`sig_rel`), glare washes out contrast (LOWERS sig_rel).
            // Taking the upper absorbance quantile (1 - glide_lower_quantile, default 75th pct = 25th pct
            // lower reflectance envelope!) among kept frames cleanly rejects localized glare dips!
            const float q_abs = clampf(1.0f - cfg_.glide_lower_quantile, 0.50f, 0.95f);
            std::vector<float> col;
            col.reserve(frames.size());
            for (int x = 0; x < L; ++x) {
                col.clear();
                for (size_t fi = 0; fi < frames.size(); ++fi) {
                    if (keep[fi]) col.push_back(aligned_sig[fi][static_cast<size_t>(x)]);
                }
                if (col.empty()) continue;
                std::sort(col.begin(), col.end());
                const float fidx = q_abs * static_cast<float>(col.size() - 1);
                const size_t i0 = static_cast<size_t>(std::floor(fidx));
                const size_t i1 = std::min(col.size() - 1, i0 + 1);
                const float frac = fidx - static_cast<float>(i0);
                agg_sig[static_cast<size_t>(x)] = col[i0] * (1.0f - frac) + col[i1] * frac;
            }
        } else {
            // Mean-aggregate the ESD-cleaned retained profiles (optimal 1/sqrt(N-k*) Gaussian reduction!)
            const double inv_ret = 1.0 / static_cast<double>(stats_out.used_frames);
            for (int x = 0; x < L; ++x) {
                double s = 0.0;
                for (size_t fi = 0; fi < frames.size(); ++fi) {
                    if (keep[fi]) s += static_cast<double>(aligned_sig[fi][static_cast<size_t>(x)]);
                }
                agg_sig[static_cast<size_t>(x)] = static_cast<float>(s * inv_ret);
            }
        }
    } else if (cfg_.scan_mode == LfaScanMode::GlideLowerEnvelope && frames.size() >= 3) {
        float ang_min = frames[0]->view_angle_deg, ang_max = frames[0]->view_angle_deg;
        double sum_a = 0.0, sum_r = 0.0;
        for (const auto* bp : frames) {
            ang_min = std::min(ang_min, bp->view_angle_deg);
            ang_max = std::max(ang_max, bp->view_angle_deg);
            sum_a += static_cast<double>(bp->view_angle_deg);
            sum_r += static_cast<double>(bp->blank_reflectance);
        }
        stats_out.angle_span_deg = ang_max - ang_min;
        if (stats_out.angle_span_deg > 1.0f) {
            const double ma = sum_a / static_cast<double>(frames.size());
            const double mr = sum_r / static_cast<double>(frames.size());
            double cov = 0.0, var_a = 0.0;
            for (const auto* bp : frames) {
                const double da = static_cast<double>(bp->view_angle_deg) - ma;
                const double dr = static_cast<double>(bp->blank_reflectance) - mr;
                cov += da * dr;
                var_a += da * da;
            }
            if (var_a > 1e-6 && mr > 0.05) {
                stats_out.glare_slope_pct = static_cast<float>(
                    100.0 * std::abs(cov / var_a) * static_cast<double>(stats_out.angle_span_deg) / mr);
            }
        }
        const float q_abs = clampf(1.0f - cfg_.glide_lower_quantile, 0.50f, 0.95f);
        std::vector<float> col(frames.size());
        for (int x = 0; x < L; ++x) {
            for (size_t fi = 0; fi < frames.size(); ++fi) col[fi] = aligned_sig[fi][static_cast<size_t>(x)];
            std::sort(col.begin(), col.end());
            const float fidx = q_abs * static_cast<float>(col.size() - 1);
            const size_t i0 = static_cast<size_t>(std::floor(fidx));
            const size_t i1 = std::min(col.size() - 1, i0 + 1);
            const float frac = fidx - static_cast<float>(i0);
            agg_sig[static_cast<size_t>(x)] = col[i0] * (1.0f - frac) + col[i1] * frac;
        }
    } else if (cfg_.burst_agg_mode == LfaBurstAggMode::ProfileMean) {
        const double inv_n = 1.0 / static_cast<double>(frames.size());
        for (int x = 0; x < L; ++x) {
            double s = 0.0;
            for (size_t fi = 0; fi < frames.size(); ++fi) s += static_cast<double>(aligned_sig[fi][static_cast<size_t>(x)]);
            agg_sig[static_cast<size_t>(x)] = static_cast<float>(s * inv_n);
        }
    } else {
        std::vector<float> col(frames.size());
        const size_t mid = frames.size() / 2;
        for (int x = 0; x < L; ++x) {
            for (size_t fi = 0; fi < frames.size(); ++fi) col[fi] = aligned_sig[fi][static_cast<size_t>(x)];
            std::sort(col.begin(), col.end());
            agg_sig[static_cast<size_t>(x)] = (frames.size() % 2 == 1)
                ? col[mid]
                : 0.5f * (col[mid - 1] + col[mid]);
        }
    }

    // Identify the "medoid" key frame among retained frames (minimum RMSE to final aggregated profile)
    double best_medoid_ss = std::numeric_limits<double>::infinity();
    float resp_sum = 0.0f;
    int resp_cnt = 0;
    for (size_t fi = 0; fi < frames.size(); ++fi) {
        if (!keep[fi]) continue;
        resp_sum += frames[fi]->control_response;
        ++resp_cnt;
        double ss = 0.0;
        for (int x = m_lo; x <= m_hi; ++x) {
            const double diff = static_cast<double>(aligned_sig[fi][static_cast<size_t>(x)]) -
                                static_cast<double>(agg_sig[static_cast<size_t>(x)]);
            ss += diff * diff;
        }
        if (ss < best_medoid_ss) {
            best_medoid_ss = ss;
            stats_out.key_frame_index = frames[fi]->frame_index;
        }
    }

    const float mean_resp = (resp_cnt > 0) ? (resp_sum / static_cast<float>(resp_cnt)) : ref->control_response;
    const std::vector<float>* ref_chroma = (static_cast<int>(ref->chroma_profile.size()) == L) ? &ref->chroma_profile : nullptr;
    q = quantifyFrom1DProfile(agg_sig, xc_ref, ref->control_y_patch, mean_resp, canon_ppm, true, ref_chroma);
    return q;
}

ResultPacket LfaComputer::computeRegisteredBurstAverage(int max_frames) const {
    using Clock = std::chrono::steady_clock;
    const auto t_start = Clock::now();

    ResultPacket pkt;
    pkt.analyzer_id = id();
    pkt.analyzer_version = version();

    if (burst_patches_.empty()) {
        pkt.status.state = StatusState::Searching;
        pkt.status.ok = false;
        pkt.status.codes = {"EMPTY_BURST_BUFFER"};
        pkt.status.message = "No valid registered frames buffered for burst averaging.";
        return pkt;
    }

    const int avail = static_cast<int>(burst_patches_.size());
    const int req_n = (max_frames > 0) ? max_frames : cfg_.burst_frames;
    const int n_use = (req_n > 0 && req_n < avail) ? req_n : avail;
    const auto& latest = burst_patches_.back();
    const int pw = latest.patch.width;
    const int ph = latest.patch.height;

    std::vector<const BufferedPatch*> frames;
    frames.reserve(static_cast<size_t>(n_use));
    float focus_sum = 0.0f;
    float glare_sum = 0.0f;
    for (int i = avail - n_use; i < avail; ++i) {
        const auto& bp = burst_patches_[static_cast<size_t>(i)];
        if (bp.patch.width != pw || bp.patch.height != ph) continue;
        frames.push_back(&bp);
        focus_sum += bp.focus_var;
        glare_sum += bp.glare_frac;
    }
    const int count = static_cast<int>(frames.size());
    if (count <= 0) return pkt;
    const float inv_n = 1.0f / static_cast<float>(count);

    const float canon_ppm = (cfg_.registration_mode == LfaRegistrationMode::FixedRoi)
        ? latest.pose.px_per_mm
        : cfg_.canonical_px_per_mm;

    QuantOutput q;
    RollingStats rolling_stats;
    rolling_stats.used_frames = count;
    rolling_stats.buffer_count = count;
    rolling_stats.target_frames = req_n;
    rolling_stats.culled_frames = 0;
    rolling_stats.key_frame_index = latest.frame_index;

    const bool use_profile_mode = (cfg_.burst_agg_mode == LfaBurstAggMode::ProfileMean ||
                                   cfg_.burst_agg_mode == LfaBurstAggMode::ProfileMedian);

    if (use_profile_mode && !latest.sig_rel.empty()) {
        q = aggregateBufferedProfiles(frames, canon_ppm, rolling_stats);
    } else {
        // 2D Canonical Patch aggregation (ImageMean or ImageMedian)
        ImageF32 agg_patch(pw, ph, 0.0f);
        if (cfg_.burst_agg_mode == LfaBurstAggMode::ImageMean) {
            for (const auto* bp : frames) {
                for (size_t k = 0; k < agg_patch.size(); ++k) agg_patch.data[k] += bp->patch.data[k];
            }
            for (float& v : agg_patch.data) v *= inv_n;
        } else {
            std::vector<float> vals(frames.size());
            const size_t mid = frames.size() / 2;
            for (size_t k = 0; k < agg_patch.size(); ++k) {
                for (size_t fi = 0; fi < frames.size(); ++fi) vals[fi] = frames[fi]->patch.data[k];
                std::sort(vals.begin(), vals.end());
                agg_patch.data[k] = (frames.size() % 2 == 1) ? vals[mid] : 0.5f * (vals[mid - 1] + vals[mid]);
            }
        }
        q = quantifyCanonicalPatch(agg_patch, canon_ppm, false);
    }

    pkt.frame_index = latest.frame_index;
    pkt.timestamp_ms = latest.timestamp_ms;
    pkt.width = latest.img_w;
    pkt.height = latest.img_h;
    pkt.status.state = q.valid ? StatusState::Locked : StatusState::Degraded;
    pkt.status.ok = q.valid;
    pkt.status.stable = q.valid;
    pkt.status.confidence = q.valid ? 0.98f : 0.0f;
    pkt.status.message = q.valid ? "Registered burst capture complete" : "Burst quantification failed";

    if (q.valid) {
        const bool burst_linear_diff = (cfg_.calibration_mode == LfaCalibrationMode::SmartFiducial &&
                                        last_cal_stats_.applied && last_cal_stats_.fallback.empty());
        auto scoreBurstLine = [&](LfaLineMeasurement& m) {
            if (burst_linear_diff) {
                const float norm_drop = m.signal / std::max(1.0f, 255.0f * cfg_.visual_scorecard.card_white_reflectance);
                m.visual_score = cfg_.visual_scorecard.mapLinearDropToScore(norm_drop);
            } else if (cfg_.calibration_mode != LfaCalibrationMode::Legacy) {
                m.visual_score = cfg_.visual_scorecard.mapLinearDropToScore(m.signal / 255.0f);
            } else {
                m.visual_score = cfg_.visual_scorecard.mapSrgbDropToScore(m.signal / 255.0f);
            }
        };
        scoreBurstLine(q.control);
        for (auto& tm : q.tests) scoreBurstLine(tm);

        const float step = latest.pose.px_per_mm / std::max(1e-3f, canon_ppm);
        const float rad_c = latest.pose.angle_deg * 0.017453292519943295f;
        const float live_cx = use_profile_mode ? latest.control_x_patch : q.control_x_patch;
        const float live_cy = use_profile_mode ? latest.control_y_patch : q.control_y_patch;
        const float u_c = (live_cx - 0.5f * static_cast<float>(pw - 1)) * step;
        const float v_c = (live_cy - 0.5f * static_cast<float>(ph - 1)) * step;
        const float ctrl_wx = latest.pose.cx + u_c * std::cos(rad_c) - v_c * std::sin(rad_c);
        const float ctrl_wy = latest.pose.cy + u_c * std::sin(rad_c) + v_c * std::cos(rad_c);
        pkt.data_json = buildDataJson(latest.pose, q, focus_sum * inv_n, glare_sum * inv_n, rolling_stats,
                                      static_cast<float>(pw) * step, static_cast<float>(ph) * step,
                                      ctrl_wx, ctrl_wy, &last_cal_stats_);
        appendViewfinderGuideOverlays(pkt, latest.img_w, latest.img_h);
        appendOverlays(pkt, latest.pose, pw, ph, step, canon_ppm, &q, "#22c55e",
                       live_cx, live_cy, rolling_stats.latest_scale_to_ref);
        if (cfg_.include_vectors) {
            pkt.vectors.push_back({"x_mm", std::move(q.x_mm)});
            pkt.vectors.push_back({"raw", std::move(q.raw_profile)});
            pkt.vectors.push_back({"bg", std::move(q.global_bg)});
            pkt.vectors.push_back({"sig_rel", std::move(q.sig_rel)});
            pkt.vectors.push_back({"smooth", std::move(q.smoothed)});
        }
    }

    pkt.elapsed_ms = std::chrono::duration<double, std::milli>(Clock::now() - t_start).count();
    return pkt;
}

} // namespace computers
} // namespace fia
