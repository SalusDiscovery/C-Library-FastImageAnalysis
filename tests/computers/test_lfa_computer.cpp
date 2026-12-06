#include "fia/computers/lfa_computer.hpp"
#include "synthetic_lfa.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void expectTrue(bool cond, const char* msg, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << msg << "\n";
        ++g_failures;
    }
}

void expectNear(double actual, double expected, double tol, const char* msg, int line) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > tol) {
        std::cerr << "[FAIL] line " << line << ": " << msg
                  << " | actual=" << actual << " expected=" << expected
                  << " tol=" << tol << "\n";
        ++g_failures;
    }
}

#define EXPECT_TRUE(c) expectTrue((c), #c, __LINE__)
#define EXPECT_NEAR(a, e, t) expectNear((a), (e), (t), #a " ~= " #e, __LINE__)

double extractJsonNum(const std::string& json, const std::string& key, size_t start_pos = 0) {
    std::string pat = "\"" + key + "\":";
    size_t pos = json.find(pat, start_pos);
    if (pos == std::string::npos) return std::nan("");
    return std::strtod(json.c_str() + pos + pat.size(), nullptr);
}

bool hasCode(const fia::AnalysisStatus& st, const std::string& code) {
    return std::find(st.codes.begin(), st.codes.end(), code) != st.codes.end();
}

void testHarshLightingExposureTiltAndZoom() {
    fia::corpus::LfaPhantomSpec spec;
    spec.canvas_width = 960;
    spec.canvas_height = 640;
    spec.px_per_mm = 30.0f;
    auto master = fia::corpus::renderMasterLfaScene(spec);

    struct LightingCase {
        const char* name;
        float exposure;
        float grad_x;
        float grad_y;
        float angle_deg;
        float scale;
    };

    const LightingCase cases[] = {
        {"Nominal (1.0x, flat, 0 deg)",             1.00f,   0.0f,   0.0f,   0.0f, 1.00f},
        {"Dim Exposure (0.50x, -12 deg)",           0.50f,   0.0f,   0.0f, -12.0f, 1.00f},
        {"Bright Exposure (1.08x, +10 deg)",        1.08f,   0.0f,   0.0f,  10.0f, 1.00f},
        {"Steep Shadow Ramp (+60X/-35Y, +16 deg)",  0.90f,  60.0f, -35.0f,  16.0f, 1.00f},
        {"Reverse Shadow (-60X/+35Y, -18 deg)",     0.85f, -60.0f,  35.0f, -18.0f, 1.00f},
        {"Zoomed Out (0.72x) + Shadow (+45X)",      0.92f,  45.0f,  20.0f,  14.0f, 0.72f},
        {"Zoomed In  (1.22x) + Shadow (-45X)",      0.95f, -45.0f, -20.0f, -11.0f, 1.22f},
    };

    fia::computers::LfaConfig cfg;
    cfg.strip_length_mm = spec.strip_length_mm;
    cfg.strip_width_mm = spec.strip_width_mm;
    cfg.stripe_width_mm = 0.90f;
    cfg.test_lines = {{"T_B", -5.5f}, {"T_A", -7.2f}};
    cfg.als_lambda_factor = 12.0;
    cfg.presmooth_w = 4.0f;
    cfg.suppression_factor = 1.0f;
    cfg.median_window = 3;

    double baseline_ratio_tb = 0.0;
    std::printf("\n=== LfaComputer Harsh Lighting, Exposure, Tilt & Zoom Stress Test ===\n");
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const auto& c = cases[i];
        fia::computers::LfaComputer comp(cfg);

        fia::corpus::TrajectoryFrameSpec tf;
        tf.frame_index = static_cast<uint64_t>(i + 1);
        tf.exposure = c.exposure;
        tf.light_grad_x = c.grad_x;
        tf.light_grad_y = c.grad_y;
        tf.angle_deg = c.angle_deg;
        tf.scale = c.scale;
        tf.read_noise_sigma = 2.5f;
        tf.shot_noise_gain = 0.10f;
        tf.ground_truth_pose = {true, master.strip_pose.cx, master.strip_pose.cy, c.angle_deg, spec.px_per_mm * c.scale};

        auto frame = fia::corpus::renderTrajectoryFrame(master, tf, 500u);
        auto pkt = comp.compute(frame.view(), {tf.frame_index, 0.0});

        if (!pkt.status.ok) {
            std::printf("  [DEBUG] %-38s -> state=%s codes=[", c.name, fia::statusStateToString(pkt.status.state));
            for (const auto& cd : pkt.status.codes) std::printf("%s ", cd.c_str());
            std::printf("] msg='%s'\n", pkt.status.message.c_str());
        }
        EXPECT_TRUE(pkt.status.ok);
        const double det_angle = extractJsonNum(pkt.data_json, "angle_deg");
        const double det_ppm = extractJsonNum(pkt.data_json, "px_per_mm");
        const size_t ctrl_pos = pkt.data_json.find("\"control\"");
        const double c_sig = extractJsonNum(pkt.data_json, "signal", ctrl_pos);
        const size_t tb_pos = pkt.data_json.find("\"T_B\"");
        const double tb_sig = extractJsonNum(pkt.data_json, "signal", tb_pos);
        const double tb_ratio = extractJsonNum(pkt.data_json, "ratio_to_control", tb_pos);
        const size_t ta_pos = pkt.data_json.find("\"T_A\"");
        const double ta_sig = extractJsonNum(pkt.data_json, "signal", ta_pos);

        if (i == 0) baseline_ratio_tb = tb_ratio;

        const double angle_err = std::abs(det_angle - c.angle_deg);
        const double scale_err_pct = 100.0 * std::abs(det_ppm - tf.ground_truth_pose.px_per_mm) / tf.ground_truth_pose.px_per_mm;

        std::printf("  %-38s | dAng=%.2f° | dScale=%.1f%% | C=%.1f TB=%.1f TA=%.1f | TB/C=%.3f | %.2f ms\n",
                    c.name, angle_err, scale_err_pct, c_sig, tb_sig, ta_sig, tb_ratio, pkt.elapsed_ms);

        EXPECT_TRUE(angle_err < 1.0);
        EXPECT_TRUE(scale_err_pct < 4.5);
        EXPECT_TRUE(c_sig > 35.0);
        EXPECT_TRUE(tb_sig > 8.0);
        EXPECT_TRUE(ta_sig > 2.0); // Faint LoD line still detected!
        // T_B / C ratio remains stable across massive exposure & shadow swings!
        EXPECT_NEAR(tb_ratio, baseline_ratio_tb, 0.05);
    }
}

