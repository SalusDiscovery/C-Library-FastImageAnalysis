#include "synthetic_lfa.hpp"

#include "fia/tools/filter.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

namespace fia {
namespace corpus {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline uint8_t toU8(float v) {
    v = clampf(v, 0.0f, 255.0f);
    return static_cast<uint8_t>(std::round(v));
}

// C^2 smoothstep (Ken Perlin's smootherstep: zero 1st & 2nd derivatives at endpoints)
inline float smootherstep(float t) {
    t = clampf(t, 0.0f, 1.0f);
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

// Smooth band-limited tremor (sum of incommensurate sinusoids: realistic continuous human hand jitter)
inline float smoothJitter(double t_sec, double phase_offset, float amp) {
    const double s = 0.50 * std::sin(2.0 * kPi * 1.15 * t_sec + phase_offset) +
                     0.32 * std::sin(2.0 * kPi * 2.73 * t_sec + phase_offset * 1.7) +
                     0.18 * std::sin(2.0 * kPi * 5.41 * t_sec + phase_offset * 2.9);
    return amp * static_cast<float>(s);
}

inline void sampleRGBA(const ImageU8& src, float x, float y, float out_rgb[3]) {
    const int w = src.width;
    const int h = src.height;
    const float cx = clampf(x, 0.0f, static_cast<float>(w - 1));
    const float cy = clampf(y, 0.0f, static_cast<float>(h - 1));
    const int x0 = static_cast<int>(std::floor(cx));
    const int y0 = static_cast<int>(std::floor(cy));
    const int x1 = (x0 + 1 < w) ? (x0 + 1) : (w - 1);
    const int y1 = (y0 + 1 < h) ? (y0 + 1) : (h - 1);
    const float fx = cx - static_cast<float>(x0);
    const float fy = cy - static_cast<float>(y0);

    const uint8_t* r0 = src.row(y0);
    const uint8_t* r1 = src.row(y1);
    const int ch = src.channels();
    for (int c = 0; c < 3; ++c) {
        const float p00 = static_cast<float>(r0[x0 * ch + c]);
        const float p10 = static_cast<float>(r0[x1 * ch + c]);
        const float p01 = static_cast<float>(r1[x0 * ch + c]);
        const float p11 = static_cast<float>(r1[x1 * ch + c]);
        const float top = p00 * (1.0f - fx) + p10 * fx;
        const float bot = p01 * (1.0f - fx) + p11 * fx;
        out_rgb[c] = top * (1.0f - fy) + bot * fy;
    }
}

} // namespace

const char* trajectoryPhaseToString(TrajectoryPhase p) {
    switch (p) {
        case TrajectoryPhase::Empty:           return "empty";
        case TrajectoryPhase::Entering:        return "entering";
        case TrajectoryPhase::DegradedTooFar:  return "degraded_too_far";
        case TrajectoryPhase::DegradedClipped: return "degraded_clipped";
        case TrajectoryPhase::DegradedGlare:   return "degraded_glare";
        case TrajectoryPhase::DegradedBlur:    return "degraded_blur";
        case TrajectoryPhase::JitterTracking:  return "jitter_tracking";
        case TrajectoryPhase::QuietLocked:     return "quiet_locked";
    }
    return "unknown";
}

MasterScene renderMasterLfaScene(const LfaPhantomSpec& spec) {
    MasterScene scene;
    scene.spec = spec;
    scene.rgba = ImageU8(spec.canvas_width, spec.canvas_height, PixelFormat::RGBA8, 255);

    const float cx = 0.5f * static_cast<float>(spec.canvas_width - 1);
    const float cy = 0.5f * static_cast<float>(spec.canvas_height - 1);
    const float half_len_px = 0.5f * spec.strip_length_mm * spec.px_per_mm;
    const float half_wid_px = 0.5f * spec.strip_width_mm * spec.px_per_mm;

    scene.strip_pose.valid = true;
    scene.strip_pose.cx = cx;
    scene.strip_pose.cy = cy;
    scene.strip_pose.angle_deg = 0.0f;
    scene.strip_pose.px_per_mm = spec.px_per_mm;

    for (int y = 0; y < spec.canvas_height; ++y) {
        uint8_t* row = scene.rgba.row(y);
        const float dy = static_cast<float>(y) - cy;
        const float edge_y = half_wid_px - std::abs(dy);

        for (int x = 0; x < spec.canvas_width; ++x) {
            const float dx = static_cast<float>(x) - cx;
            const float edge_x = half_len_px - std::abs(dx);

            // Soft anti-aliased strip edge (~1.5 px transition, realistic optical PSF)
            const float mask_x = clampf(0.5f + edge_x / 1.5f, 0.0f, 1.0f);
            const float mask_y = clampf(0.5f + edge_y / 1.5f, 0.0f, 1.0f);
            const float strip_mask = mask_x * mask_y;

            // Subtle longitudinal shading on nitrocellulose membrane
            const float norm_x = clampf(dx / std::max(1.0f, half_len_px), -1.0f, 1.0f);
            const float shade = spec.membrane_shading * (0.4f * norm_x - 0.3f * norm_x * norm_x);

            float rgb[3];
            for (int c = 0; c < 3; ++c) {
                const float mem_c = spec.membrane_rgb[c] + shade;
                rgb[c] = spec.background_rgb[c] * (1.0f - strip_mask) + mem_c * strip_mask;
            }

            if (strip_mask > 0.01f) {
                const float x_mm_from_ctrl = (dx / spec.px_per_mm) - spec.control_offset_from_center_mm;
                for (const auto& line : spec.lines) {
                    const float sigma_mm = std::max(0.05f, line.width_mm / 2.35482f);
                    const float d_mm = x_mm_from_ctrl - line.offset_mm;
                    const float profile = std::exp(-0.5f * (d_mm / sigma_mm) * (d_mm / sigma_mm));
                    const float drop = line.amplitude * profile * strip_mask;
                    rgb[0] -= drop * line.absorb_r;
                    rgb[1] -= drop * line.absorb_g;
                    rgb[2] -= drop * line.absorb_b;
                }
            }

            row[x * 4 + 0] = toU8(rgb[0]);
            row[x * 4 + 1] = toU8(rgb[1]);
            row[x * 4 + 2] = toU8(rgb[2]);
            row[x * 4 + 3] = 255;
        }
    }

    return scene;
}

VideoTrajectory generateTrajectory(TrajectoryKind kind,
                                   const MasterScene& master,
                                   double fps) {
    VideoTrajectory traj;
    traj.fps = fps;
    const double dt_ms = 1000.0 / fps;
    const float w = static_cast<float>(master.rgba.width);
    const float h = static_cast<float>(master.rgba.height);

    auto makeBaseFrame = [&](int i) {
        TrajectoryFrameSpec f;
        f.frame_index = static_cast<uint64_t>(i);
        f.timestamp_ms = i * dt_ms;
        f.read_noise_sigma = 3.5f;
        f.shot_noise_gain = 0.15f;
        return f;
    };

    auto finalizePose = [&](TrajectoryFrameSpec& f) {
        f.ground_truth_pose.valid = (f.expected_phase != TrajectoryPhase::Empty);
        f.ground_truth_pose.cx = master.strip_pose.cx + f.tx_px;
        f.ground_truth_pose.cy = master.strip_pose.cy + f.ty_px;
        f.ground_truth_pose.angle_deg = f.angle_deg;
        f.ground_truth_pose.px_per_mm = master.strip_pose.px_per_mm * f.scale;
    };

    if (kind == TrajectoryKind::SlideInAndLock) {
        traj.name = "slide_in_and_lock";
        const int total = 75;
        traj.frames.reserve(total);
        for (int i = 0; i < total; ++i) {
            auto f = makeBaseFrame(i);
            const double t = i / fps;
            if (i < 10) {
                // Empty frame: strip far off-screen to the left
                f.tx_px = -w * 1.1f;
                f.ty_px = 20.0f;
                f.angle_deg = -8.0f;
                f.expected_phase = TrajectoryPhase::Empty;
            } else if (i < 35) {
                // Smooth C^2 eased slide-in arc
                const float u = smootherstep(static_cast<float>(i - 10) / 24.0f);
                f.tx_px = -w * 0.95f * (1.0f - u) + smoothJitter(t, 0.4, 2.0f);
                f.ty_px = 30.0f * (1.0f - u) + smoothJitter(t, 1.9, 1.5f);
                f.angle_deg = -8.0f * (1.0f - u) + 3.5f * u + smoothJitter(t, 2.7, 0.8f);
                f.scale = 0.92f + 0.08f * u;
                f.expected_phase = TrajectoryPhase::Entering;
            } else if (i < 55) {
                // Hand settling with decaying micro-jitter
                const float decay = 1.0f - smootherstep(static_cast<float>(i - 35) / 19.0f);
                f.tx_px = smoothJitter(t, 0.4, 3.5f * decay);
                f.ty_px = smoothJitter(t, 1.9, 2.5f * decay);
                f.angle_deg = 3.5f + smoothJitter(t, 2.7, 1.2f * decay);
                f.scale = 1.0f + 0.015f * decay;
                f.expected_phase = TrajectoryPhase::JitterTracking;
            } else {
                // Quiet dwell (tiny sub-pixel thermal/desk stability + fresh CMOS noise)
                f.tx_px = smoothJitter(t, 0.4, 0.15f);
                f.ty_px = smoothJitter(t, 1.9, 0.15f);
                f.angle_deg = 3.5f + smoothJitter(t, 2.7, 0.05f);
                f.scale = 1.0f;
                f.expected_phase = TrajectoryPhase::QuietLocked;
            }
            finalizePose(f);
            traj.frames.push_back(f);
        }
    } else if (kind == TrajectoryKind::QuietStationaryNoise) {
        traj.name = "quiet_stationary_noise";
        const int total = 30;
        traj.frames.reserve(total);
        for (int i = 0; i < total; ++i) {
            auto f = makeBaseFrame(i);
            f.tx_px = 0.0f;
            f.ty_px = 0.0f;
            f.angle_deg = 0.0f;
            f.scale = 1.0f;
            f.read_noise_sigma = 6.0f; // Elevated sensor noise to clearly measure sqrt(N) averaging gain
            f.shot_noise_gain = 0.25f;
            f.expected_phase = TrajectoryPhase::QuietLocked;
            finalizePose(f);
            traj.frames.push_back(f);
        }
    } else if (kind == TrajectoryKind::FreeHandJitterHold) {
        traj.name = "free_hand_jitter_hold";
        const int total = 30;
        traj.frames.reserve(total);
        for (int i = 0; i < total; ++i) {
            auto f = makeBaseFrame(i);
            const double t = i / fps;
            const float u = static_cast<float>(i) / static_cast<float>(total - 1);
            // Smooth continuous handheld drift + realistic multi-pixel tremor + small roll & scale breathing
            f.tx_px = 14.0f * std::sin(kPi * u) + smoothJitter(t, 0.3, 6.0f);
            f.ty_px = -8.0f * std::cos(kPi * u) + smoothJitter(t, 1.8, 4.5f);
            f.angle_deg = -4.0f + 5.0f * u + smoothJitter(t, 3.1, 2.2f);
            f.scale = 1.0f + 0.03f * std::sin(2.0f * kPi * u);
            f.light_grad_x = 18.0f * std::sin(kPi * u);
            f.read_noise_sigma = 6.0f;
            f.shot_noise_gain = 0.25f;
            f.expected_phase = TrajectoryPhase::JitterTracking;
            finalizePose(f);
            traj.frames.push_back(f);
        }
    } else if (kind == TrajectoryKind::ZoomAndTiltArc) {
        traj.name = "zoom_and_tilt_arc";
        const int total = 80;
        traj.frames.reserve(total);
        for (int i = 0; i < total; ++i) {
            auto f = makeBaseFrame(i);
            const double t = i / fps;
            if (i < 15) {
                // Too far away (scale 0.38 -> 0.45), holding steady at -25 deg for C^1 continuity into next phase
                const float u = smootherstep(static_cast<float>(i) / 14.0f);
                f.scale = 0.38f + 0.07f * u;
                f.angle_deg = -25.0f;
                f.expected_phase = TrajectoryPhase::DegradedTooFar;
            } else if (i < 50) {
                // Smooth zoom into sweet spot + continuous -25 -> +25 deg tilt arc
                const float u = smootherstep(static_cast<float>(i - 15) / 34.0f);
                f.scale = 0.45f + 0.75f * u; // 0.45 -> 1.20
                f.angle_deg = -25.0f + 50.0f * u + smoothJitter(t, 0.9, 0.5f);
                f.tx_px = smoothJitter(t, 0.2, 3.0f);
                f.ty_px = smoothJitter(t, 1.4, 2.5f);
                f.expected_phase = (f.scale < 0.55f) ? TrajectoryPhase::DegradedTooFar : TrajectoryPhase::JitterTracking;
            } else if (i < 65) {
                // Zoom in too close so strip ends clip past canvas edges
                const float u = smootherstep(static_cast<float>(i - 50) / 14.0f);
                f.scale = 1.20f + 0.85f * u; // 1.20 -> 2.05
                f.angle_deg = 25.0f * (1.0f - 0.5f * u);
                f.expected_phase = TrajectoryPhase::DegradedClipped;
            } else {
                // Smooth pull back to nominal quiet lock
                const float u = smootherstep(static_cast<float>(i - 65) / 14.0f);
                f.scale = 2.05f - 1.05f * u;
                f.angle_deg = 12.5f * (1.0f - u);
                f.expected_phase = (u > 0.75f) ? TrajectoryPhase::QuietLocked : TrajectoryPhase::JitterTracking;
            }
            finalizePose(f);
            traj.frames.push_back(f);
        }
    } else if (kind == TrajectoryKind::LightingAndGlareArc) {
        traj.name = "lighting_and_glare_arc";
        const int total = 60;
        traj.frames.reserve(total);
        for (int i = 0; i < total; ++i) {
            auto f = makeBaseFrame(i);
            const float u = static_cast<float>(i) / static_cast<float>(total - 1);
            f.angle_deg = -3.0f;
            // Smooth directional shadow gradient rotating across strip
            f.light_grad_x = 45.0f * std::sin(2.0f * kPi * u);
            f.light_grad_y = 25.0f * std::cos(2.0f * kPi * u);
            f.exposure = 0.85f + 0.20f * std::sin(kPi * u);

            if (i >= 20 && i < 42) {
                // Moving specular LED glare spot sweeps across membrane
                const float gu = static_cast<float>(i - 20) / 21.0f;
                f.glare_strength = 180.0f * std::sin(kPi * gu);
                f.glare_cx = w * (0.30f + 0.40f * gu);
                f.glare_cy = h * 0.50f;
                f.glare_radius_px = 55.0f;
                f.expected_phase = (f.glare_strength > 75.0f) ? TrajectoryPhase::DegradedGlare : TrajectoryPhase::QuietLocked;
            } else {
                f.expected_phase = TrajectoryPhase::QuietLocked;
            }
            finalizePose(f);
            traj.frames.push_back(f);
        }
    } else { // FocusShakeBurst
        traj.name = "focus_shake_burst";
        const int total = 50;
        traj.frames.reserve(total);
        for (int i = 0; i < total; ++i) {
            auto f = makeBaseFrame(i);
            const double t = i / fps;
            if (i >= 18 && i < 28) {
                const float bu = static_cast<float>(i - 18) / 9.0f;
                const float env = std::sin(kPi * bu);
                f.blur_sigma = 5.5f * env;
                f.tx_px = smoothJitter(t, 0.5, 10.0f * env);
                f.ty_px = smoothJitter(t, 2.1, 8.0f * env);
                f.expected_phase = (f.blur_sigma > 2.0f) ? TrajectoryPhase::DegradedBlur : TrajectoryPhase::JitterTracking;
            } else {
                f.tx_px = smoothJitter(t, 0.5, 0.2f);
                f.ty_px = smoothJitter(t, 2.1, 0.2f);
                f.expected_phase = TrajectoryPhase::QuietLocked;
            }
            finalizePose(f);
            traj.frames.push_back(f);
        }
    }

    return traj;
}

ImageU8 renderTrajectoryFrame(const MasterScene& master,
                              const TrajectoryFrameSpec& tf,
                              uint32_t base_seed) {
    const int w = master.rgba.width;
    const int h = master.rgba.height;
    const float mcx = master.strip_pose.cx;
    const float mcy = master.strip_pose.cy;
    const float dcx = mcx + tf.tx_px;
    const float dcy = mcy + tf.ty_px;

    const float rad = tf.angle_deg * kDegToRad;
    const float ca = std::cos(rad);
    const float sa = std::sin(rad);
    const float inv_scale = tf.scale > 1e-4f ? (1.0f / tf.scale) : 1.0f;

    ImageF32 ch_r(w, h), ch_g(w, h), ch_b(w, h);
    const float inv_w = w > 1 ? (1.0f / static_cast<float>(w - 1)) : 0.0f;
    const float inv_h = h > 1 ? (1.0f / static_cast<float>(h - 1)) : 0.0f;
    const float glare_r2 = std::max(1.0f, tf.glare_radius_px * tf.glare_radius_px);

    // 1. Non-compounding inverse rigid+scale warp directly from master.rgba + lighting + glare
    for (int y = 0; y < h; ++y) {
        const float ny = static_cast<float>(y) * inv_h - 0.5f;
        const float ry = static_cast<float>(y) - dcy;
        float* rr = ch_r.row(y);
        float* rg = ch_g.row(y);
        float* rb = ch_b.row(y);

        for (int x = 0; x < w; ++x) {
            const float nx = static_cast<float>(x) * inv_w - 0.5f;
            const float rx = static_cast<float>(x) - dcx;

            // Inverse transform: destination (x,y) -> master source (sx, sy)
            const float sx = mcx + (rx * ca + ry * sa) * inv_scale;
            const float sy = mcy + (-rx * sa + ry * ca) * inv_scale;

            float rgb[3];
            sampleRGBA(master.rgba, sx, sy, rgb);

            const float light_add = tf.light_grad_x * nx + tf.light_grad_y * ny;
            float glare_add = 0.0f;
            if (tf.glare_strength > 0.1f) {
                const float gx = static_cast<float>(x) - tf.glare_cx;
                const float gy = static_cast<float>(y) - tf.glare_cy;
                glare_add = tf.glare_strength * std::exp(-0.5f * (gx * gx + gy * gy) / glare_r2);
            }

            rr[x] = clampf(rgb[0] * tf.exposure + light_add + glare_add, 0.0f, 255.0f);
            rg[x] = clampf(rgb[1] * tf.exposure + light_add + glare_add, 0.0f, 255.0f);
            rb[x] = clampf(rgb[2] * tf.exposure + light_add + glare_add, 0.0f, 255.0f);
        }
    }

    // 2. Optional defocus / hand-shake blur
    if (tf.blur_sigma > 0.25f) {
        ch_r = tools::fastGaussianBlur2D(ch_r, tf.blur_sigma, tf.blur_sigma);
        ch_g = tools::fastGaussianBlur2D(ch_g, tf.blur_sigma, tf.blur_sigma);
        ch_b = tools::fastGaussianBlur2D(ch_b, tf.blur_sigma, tf.blur_sigma);
    }

    // 3. Independent per-frame CMOS read + shot noise
    ImageU8 out(w, h, PixelFormat::RGBA8, 255);
    std::mt19937 rng(base_seed + static_cast<uint32_t>(tf.frame_index * 7919u + 17u));
    std::normal_distribution<float> norm(0.0f, 1.0f);
    const bool add_noise = (tf.read_noise_sigma > 0.0f || tf.shot_noise_gain > 0.0f);

    for (int y = 0; y < h; ++y) {
        const float* rr = ch_r.row(y);
        const float* rg = ch_g.row(y);
        const float* rb = ch_b.row(y);
        uint8_t* dst = out.row(y);

        for (int x = 0; x < w; ++x) {
            float r = rr[x], g = rg[x], b = rb[x];
            if (add_noise) {
                const float sig_r = std::sqrt(tf.read_noise_sigma * tf.read_noise_sigma + tf.shot_noise_gain * r);
                const float sig_g = std::sqrt(tf.read_noise_sigma * tf.read_noise_sigma + tf.shot_noise_gain * g);
                const float sig_b = std::sqrt(tf.read_noise_sigma * tf.read_noise_sigma + tf.shot_noise_gain * b);
                r += norm(rng) * sig_r;
                g += norm(rng) * sig_g;
                b += norm(rng) * sig_b;
            }
            dst[x * 4 + 0] = toU8(r);
            dst[x * 4 + 1] = toU8(g);
            dst[x * 4 + 2] = toU8(b);
            dst[x * 4 + 3] = 255;
        }
    }

    return out;
}

bool writePPM(const std::string& path, const ImageU8& img) {
    if (img.empty()) return false;
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", img.width, img.height);
    const int ch = img.channels();
    std::vector<uint8_t> row_rgb(static_cast<size_t>(img.width) * 3);
    for (int y = 0; y < img.height; ++y) {
        const uint8_t* src = img.row(y);
        for (int x = 0; x < img.width; ++x) {
            if (ch == 1) {
                row_rgb[x * 3 + 0] = src[x];
                row_rgb[x * 3 + 1] = src[x];
                row_rgb[x * 3 + 2] = src[x];
            } else {
                row_rgb[x * 3 + 0] = src[x * ch + 0];
                row_rgb[x * 3 + 1] = src[x * ch + 1];
                row_rgb[x * 3 + 2] = src[x * ch + 2];
            }
        }
        std::fwrite(row_rgb.data(), 1, row_rgb.size(), f);
    }
    std::fclose(f);
    return true;
}

} // namespace corpus
} // namespace fia
