// ============================================================================
// Simulated Portrait Cassette Validation Dataset & Benchmark Suite (v2)
//
// Realistic 3D Molded Cassette Window Physics:
//   - Outer bezel opening (flush with sticker, z = 0 mm): 11.5 x 15.5 mm (R = 2.75 mm)
//   - Curved quarter-ellipse rounded plastic bezel tapering down h = 3.0 mm
//   - Inner visible opening (at LFA strip plane, z = -3.0 mm): 8.5 x 12.0 mm (R = 1.25 mm)
//   - Exact 5.0 mm wide nitrocellulose LFA strip centered inside inner aperture
//       (T at -1.50 mm, C at +3.50 mm -> 4.50 mm above T, 2.50 mm below C!)
//   - 12-step 3D ray-marched curved-bezel cast shadow landing DIRECTLY onto the
//     5.0 mm LFA strip itself across oblique lighting angles (22 deg -> 54 deg)!
//   - Realistic sticker-to-window misplacement (+/-1.0 mm, +/-2.5 deg), 4 phone/light/
//     defocus/wet-sheen contexts (48 scenes), and real ISO/IEC 15417 Code 128C barcodes!
// ============================================================================

#include "fia/computers/lfa_computer.hpp"
#include "synthetic_lfa.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace {

float clampf(float x, float lo, float hi) { return std::max(lo, std::min(hi, x)); }

double extractJsonNum(const std::string& json, const std::string& key, size_t start_pos = 0) {
    const std::string needle = "\"" + key + "\":";
    const size_t pos = json.find(needle, start_pos);
    if (pos == std::string::npos) return std::nan("");
    const char* p = json.c_str() + pos + needle.size();
    char* endp = nullptr;
    const double val = std::strtod(p, &endp);
    return (endp == p) ? std::nan("") : val;
}

std::string extractJsonStr(const std::string& json, const std::string& key, size_t start_pos = 0) {
    const std::string needle = "\"" + key + "\":\"";
    const size_t pos = json.find(needle, start_pos);
    if (pos == std::string::npos) return "";
    const size_t s = pos + needle.size();
    const size_t e = json.find('"', s);
    return (e == std::string::npos) ? "" : json.substr(s, e - s);
}

bool extractJsonBool(const std::string& json, const std::string& key, size_t start_pos = 0) {
    const std::string needle = "\"" + key + "\":";
    const size_t pos = json.find(needle, start_pos);
    if (pos == std::string::npos) return false;
    return json.compare(pos + needle.size(), 4, "true") == 0;
}

static constexpr const char* kCode128Patterns[107] = {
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

std::vector<int> encodeCode128C(const std::string& four_digits) {
    const int p1 = std::stoi(four_digits.substr(0, 2));
    const int p2 = std::stoi(four_digits.substr(2, 2));
    const int start_c = 105;
    const int chk = (start_c + 1 * p1 + 2 * p2) % 103;
    const int seq[5] = {start_c, p1, p2, chk, 106};
    std::vector<int> mods;
    mods.reserve(57);
    for (int v : seq) {
        const char* pat = kCode128Patterns[v];
        for (int i = 0; pat[i] != '\0'; ++i) {
            const int cnt = pat[i] - '0';
            const int is_bar = (i % 2 == 0) ? 1 : 0;
            for (int k = 0; k < cnt; ++k) mods.push_back(is_bar);
        }
    }
    return mods;
}

struct PhantomDef {
    std::string id;
    std::string label;
    float dG_C;
    float dG_T;
    float dx_mm;
    float dy_mm;
    float rot_deg;
};

struct CameraContext {
    std::string name;
    int isp_kind;        // 0 = Neutral sRGB, 1 = Harsh Phone B (S-curve + neg CCM + warm), 2 = Cool Flat Phone C
    float ppm;           // Camera zoom (px/mm)
    float tilt_deg;      // Hand roll around Portrait +90 deg
    float psf_sigma_mm;  // Optical defocus Gaussian blur sigma (mm)
    float light_az_deg;  // Oblique light azimuth (0=right, 90=bottom, 180=left, 270=top)
    float light_el_deg;  // Oblique light angle off vertical (22..54 deg -> true shadow ONTO strip!)
    float grad_frac;     // Smooth scene lighting gradient across sticker
    float strip_glare;   // Uniform wet-NC specular sheen added only on strip
    float exposure_gain; // Exposure multiplier
    float noise_dn;      // Gaussian CMOS read noise (DN)
};

// Signed inward distance to rounded rect centered at (0,0) with half-sizes (hx, hy) and corner radius r.
// Positive strictly inside, 0 on boundary, negative outside.
float roundedRectInwardDist(float x, float y, float hx, float hy, float r) {
    const float qx = std::abs(x) - (hx - r);
    const float qy = std::abs(y) - (hy - r);
    const float out_d = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f));
    const float in_d = std::min(std::max(qx, qy), 0.0f);
    return r - (out_d + in_d);
}