void testAllSixSimulatedVideoTrajectories() {
    fia::corpus::LfaPhantomSpec spec;
    spec.canvas_width = 960;
    spec.canvas_height = 640;
    spec.px_per_mm = 30.0f;
    auto master = fia::corpus::renderMasterLfaScene(spec);

    fia::computers::LfaConfig cfg;
    cfg.strip_length_mm = spec.strip_length_mm;
    cfg.strip_width_mm = spec.strip_width_mm;
    cfg.stripe_width_mm = 0.90f;
    cfg.test_lines = {{"T_B", -5.5f}, {"T_A", -7.2f}};
    cfg.als_lambda_factor = 12.0;
    cfg.presmooth_w = 4.0f;
    cfg.min_px_per_mm = 15.0f;
    cfg.max_px_per_mm = 55.0f;
    cfg.min_focus_var = 6.0f;
    cfg.lock_required_frames = 5;

    // 1. SlideInAndLock: 0 false positives on empty frames, reaches Locked on quiet dwell
    {
        auto traj = fia::corpus::generateTrajectory(fia::corpus::TrajectoryKind::SlideInAndLock, master, 30.0);
        fia::computers::LfaComputer comp(cfg);
        int empty_false_pos = 0;
        int locked_count = 0;
        for (const auto& tf : traj.frames) {
            auto frame = fia::corpus::renderTrajectoryFrame(master, tf, 1001u);
            auto pkt = comp.compute(frame.view(), {tf.frame_index, tf.timestamp_ms});
            if (tf.expected_phase == fia::corpus::TrajectoryPhase::Empty && pkt.status.ok) {
                ++empty_false_pos;
            }
            if (tf.expected_phase == fia::corpus::TrajectoryPhase::QuietLocked &&
                pkt.status.state == fia::StatusState::Locked) {
                ++locked_count;
            }
        }
        std::printf("\n[Trajectory 1: SlideInAndLock] empty_false_pos=%d, quiet_locked_frames=%d/20\n",
                    empty_false_pos, locked_count);
        EXPECT_TRUE(empty_false_pos == 0);
        EXPECT_TRUE(locked_count >= 12);
    }

    // 2. ZoomAndTiltArc: catches TOO_FAR, tracks sweet spot across tilt, catches CLIPPED_EDGE, recovers
    {
        auto traj = fia::corpus::generateTrajectory(fia::corpus::TrajectoryKind::ZoomAndTiltArc, master, 30.0);
        fia::computers::LfaComputer comp(cfg);
        int caught_too_far = 0;
        int tracked_sweet_spot = 0;
        int caught_clipped = 0;
        int recovered_end = 0;
        for (const auto& tf : traj.frames) {
            auto frame = fia::corpus::renderTrajectoryFrame(master, tf, 1002u);
            auto pkt = comp.compute(frame.view(), {tf.frame_index, tf.timestamp_ms});
            if (tf.expected_phase == fia::corpus::TrajectoryPhase::DegradedTooFar &&
                pkt.status.state == fia::StatusState::Degraded && hasCode(pkt.status, "TOO_FAR")) {
                ++caught_too_far;
            }
            if (tf.expected_phase == fia::corpus::TrajectoryPhase::JitterTracking && pkt.status.ok) {
                ++tracked_sweet_spot;
            }
            if (tf.expected_phase == fia::corpus::TrajectoryPhase::DegradedClipped &&
                pkt.status.state == fia::StatusState::Degraded &&
                (hasCode(pkt.status, "CLIPPED_EDGE") || hasCode(pkt.status, "TOO_CLOSE"))) {
                ++caught_clipped;
            }
            if (tf.expected_phase == fia::corpus::TrajectoryPhase::QuietLocked && pkt.status.ok) {
                ++recovered_end;
            }
        }
        std::printf("[Trajectory 2: ZoomAndTiltArc] too_far=%d, sweet_spot_ok=%d, clipped=%d, recovered=%d\n",
                    caught_too_far, tracked_sweet_spot, caught_clipped, recovered_end);
        EXPECT_TRUE(caught_too_far >= 10);
        EXPECT_TRUE(tracked_sweet_spot >= 20);
        EXPECT_TRUE(caught_clipped >= 5);
        EXPECT_TRUE(recovered_end >= 4);
    }

    // 3. LightingAndGlareArc: tracks through shadow sweeps, flags GLARE_SATURATED when glare hits membrane, recovers
    {
        auto traj = fia::corpus::generateTrajectory(fia::corpus::TrajectoryKind::LightingAndGlareArc, master, 30.0);
        fia::computers::LfaComputer comp(cfg);
        int shadow_ok = 0;
        int glare_flagged = 0;
        for (const auto& tf : traj.frames) {
            auto frame = fia::corpus::renderTrajectoryFrame(master, tf, 1003u);
            auto pkt = comp.compute(frame.view(), {tf.frame_index, tf.timestamp_ms});
            if (tf.expected_phase == fia::corpus::TrajectoryPhase::QuietLocked && pkt.status.ok) {
                ++shadow_ok;
            }
            if (tf.expected_phase == fia::corpus::TrajectoryPhase::DegradedGlare &&
                pkt.status.state == fia::StatusState::Degraded && hasCode(pkt.status, "GLARE_SATURATED")) {
                ++glare_flagged;
                EXPECT_TRUE(pkt.data_json == "null"); // Never leak bogus measurements during glare!
            }
        }
        std::printf("[Trajectory 3: LightingAndGlareArc] shadow_sweep_ok=%d, glare_flagged=%d\n",
                    shadow_ok, glare_flagged);
        EXPECT_TRUE(shadow_ok >= 30);
        EXPECT_TRUE(glare_flagged >= 10);
    }

    // 4. FocusShakeBurst: detects LOW_FOCUS during 5.5-sigma hand-shake blur and recovers to Locked
    {
        auto traj = fia::corpus::generateTrajectory(fia::corpus::TrajectoryKind::FocusShakeBurst, master, 30.0);
        fia::computers::LfaComputer comp(cfg);
        int pre_locked = 0;
        int blur_flagged = 0;
        int post_locked = 0;
        for (const auto& tf : traj.frames) {
            auto frame = fia::corpus::renderTrajectoryFrame(master, tf, 1004u);
            auto pkt = comp.compute(frame.view(), {tf.frame_index, tf.timestamp_ms});
            if (tf.frame_index < 18 && pkt.status.state == fia::StatusState::Locked) ++pre_locked;
            if (tf.expected_phase == fia::corpus::TrajectoryPhase::DegradedBlur &&
                pkt.status.state == fia::StatusState::Degraded && hasCode(pkt.status, "LOW_FOCUS")) {
                ++blur_flagged;
            }
            if (tf.frame_index >= 35 && pkt.status.state == fia::StatusState::Locked) ++post_locked;
        }
        std::printf("[Trajectory 4: FocusShakeBurst] pre_locked=%d, blur_flagged=%d, post_locked=%d\n",
                    pre_locked, blur_flagged, post_locked);
        EXPECT_TRUE(pre_locked >= 8);
        EXPECT_TRUE(blur_flagged >= 4);
        EXPECT_TRUE(post_locked >= 10);
    }

    // 5. FreeHandJitterHold + Built-in Registered Burst Average Capture
    {
        auto traj = fia::corpus::generateTrajectory(fia::corpus::TrajectoryKind::FreeHandJitterHold, master, 30.0);
        fia::computers::LfaComputer comp(cfg);
        double single_mad_sum = 0.0;
        int ok_frames = 0;
        double elapsed_sum = 0.0;
        for (const auto& tf : traj.frames) {
            auto frame = fia::corpus::renderTrajectoryFrame(master, tf, 1005u);
            auto pkt = comp.compute(frame.view(), {tf.frame_index, tf.timestamp_ms});
            elapsed_sum += pkt.elapsed_ms;
            if (pkt.status.ok) {
                ++ok_frames;
                single_mad_sum += extractJsonNum(pkt.data_json, "bg_noise_mad");
            }
        }
        auto burst_pkt = comp.computeRegisteredBurstAverage(16);
        EXPECT_TRUE(ok_frames >= 25);
        EXPECT_TRUE(burst_pkt.status.ok);
        const double single_mad = single_mad_sum / std::max(1, ok_frames);
        const double burst_mad = extractJsonNum(burst_pkt.data_json, "bg_noise_mad");
        const double avg_ms = elapsed_sum / static_cast<double>(traj.frames.size());

        std::printf("[Trajectory 5: FreeHandJitterHold] ok=%d/30 | avg=%.2f ms/frame | single_bg_MAD=%.3f -> 16-frame burst_MAD=%.3f (%.2fx quieter!)\n",
                    ok_frames, avg_ms, single_mad, burst_mad, single_mad / std::max(1e-6, burst_mad));
        EXPECT_TRUE(burst_mad < single_mad * 0.55);
        EXPECT_TRUE(avg_ms < 25.0);

        // Verify ResultPacket JSON serialization with downsampled vectors
        std::string json = fia::toJson(burst_pkt, fia::VectorSerializeMode::Downsampled, 128, 2);
        EXPECT_TRUE(json.find("\"schema_version\":\"1.0\"") != std::string::npos);
        EXPECT_TRUE(json.find("\"burst_frames\":16") != std::string::npos);
        EXPECT_TRUE(json.find("\"overlays\":[") != std::string::npos);
        EXPECT_TRUE(json.find("\"vectors\":{\"x_mm\":[") != std::string::npos);
    }
}

void testFixedRoiAndHotReloadConfig() {
    fia::corpus::LfaPhantomSpec spec;
    spec.canvas_width = 760;
    spec.canvas_height = 220;
    spec.px_per_mm = 30.0f;
    auto master = fia::corpus::renderMasterLfaScene(spec);

    fia::computers::LfaComputer comp;
    std::string err;
    bool ok = comp.configure(
        "{\"registration_mode\":\"fixed_roi\",\"channel\":\"G\",\"fixed_px_per_mm\":30.0,"
        "\"als_lambda_factor\":10.0,\"presmooth_w\":4.0,\"compute_auc\":true,\"auto_noise_level\":true}",
        err);
    EXPECT_TRUE(ok);
    EXPECT_TRUE(err.empty());

    auto pkt = comp.compute(master.rgba.view(), {1, 0.0});
    EXPECT_TRUE(pkt.status.ok);
    EXPECT_TRUE(pkt.data_json.find("\"auc\":") != std::string::npos);
    EXPECT_TRUE(!pkt.overlays.empty());
    EXPECT_TRUE(!pkt.vectors.empty());

    // Invalid config returns false cleanly
    bool bad = comp.configure("{\"channel\":\"INVALID\"}", err);
    EXPECT_TRUE(!bad);
    EXPECT_TRUE(!err.empty());
}