// 3D curved rounded bezel height surface z_bezel(wx, wy) in [-3.0, 0.0] mm:
//   - Outside 11.5 x 15.5 mm (R=2.75): z = 0.0 mm (flat cassette/sticker top face)
//   - Inside 8.5 x 12.0 mm (R=1.25):   z = -3.0 mm (recessed LFA strip plane)
//   - Between outer & inner edges:     smooth quarter-ellipse fillet curving down 3.0 mm!
float evalBezelHeightMm(float wx, float wy) {
    const float d_out = roundedRectInwardDist(wx, wy, 5.75f, 7.75f, 2.75f);
    if (d_out <= 0.0f) return 0.0f;
    const float d_in = roundedRectInwardDist(wx, wy, 4.25f, 6.00f, 1.25f);
    if (d_in >= 0.0f) return -3.0f;
    // Normalized radial progress u in [0..1] from inner opening (0) to outer lip (1)
    const float u = clampf((-d_in) / std::max(1e-4f, (-d_in) + d_out), 0.0f, 1.0f);
    return -3.0f * std::sqrt(std::max(0.0f, 1.0f - u * u));
}

// 12-step 3D ray-marched visibility factor in [0..1] from point (wx, wy, z0) toward oblique light!
// Casts REAL curved 3D bezel shadows directly across the 5.0 mm LFA strip & recessed plastic!
float evalRecessLightVisibility(float wx, float wy, float z0, float tan_el, float cos_az, float sin_az) {
    float min_clear = 10.0f;
    constexpr int kSteps = 12;
    const float dz = (0.0f - z0) / static_cast<float>(kSteps);
    for (int s = 1; s <= kSteps; ++s) {
        const float z_ray = z0 + static_cast<float>(s) * dz;
        const float dist = (z_ray - z0) * tan_el;
        const float rx = wx + dist * cos_az;
        const float ry = wy + dist * sin_az;
        const float z_surf = evalBezelHeightMm(rx, ry);
        min_clear = std::min(min_clear, z_ray - z_surf);
    }
    // Realistic finite-lamp penumbra (~0.55 mm vertical clearance transition)
    return clampf(0.5f + min_clear / 0.55f, 0.0f, 1.0f);
}

float srgbEncode(float lin) {
    const float x = clampf(lin, 0.0f, 1.0f);
    return (x <= 0.0031308f) ? (12.92f * x) : (1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f);
}

std::array<float, 3> applyCameraISP(std::array<float, 3> lin, int isp_kind, float gain) {
    std::array<float, 3> enc = {0, 0, 0};
    if (isp_kind == 0) {
        for (int c = 0; c < 3; ++c) enc[c] = srgbEncode(lin[c] * gain);
    } else if (isp_kind == 1) {
        const double r = lin[0], g = lin[1], b = lin[2];
        const double cr = std::max(0.0, 1.28 * r - 0.20 * g - 0.08 * b);
        const double cg = std::max(0.0, -0.24 * r + 1.48 * g - 0.24 * b);
        const double cb = std::max(0.0, -0.05 * r - 0.15 * g + 1.20 * b);
        const double wb[3] = {0.88 * gain * cr + 0.025, 0.80 * gain * cg + 0.025, 0.68 * gain * cb + 0.025};
        for (int c = 0; c < 3; ++c) {
            const float gs = srgbEncode(static_cast<float>(wb[c]));
            const float sc = gs + 0.075f * std::sin(2.0f * 3.14159265f * gs - 3.14159265f);
            enc[c] = clampf(sc, 0.0f, 1.0f);
        }
    } else {
        const double r = lin[0], g = lin[1], b = lin[2];
        const double cr = std::max(0.0, 1.12 * r - 0.08 * g - 0.04 * b);
        const double cg = std::max(0.0, -0.10 * r + 1.22 * g - 0.12 * b);
        const double cb = std::max(0.0, -0.04 * r - 0.10 * g + 1.14 * b);
        const double wb[3] = {0.78 * gain * cr + 0.015, 0.86 * gain * cg + 0.015, 0.84 * gain * cb + 0.015};
        for (int c = 0; c < 3; ++c) {
            const float gs = srgbEncode(static_cast<float>(wb[c]));
            const float flat = 0.04f + 0.90f * std::pow(gs, 0.94f);
            enc[c] = clampf(flat, 0.0f, 1.0f);
        }
    }
    return enc;
}

void gaussianBlurLinearRGB(std::vector<float>& buf, int W, int H, float sigma_px) {
    if (sigma_px < 0.25f) return;
    const int rad = std::min(24, std::max(1, static_cast<int>(std::ceil(3.0f * sigma_px))));
    std::vector<float> ker(static_cast<size_t>(2 * rad + 1));
    double sum = 0.0;
    for (int k = -rad; k <= rad; ++k) {
        const double w = std::exp(-0.5 * (k * k) / (sigma_px * sigma_px));
        ker[static_cast<size_t>(k + rad)] = static_cast<float>(w);
        sum += w;
    }
    for (float& w : ker) w = static_cast<float>(w / sum);

    std::vector<float> tmp(buf.size(), 0.0f);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float acc[3] = {0, 0, 0};
            for (int k = -rad; k <= rad; ++k) {
                const int sx = std::max(0, std::min(W - 1, x + k));
                const float w = ker[static_cast<size_t>(k + rad)];
                const size_t idx = static_cast<size_t>((y * W + sx) * 3);
                acc[0] += w * buf[idx + 0]; acc[1] += w * buf[idx + 1]; acc[2] += w * buf[idx + 2];
            }
            const size_t dst = static_cast<size_t>((y * W + x) * 3);
            tmp[dst + 0] = acc[0]; tmp[dst + 1] = acc[1]; tmp[dst + 2] = acc[2];
        }
    }
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float acc[3] = {0, 0, 0};
            for (int k = -rad; k <= rad; ++k) {
                const int sy = std::max(0, std::min(H - 1, y + k));
                const float w = ker[static_cast<size_t>(k + rad)];
                const size_t idx = static_cast<size_t>((sy * W + x) * 3);
                acc[0] += w * tmp[idx + 0]; acc[1] += w * tmp[idx + 1]; acc[2] += w * tmp[idx + 2];
            }
            const size_t dst = static_cast<size_t>((y * W + x) * 3);
            buf[dst + 0] = acc[0]; buf[dst + 1] = acc[1]; buf[dst + 2] = acc[2];
        }
    }
}