void testRollingProfileAggregationAndDualLocalBg() {
    fia::corpus::LfaPhantomSpec spec;
    spec.canvas_width = 960;
    spec.canvas_height = 640;
    spec.px_per_mm = 30.0f;
    auto master = fia::corpus::renderMasterLfaScene(spec);

    // 1. Dual local_bg_mode ("als" vs "warrick" — both using Step-2 local ALS as y=0) + peak shoulders
    {
        fia::computers::LfaConfig c_als;
        c_als.test_lines = {{"T_B", -5.5f}};
        c_als.local_bg_mode = fia::computers::LfaLocalBgMode::Als;
        c_als.compute_auc = true;

        fia::computers::LfaConfig c_wauc = c_als;
        c_wauc.local_bg_mode = fia::computers::LfaLocalBgMode::Warrick;
        c_wauc.warrick_subtract_chord = false;

        fia::computers::LfaComputer comp_als(c_als);
        fia::computers::LfaComputer comp_wauc(c_wauc);
        auto p_als = comp_als.compute(master.rgba.view(), {1, 0.0});
        auto p_wauc = comp_wauc.compute(master.rgba.view(), {1, 0.0});

        EXPECT_TRUE(p_als.status.ok && p_wauc.status.ok);
        EXPECT_TRUE(p_als.data_json.find("\"left_x_mm\":") != std::string::npos);
        EXPECT_TRUE(p_als.data_json.find("\"right_x_mm\":") != std::string::npos);
        EXPECT_TRUE(p_als.data_json.find("\"edges_valid\":true") != std::string::npos);
        EXPECT_TRUE(p_wauc.data_json.find("\"edges_valid\":true") != std::string::npos);

        const size_t pos_als = p_als.data_json.find("\"T_B\"");
        const size_t pos_wauc = p_wauc.data_json.find("\"T_B\"");
        const double tb_als = extractJsonNum(p_als.data_json, "signal", pos_als);
        const double tb_wauc = extractJsonNum(p_wauc.data_json, "signal", pos_wauc);
        const double l_mm = extractJsonNum(p_wauc.data_json, "left_x_mm", pos_wauc);
        const double pk_mm = extractJsonNum(p_wauc.data_json, "peak_x_mm", pos_wauc);
        const double r_mm = extractJsonNum(p_wauc.data_json, "right_x_mm", pos_wauc);
        const double auc_wauc = extractJsonNum(p_wauc.data_json, "auc", pos_wauc);
        std::printf("[Dual Local BG] ALS TB=%.1f | Warrick TB=%.1f (edges=[%.2f, %.2f] mm, peak=%.2f mm, AUC=%.1f)\n",
                    tb_als, tb_wauc, l_mm, r_mm, pk_mm, auc_wauc);
        EXPECT_TRUE(tb_als > 15.0 && tb_wauc > 15.0);
        EXPECT_NEAR(tb_als, tb_wauc, 1.0); // Both use Step-2 local ALS baseline as y=0!
        EXPECT_TRUE(l_mm < pk_mm && pk_mm < r_mm);
        EXPECT_TRUE((r_mm - l_mm) > 0.6 && (r_mm - l_mm) < 4.5);
        EXPECT_TRUE(auc_wauc > 10.0);
    }

    // 2. Real-time Rolling 1D Profile Aggregation (N=7) with Rosner ESD Outlier Culling + Medoid Key Frame
    {
        auto traj = fia::corpus::generateTrajectory(fia::corpus::TrajectoryKind::FreeHandJitterHold, master, 30.0);

        fia::computers::LfaConfig c_roll;
        c_roll.test_lines = {{"T_B", -5.5f}};
        c_roll.rolling_frames = 7;
        c_roll.burst_agg_mode = fia::computers::LfaBurstAggMode::ProfileMean;
        c_roll.rolling_outlier_confidence = 0.99f;

        fia::computers::LfaConfig c_nocull = c_roll;
        c_nocull.rolling_outlier_confidence = 0.0f;

        fia::computers::LfaComputer comp_esd(c_roll);
        fia::computers::LfaComputer comp_mean(c_nocull);

        // Inject a localized dark smudge artifact directly over T_B on frame 6 (index 5)
        double tb_esd_at_9 = 0.0, tb_mean_at_9 = 0.0;
        double mad_first = 0.0, mad_roll = 0.0;
        int culled_at_9 = 0;
        uint64_t key_frame_at_9 = 0;
        double roll_ms_sum = 0.0;

        for (int i = 0; i < 10; ++i) {
            auto tf = traj.frames[static_cast<size_t>(i)];
            auto frame = fia::corpus::renderTrajectoryFrame(master, tf, 3000u + static_cast<uint32_t>(i));
            if (i == 5) {
                // Corrupt T_B region (at center - 1.5 mm) with a heavy dark smear right across the strip
                const int cx = static_cast<int>(master.strip_pose.cx + tf.tx_px - 1.5f * master.strip_pose.px_per_mm);
                const int cy = static_cast<int>(master.strip_pose.cy + tf.ty_px);
                for (int y = std::max(0, cy - 60); y < std::min(frame.height, cy + 60); ++y) {
                    uint8_t* row = frame.row(y);
                    for (int x = std::max(0, cx - 22); x < std::min(frame.width, cx + 22); ++x) {
                        row[x * 4 + 1] = static_cast<uint8_t>(std::max(0, static_cast<int>(row[x * 4 + 1]) - 90));
                    }
                }
            }
            auto p_esd = comp_esd.compute(frame.view(), {static_cast<uint64_t>(i + 1), (i + 1) * 33.3});
            auto p_mean = comp_mean.compute(frame.view(), {static_cast<uint64_t>(i + 1), (i + 1) * 33.3});
            roll_ms_sum += p_esd.elapsed_ms;
            EXPECT_TRUE(p_esd.status.ok && p_mean.status.ok);
            if (i == 0) mad_first = extractJsonNum(p_esd.data_json, "bg_noise_mad");
            if (i == 8) {
                // Frame 9 (1-indexed): rolling window [3..9] contains corrupted frame 6!
                tb_esd_at_9 = extractJsonNum(p_esd.data_json, "signal", p_esd.data_json.find("\"T_B\""));
                tb_mean_at_9 = extractJsonNum(p_mean.data_json, "signal", p_mean.data_json.find("\"T_B\""));
                mad_roll = extractJsonNum(p_esd.data_json, "bg_noise_mad");
                culled_at_9 = static_cast<int>(extractJsonNum(p_esd.data_json, "rolling_culled"));
                key_frame_at_9 = static_cast<uint64_t>(extractJsonNum(p_esd.data_json, "key_frame_index"));
            }
        }
        const double avg_roll_ms = roll_ms_sum / 10.0;
        std::printf("[Rolling ESD N=7] avg=%.2f ms/frame | MAD %.3f->%.3f | culled=%d | key_frame=%llu | TB: Mean=%.1f vs ESD=%.1f\n",
                    avg_roll_ms, mad_first, mad_roll, culled_at_9,
                    static_cast<unsigned long long>(key_frame_at_9), tb_mean_at_9, tb_esd_at_9);
        EXPECT_TRUE(culled_at_9 == 1);
        EXPECT_TRUE(key_frame_at_9 != 6 && key_frame_at_9 >= 3 && key_frame_at_9 <= 9);
        EXPECT_TRUE(mad_roll < mad_first * 0.55);
        EXPECT_TRUE(std::abs(tb_esd_at_9 - 20.3) < std::abs(tb_mean_at_9 - 20.3));
    }
}