fia::ImageU8 renderCassetteScene(const PhantomDef& ph,
                                 const CameraContext& ctx,
                                 uint32_t seed) {
    const int W = 720, H = 960;
    const fia::tools::SmartFiducialConfig sf_cfg;
    const auto bar_mods = encodeCode128C(ph.id);
    const float cx0 = 0.5f * static_cast<float>(W);
    const float cy0 = 0.5f * static_cast<float>(H);
    const float rad = (90.0f + ctx.tilt_deg) * 0.017453292519943295f;
    const float ux = std::cos(rad), uy = std::sin(rad);
    const float vx = -uy, vy = ux;

    const float hl = 12.5f, hw = 11.5f, t = 3.0f, border_mm = 0.22f;
    const float tan5 = std::tan(5.0f * 3.14159265f / 180.0f);
    const std::array<fia::Point2f, 4> corners = {{{-hl, -hw}, {+hl, -hw}, {-hl, +hw}, {+hl, +hw}}};
    const std::array<float, 4> mid_grays = {0.72f, 0.52f, 0.34f, 0.18f};
    const float sigma_line = 0.90f / 2.35482f;
    const float mod_mm = 0.22f;
    const float bar_total_mm = 57.0f * mod_mm;

    const float wrad = ph.rot_deg * 0.017453292519943295f;
    const float wc = std::cos(wrad), ws = std::sin(wrad);

    // 3D oblique light vector (pointing toward the light source)
    const float az_rad = ctx.light_az_deg * 0.017453292519943295f;
    const float el_rad = ctx.light_el_deg * 0.017453292519943295f;
    const float cos_az = std::cos(az_rad), sin_az = std::sin(az_rad);
    const float tan_el = std::tan(el_rad);
    const float lx = std::sin(el_rad) * cos_az;
    const float ly = std::sin(el_rad) * sin_az;
    const float lz = std::cos(el_rad);

    static constexpr float kScRgb[9][3] = {
        {0.9734f, 0.9301f, 0.9647f}, {0.9473f, 0.8963f, 0.9216f}, {0.9216f, 0.8469f, 0.8632f},
        {0.9047f, 0.7991f, 0.8308f}, {0.8469f, 0.6514f, 0.7011f}, {0.7305f, 0.4287f, 0.5210f},
        {0.6105f, 0.2122f, 0.3185f}, {0.4910f, 0.0369f, 0.1274f}, {0.4233f, 0.0123f, 0.0452f}
    };

    std::vector<float> lin_buf(static_cast<size_t>(W * H * 3), 0.0f);

    for (int y = 0; y < H; ++y) {
        const float dy_px = static_cast<float>(y) - cy0;
        for (int x = 0; x < W; ++x) {
            const float dx_px = static_cast<float>(x) - cx0;
            const float l_mm = (dx_px * ux + dy_px * uy) / ctx.ppm;
            const float w_mm = (dx_px * vx + dy_px * vy) / ctx.ppm;
            const float xp = -w_mm;
            const float yp = +l_mm;

            const float illum_scene = 1.0f + 0.5f * ctx.grad_frac * clampf(xp / 16.5f, -1.0f, 1.0f);

            const float wx0 = xp - ph.dx_mm;
            const float wy0 = yp - ph.dy_mm;
            const float wx =  wx0 * wc + wy0 * ws;
            const float wy = -wx0 * ws + wy0 * wc;
            const float d_out = roundedRectInwardDist(wx, wy, 5.75f, 7.75f, 2.75f);
            const float d_in  = roundedRectInwardDist(wx, wy, 4.25f, 6.00f, 1.25f);

            std::array<float, 3> lin = {0.10f, 0.11f, 0.12f};

            if (std::abs(xp) <= 18.0f && std::abs(yp) <= 26.0f) {
                lin = {0.49f * illum_scene, 0.49f * illum_scene, 0.49f * illum_scene};
            }

            if (d_in > 0.0f) {
                // Inside 8.5 x 12.0 mm (R=1.25) recessed inner aperture at z = -3.0 mm!
                // True 12-step 3D curved-bezel cast shadow landing DIRECTLY onto strip & floor!
                const float vis = evalRecessLightVisibility(wx, wy, -3.0f, tan_el, cos_az, sin_az);
                const float ao = 1.0f - 0.14f * std::exp(-d_in / 0.95f);
                // 44% realistic shadow contrast (ambient room bounce = 56%, direct lamp = 44%)
                const float win_illum = illum_scene * ao * (0.56f + 0.44f * vis);

                if (std::abs(wx) <= 2.50f) {
                    // Exact 5.0 mm wide nitrocellulose LFA strip centered inside window!
                    const float g_c = std::exp(-0.5f * std::pow((wy - 3.5f) / sigma_line, 2.0f));
                    const float g_t = std::exp(-0.5f * std::pow((wy + 1.5f) / sigma_line, 2.0f));
                    const float drop_g = ph.dG_C * g_c + ph.dG_T * g_t;
                    const float r_bg = 0.86f;
                    lin = {
                        clampf((r_bg - 0.18f * drop_g) * win_illum + ctx.strip_glare, 0.02f, 0.98f),
                        clampf((r_bg - 1.00f * drop_g) * win_illum + ctx.strip_glare, 0.02f, 0.98f),
                        clampf((r_bg - 0.72f * drop_g) * win_illum + ctx.strip_glare, 0.02f, 0.98f)
                    };
                } else {
                    lin = {0.45f * win_illum, 0.45f * win_illum, 0.45f * win_illum};
                }
            } else if (d_out > 0.0f) {
                // On the curved 3.0 mm rounded plastic bezel wall between 11.5x15.5 (R=2.75) and 8.5x12.0 (R=1.25)!
                const float eps = 0.08f;
                const float z_c = evalBezelHeightMm(wx, wy);
                const float dzdx = (evalBezelHeightMm(wx + eps, wy) - evalBezelHeightMm(wx - eps, wy)) / (2.0f * eps);
                const float dzdy = (evalBezelHeightMm(wx, wy + eps) - evalBezelHeightMm(wx, wy - eps)) / (2.0f * eps);
                const float nlen = std::sqrt(dzdx * dzdx + dzdy * dzdy + 1.0f);
                const float nx = -dzdx / nlen, ny = -dzdy / nlen, nz = 1.0f / nlen;
                const float ndotl = std::max(0.0f, nx * lx + ny * ly + nz * lz);
                const float vis = evalRecessLightVisibility(wx, wy, z_c + 0.05f, tan_el, cos_az, sin_az);
                const float shade = illum_scene * (0.42f + 0.65f * ndotl * (0.35f + 0.65f * vis));
                const float b_gray = clampf(0.49f * shade, 0.08f, 0.78f);
                lin = {b_gray, b_gray, b_gray};
            } else if (std::abs(xp) <= 16.5f && std::abs(yp) <= 17.5f) {
                // On the flat 33 x 35 mm Portrait Smart Fiducial sticker surface (z = 0 mm)
                lin = {0.50f * illum_scene, 0.50f * illum_scene, 0.50f * illum_scene};

                if (std::abs(yp + hl) <= 3.0f && std::abs(xp) <= 0.5f * bar_total_mm) {
                    const float xb = xp + 0.5f * bar_total_mm;
                    const int mi = std::max(0, std::min(56, static_cast<int>(std::floor(xb / mod_mm))));
                    if (bar_mods[static_cast<size_t>(mi)] == 1) {
                        lin = {0.04f * illum_scene, 0.04f * illum_scene, 0.04f * illum_scene};
                    }
                } else if (xp >= -14.5f && xp <= -7.0f && std::abs(yp) <= 7.65f) {
                    lin = {0.90f * illum_scene, 0.90f * illum_scene, 0.90f * illum_scene};
                    if (xp >= -11.65f && xp <= -7.50f) {
                        for (int bi = 0; bi < 9; ++bi) {
                            const float by = -6.48f + static_cast<float>(bi) * 1.62f;
                            if (std::abs(yp - by) <= 0.45f) {
                                lin = {
                                    kScRgb[bi][0] * illum_scene,
                                    kScRgb[bi][1] * illum_scene,
                                    kScRgb[bi][2] * illum_scene
                                };
                                break;
                            }
                        }
                    }
                } else if (xp >= 5.95f && xp <= 7.75f &&
                           (std::abs(yp + 1.5f) <= 0.24f || std::abs(yp - 3.5f) <= 0.24f)) {
                    lin = {0.04f * illum_scene, 0.04f * illum_scene, 0.04f * illum_scene};
                } else {
                    for (int ci = 0; ci < 4; ++ci) {
                        const float du = l_mm - corners[static_cast<size_t>(ci)].x;
                        const float dv = w_mm - corners[static_cast<size_t>(ci)].y;
                        if (std::abs(du) <= t && std::abs(dv) <= t) {
                            if (std::abs(du) >= t - border_mm || std::abs(dv) >= t - border_mm) {
                                lin = {0.03f * illum_scene, 0.03f * illum_scene, 0.03f * illum_scene};
                            } else if (dv < 0.0f) {
                                const float edge_u = (dv + 0.5f * t) * tan5;
                                const float refl = (du < edge_u) ? 0.05f : 0.90f;
                                lin = {refl * illum_scene, refl * illum_scene, refl * illum_scene};
                            } else if (du < 0.0f) {
                                const float gv = mid_grays[static_cast<size_t>(ci)];
                                lin = {gv * illum_scene, gv * illum_scene, gv * illum_scene};
                            } else if (ci < 3) {
                                const auto& rd = sf_cfg.red_d65_srgb[static_cast<size_t>(ci)];
                                lin = {rd[0] * illum_scene, rd[1] * illum_scene, rd[2] * illum_scene};
                            } else {
                                lin = {0.52f * illum_scene, 0.52f * illum_scene, 0.52f * illum_scene};
                            }
                            break;
                        }
                    }
                }
            }

            const size_t idx = static_cast<size_t>((y * W + x) * 3);
            lin_buf[idx + 0] = lin[0];
            lin_buf[idx + 1] = lin[1];
            lin_buf[idx + 2] = lin[2];
        }
    }

    if (ctx.psf_sigma_mm > 0.01f) {
        gaussianBlurLinearRGB(lin_buf, W, H, ctx.psf_sigma_mm * ctx.ppm);
    }

    std::mt19937 rng(seed);
    std::normal_distribution<float> ndist(0.0f, ctx.noise_dn);
    fia::ImageU8 out(W, H, fia::PixelFormat::RGBA8, 255);
    for (int y = 0; y < H; ++y) {
        uint8_t* dst = out.row(y);
        for (int x = 0; x < W; ++x) {
            const size_t idx = static_cast<size_t>((y * W + x) * 3);
            const auto enc = applyCameraISP({lin_buf[idx + 0], lin_buf[idx + 1], lin_buf[idx + 2]},
                                            ctx.isp_kind, ctx.exposure_gain);
            for (int c = 0; c < 3; ++c) {
                const float v = clampf(enc[static_cast<size_t>(c)] * 255.0f + ndist(rng), 0.0f, 255.0f);
                dst[x * 4 + c] = static_cast<uint8_t>(std::round(v));
            }
            dst[x * 4 + 3] = 255;
        }
    }
    return out;
}

} // namespace