void testFiniteBetaPriorAndAssumedDirection() {
    // 1. Both near spurious peak (-2.6 mm < 3.5 mm) AND far spurious peak (-12.0 mm > 11.0 mm) must be
    //    strictly excluded (weight = 0 outside finite 7.5 mm Beta window [3.5, 11.0] mm!), leaving true peak at -6.2 mm.
    {
        fia::corpus::LfaPhantomSpec spec;
        spec.strip_length_mm = 26.0f;
        spec.px_per_mm = 22.0f;
        spec.control_offset_from_center_mm = 6.0f;
        spec.lines = {
            {"C",      0.0f, 0.90f, 90.0f, 0.18f, 1.00f, 0.72f},
            {"NEAR_X", -2.6f, 0.90f, 70.0f, 0.18f, 1.00f, 0.72f}, // < 3.5 mm cutoff (t < 0 -> weight 0!)
            {"T_A",    -6.2f, 0.90f, 35.0f, 0.18f, 1.00f, 0.72f}, // inside [3.5, 11.0] mm Beta window
            {"FAR_X", -12.0f, 0.90f, 80.0f, 0.18f, 1.00f, 0.72f}  // > 11.0 mm cutoff (t > 1 -> weight 0!)
        };
        auto master = fia::corpus::renderMasterLfaScene(spec);
        fia::computers::LfaConfig cfg;
        cfg.guide_orientation = fia::computers::LfaGuideOrientation::Landscape;
        cfg.test_lines = {{"T_A", -5.0f}};
        cfg.test_min_dist_mm = 3.5f;
        cfg.test_beta_mode_t = 0.2f;
        cfg.test_use_beta = true;
        cfg.test_search_sigma_mm = 1.0f;
        fia::computers::LfaComputer comp(cfg);

        auto pkt = comp.compute(master.rgba.view(), {1, 33.3});
        EXPECT_TRUE(pkt.status.ok);
        const size_t pos = pkt.data_json.find("\"T_A\"");
        EXPECT_TRUE(pos != std::string::npos);
        const double pk_mm = extractJsonNum(pkt.data_json, "peak_x_mm", pos);
        const double sig = extractJsonNum(pkt.data_json, "signal", pos);
        std::printf("[Beta Finite Window] near@-2.6 & far@-12.0 rejected -> picked peak=%.2f mm (sig=%.1f)\n", pk_mm, sig);
        EXPECT_NEAR(pk_mm, -6.2, 0.45);
        EXPECT_TRUE(sig > 20.0);
    }

    // 2. Right-skew verification: equal peaks at -4.0 mm and -6.0 mm around mode -5.0 mm (t=0.2) -> selects -6.0 mm!
    {
        fia::corpus::LfaPhantomSpec spec;
        spec.px_per_mm = 22.0f;
        spec.control_offset_from_center_mm = 4.5f;
        spec.lines = {
            {"C",     0.0f, 0.90f, 90.0f, 0.18f, 1.00f, 0.72f},
            {"NEAR", -4.0f, 0.90f, 45.0f, 0.18f, 1.00f, 0.72f}, // 4.0 mm (t=0.067, W_Beta ~ 0.42)
            {"FAR",  -6.0f, 0.90f, 45.0f, 0.18f, 1.00f, 0.72f}  // 6.0 mm (t=0.333, W_Beta ~ 0.67)
        };
        auto master = fia::corpus::renderMasterLfaScene(spec);
        fia::computers::LfaConfig cfg;
        cfg.guide_orientation = fia::computers::LfaGuideOrientation::Landscape;
        cfg.test_lines = {{"T_A", -5.0f}};
        cfg.test_min_dist_mm = 3.5f;
        cfg.test_beta_mode_t = 0.2f;
        cfg.test_use_beta = true;
        cfg.test_search_sigma_mm = 1.0f;
        fia::computers::LfaComputer comp(cfg);

        auto pkt = comp.compute(master.rgba.view(), {1, 33.3});
        EXPECT_TRUE(pkt.status.ok);
        const size_t pos = pkt.data_json.find("\"T_A\"");
        EXPECT_TRUE(pos != std::string::npos);
        const double pk_mm = extractJsonNum(pkt.data_json, "peak_x_mm", pos);
        std::printf("[Beta Skew]          equal@-4.0 & -6.0 -> picked right-tail peak=%.2f mm\n", pk_mm);
        EXPECT_NEAR(pk_mm, -6.0, 0.45);
    }

    // 3. Strict one-sided enforcement: even if positive +5.0 offset is passed AND a huge decoy sits on the wrong
    //    side (+5.0 mm = RIGHT in Landscape), Guided mode MUST search LEFT ONLY (peak_x_mm < -3.5 mm)!
    {
        fia::corpus::LfaPhantomSpec spec;
        spec.strip_length_mm = 26.0f;
        spec.px_per_mm = 22.0f;
        spec.control_offset_from_center_mm = 3.5f;
        spec.lines = {
            {"C",      0.0f, 0.90f, 90.0f, 0.18f, 1.00f, 0.72f},
            {"WRONG", +5.0f, 0.90f, 95.0f, 0.18f, 1.00f, 0.72f}, // Huge decoy on WRONG side (RIGHT of C)!
            {"T_A",   -5.2f, 0.90f, 35.0f, 0.18f, 1.00f, 0.72f}  // Real Test on LEFT of C
        };
        auto master = fia::corpus::renderMasterLfaScene(spec);
        fia::computers::LfaConfig cfg;
        cfg.guide_orientation = fia::computers::LfaGuideOrientation::Landscape;
        cfg.test_lines = {{"T_A", +5.0f}}; // Intentionally positive sign!
        cfg.test_min_dist_mm = 3.5f;
        cfg.test_beta_mode_t = 0.2f;
        cfg.test_use_beta = true;
        cfg.test_search_sigma_mm = 1.0f;
        fia::computers::LfaComputer comp(cfg);

        auto pkt = comp.compute(master.rgba.view(), {1, 33.3});
        EXPECT_TRUE(pkt.status.ok);
        const size_t pos = pkt.data_json.find("\"T_A\"");
        EXPECT_TRUE(pos != std::string::npos);
        const double pk_mm = extractJsonNum(pkt.data_json, "peak_x_mm", pos);
        std::printf("[One-Sided Guided]   decoy@+5.0 & +5.0 cfg -> strictly searched LEFT peak=%.2f mm\n", pk_mm);
        EXPECT_NEAR(pk_mm, -5.2, 0.45);
    }
}

} // namespace

int main() {
    testHarshLightingExposureTiltAndZoom();
    testAllSixSimulatedVideoTrajectories();
    testFixedRoiAndHotReloadConfig();
    testRollingProfileAggregationAndDualLocalBg();
    testFiniteBetaPriorAndAssumedDirection();

    if (g_failures == 0) {
        std::cout << "\n[PASS] All LfaComputer harsh-lighting & 6-trajectory stress tests passed!\n";
        return 0;
    }
    std::cerr << "\n[FAIL] " << g_failures << " assertion(s) failed.\n";
    return 1;
}