int main() {
    const std::vector<PhantomDef> phantoms = {
        {"0101", "Negative",           0.52f, 0.000f,  0.0f,  0.0f,  0.0f},
        {"0102", "Ultra-Faint LoD",    0.52f, 0.052f,  0.0f,  0.0f,  0.0f},
        {"0103", "Weak Positive",      0.52f, 0.130f,  0.0f,  0.0f,  0.0f},
        {"0104", "Low-Moderate",       0.52f, 0.234f,  0.0f,  0.0f,  0.0f},
        {"0105", "Moderate",           0.52f, 0.338f,  0.0f,  0.0f,  0.0f},
        {"0106", "Strong",             0.52f, 0.468f,  0.0f,  0.0f,  0.0f},
        {"0107", "Very Strong",        0.52f, 0.624f,  0.0f,  0.0f,  0.0f},
        {"0108", "Ratio=1.00 Match",   0.48f, 0.480f,  0.0f,  0.0f,  0.0f},
        {"0109", "Shift (+0.9,-0.7)",  0.52f, 0.234f, +0.9f, -0.7f,  0.0f},
        {"0110", "Shift (-1.0,+0.8)",  0.52f, 0.338f, -1.0f, +0.8f,  0.0f},
        {"0111", "Skewed (+2.5 deg)",  0.52f, 0.234f, +0.4f, +0.3f, +2.5f},
        {"0112", "Neg + Skew (-2.5°)", 0.52f, 0.000f, -0.5f, -0.4f, -2.5f},
    };

    // 4 Realistic Camera + Lighting Contexts with TRUE 3D Rounded-Bezel Shadows ONTO the 5.0 mm LFA Strip!
    //   - PhoneA_Daylight_22deg      : Overhead daylight (22 deg), sharp focus
    //   - PhoneB_Warm_52degSideShad  : Harsh S-curve + Warm 2856K + 52 deg side shadow sweeping ACROSS strip!
    //   - PhoneC_Fluor_48deg_Blur    : Cool Fluorescent + 48 deg oblique shadow + 0.16 mm soft defocus
    //   - PhoneB_Dim_54degBot_Wet    : Dim Harsh Phone B + 54 deg oblique shadow + 8% wet sheen
    const std::vector<CameraContext> contexts = {
        {"PhoneA_Daylight_22deg",     0, 21.0f, +3.0f, 0.00f, 225.0f, 22.0f,  0.04f, 0.00f, 0.96f, 3.0f},
        {"PhoneB_Warm_52degSideShad", 1, 20.5f, -6.0f, 0.06f, 185.0f, 52.0f,  0.14f, 0.00f, 1.00f, 3.5f},
        {"PhoneC_Fluor_48deg_Blur",   2, 19.5f, +7.0f, 0.16f, 345.0f, 48.0f, -0.10f, 0.00f, 1.00f, 3.5f},
        {"PhoneB_Dim_54deg_WetSheen", 1, 22.0f, -4.0f, 0.10f, 160.0f, 54.0f,  0.08f, 0.08f, 0.84f, 3.5f},
    };

    // Matched to visible 8.5 x 12.0 mm inner aperture (11.4 mm strip length strictly inside 12.0 mm lip,
    // Control at +3.5 mm -> (3.5 + 5.7)/11.4 = 0.807)
    const std::string cfg_sf =
        "{\"guide_orientation\":\"portrait\",\"calibration_mode\":\"smart_fiducial\","
        "\"strip_length_mm\":11.4,\"strip_width_mm\":5.0,\"control_guess_norm_x\":0.81,"
        "\"fiducial_rect_l_mm\":25.0,\"fiducial_rect_w_mm\":23.0,\"fiducial_square_mm\":6.0,"
        "\"local_bg_mode\":\"warrick\",\"compute_auc\":true,\"rolling_frames\":1,\"lock_required_frames\":1}";
    const std::string cfg_leg =
        "{\"guide_orientation\":\"portrait\",\"calibration_mode\":\"legacy\","
        "\"strip_length_mm\":11.4,\"strip_width_mm\":5.0,\"control_guess_norm_x\":0.81,"
        "\"local_bg_mode\":\"warrick\",\"compute_auc\":true,\"rolling_frames\":1}";

    std::ofstream csv("research/lfa_colorimetry/data/cassette_sim_dataset_results.csv");
    csv << "phantom_id,label,context,true_ratio,dx_mm,dy_mm,rot_deg,ok_sf,fids,decoded_id,id_match,"
        << "glare_warn,sf_ratio,sf_err_abs,sf_err_pct,sf_vs,sf_peak_x_mm,leg_ratio,leg_err_pct,psf_est_mm\n";
    csv << std::fixed << std::setprecision(4);

    int total_scenes = 0, id_hits = 0, sf_ok_cnt = 0;
    std::vector<double> pos_sf_pct_errs, pos_leg_pct_errs;

    for (size_t ci = 0; ci < contexts.size(); ++ci) {
        const auto& ctx = contexts[ci];
        for (size_t pi = 0; pi < phantoms.size(); ++pi) {
            const auto& ph = phantoms[pi];
            const uint32_t seed = static_cast<uint32_t>(70000 + ci * 100 + pi);
            auto img = renderCassetteScene(ph, ctx, seed);

            // Save 3 showcase PPM images showing the 3D rounded bezel + real shadows ON the LFA strip!
            if ((ci == 0 && pi == 3) || (ci == 1 && pi == 8) || (ci == 2 && pi == 5)) {
                const std::string ppm_path = "/tmp/cassette_preview_" + std::to_string(ci) + "_" + ph.id + ".ppm";
                fia::corpus::writePPM(ppm_path, img);
            }

            fia::computers::LfaComputer comp_sf, comp_leg;
            std::string err;
            comp_sf.configure(cfg_sf, err);
            comp_leg.configure(cfg_leg, err);

            auto pkt_sf = comp_sf.compute(img.view(), {1, 33.3});
            auto pkt_leg = comp_leg.compute(img.view(), {1, 33.3});

            const double true_r = static_cast<double>(ph.dG_T) / static_cast<double>(ph.dG_C);
            const size_t tpos_sf = pkt_sf.data_json.find("\"T_A\"");
            const size_t tpos_leg = pkt_leg.data_json.find("\"T_A\"");
            const double sf_r = pkt_sf.status.ok ? extractJsonNum(pkt_sf.data_json, "auc_ratio_to_control", tpos_sf) : std::nan("");
            const double sf_vs = pkt_sf.status.ok ? extractJsonNum(pkt_sf.data_json, "visual_score", tpos_sf) : std::nan("");
            const double sf_pk = pkt_sf.status.ok ? extractJsonNum(pkt_sf.data_json, "peak_x_mm", tpos_sf) : std::nan("");
            const double fids = pkt_sf.status.ok ? extractJsonNum(pkt_sf.data_json, "fiducials_found") : 0.0;
            const double psf_est = pkt_sf.status.ok ? extractJsonNum(pkt_sf.data_json, "psf_sigma_mm") : 0.0;
            const std::string dec_id = pkt_sf.status.ok ? extractJsonStr(pkt_sf.data_json, "device_id") : "";
            const bool gw = pkt_sf.status.ok && extractJsonBool(pkt_sf.data_json, "glare_warning");
            const double leg_r = pkt_leg.status.ok ? extractJsonNum(pkt_leg.data_json, "auc_ratio_to_control", tpos_leg) : std::nan("");

            const int id_ok = (dec_id == ph.id) ? 1 : 0;
            const double sf_abs = std::isfinite(sf_r) ? std::abs(sf_r - true_r) : std::nan("");
            const double sf_pct = (true_r > 0.05 && std::isfinite(sf_r)) ? (100.0 * (sf_r - true_r) / true_r) : std::nan("");
            const double leg_pct = (true_r > 0.05 && std::isfinite(leg_r)) ? (100.0 * (leg_r - true_r) / true_r) : std::nan("");

            ++total_scenes;
            if (pkt_sf.status.ok) ++sf_ok_cnt;
            id_hits += id_ok;
            if (true_r >= 0.20 && std::isfinite(sf_pct)) pos_sf_pct_errs.push_back(std::abs(sf_pct));
            if (true_r >= 0.20 && std::isfinite(leg_pct)) pos_leg_pct_errs.push_back(std::abs(leg_pct));

            csv << ph.id << ",\"" << ph.label << "\"," << ctx.name << ","
                << true_r << "," << ph.dx_mm << "," << ph.dy_mm << "," << ph.rot_deg << ","
                << (pkt_sf.status.ok ? 1 : 0) << "," << static_cast<int>(fids) << ","
                << dec_id << "," << id_ok << "," << (gw ? 1 : 0) << ","
                << sf_r << "," << sf_abs << "," << sf_pct << "," << sf_vs << "," << sf_pk << ","
                << leg_r << "," << leg_pct << "," << psf_est << "\n";
        }
    }

    auto meanOf = [](const std::vector<double>& v) {
        if (v.empty()) return 0.0;
        double s = 0.0;
        for (double x : v) s += x;
        return s / static_cast<double>(v.size());
    };
    std::printf("=== Simulated 3D Rounded-Bezel Recessed Cassette Dataset (48 Scenes: 12 Phantoms x 4 Contexts) ===\n");
    std::printf("  SmartFiducial OK          : %d / %d (%.1f%%)\n", sf_ok_cnt, total_scenes, 100.0 * sf_ok_cnt / total_scenes);
    std::printf("  Code 128C DeviceID Hit    : %d / %d (%.1f%%)\n", id_hits, total_scenes, 100.0 * id_hits / total_scenes);
    std::printf("  Mean |Rel Error| (r>=0.20): Legacy = %.2f%% (n=%zu)  vs.  SmartFiducial AUC_lin = %.2f%% (n=%zu)\n",
                meanOf(pos_leg_pct_errs), pos_leg_pct_errs.size(),
                meanOf(pos_sf_pct_errs), pos_sf_pct_errs.size());
    return 0;
}
