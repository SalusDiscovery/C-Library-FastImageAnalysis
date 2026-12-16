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

void testCalibratedAucLinSmartFiducialAndGlide() {
    // Helper: render a synthetic 1120x560 NanoAct Red LFA strip surrounded by the exact
    // 2-Ink 4-Corner Smart Fiducial label (45x13 mm grid, 3.5 mm tiles, 5-deg slanted K/W edge),
    // passed through a configurable camera ISP (Phone A clean sRGB vs Phone B harsh S-curve + CCM + strip glare).
    struct SynthCamera {
        bool harsh_phone_b = false;
        float strip_only_glare = 0.0f; // Additive specular glare on glossy wet NC membrane ONLY (not on matte label!)
        float test_zone_glare = 0.0f;  // Localized glare patch over Test line (for glide-scan rejection test)
        float cy_shift_px = 0.0f;      // Perpendicular translation for multi-angle glide scan
        bool draw_fiducials = true;
        float rect_l_mm = 45.0f;
        float rect_w_mm = 13.0f;
        float square_mm = 7.0f;
        float off_l_mm = 0.0f;
        float off_w_mm = 0.0f;
    };

    const fia::tools::SmartFiducialConfig sf_cfg;
    const float ppm = 18.0f;
    const int W = 1120, H = 560;
    const float cx0 = 560.0f;
    const float ctrl_u_mm = 4.16f; // matches control_guess_norm_x = 0.66 on 26 mm strip
    const float test_u_mm = ctrl_u_mm - 5.0f;
    const float sigma_mm = 0.90f / 2.35482f;
    // True linear reflectance drops on NanoAct Red lines (Control = 0.44, Test = 0.198 -> true ratio = 0.4500)
    const double true_ratio = 0.198 / 0.44;

    auto srgbEncode = [](float lin) -> float {
        float x = std::max(0.0f, std::min(1.0f, lin));
        return (x <= 0.0031308f) ? (12.92f * x) : (1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f);
    };

    auto applyISP = [&](std::array<float, 3> d65_lin, bool harsh_b) -> std::array<uint8_t, 3> {
        std::array<float, 3> enc = {0, 0, 0};
        if (!harsh_b) {
            for (int c = 0; c < 3; ++c) enc[c] = srgbEncode(d65_lin[c]);
        } else {
            // Harsh Phone B: strong negative off-diagonal CCM + warm shift + 3% lens flare + punchy S-curve CRF
            const double r = d65_lin[0], g = d65_lin[1], b = d65_lin[2];
            double cr = std::max(0.0, 1.30 * r - 0.22 * g - 0.08 * b);
            double cg = std::max(0.0, -0.25 * r + 1.50 * g - 0.25 * b);
            double cb = std::max(0.0, -0.05 * r - 0.16 * g + 1.21 * b);
            // Realistic smartphone AE (W 90% sits ~228/255, leaving headroom for specular sheen)
            const double wb[3] = {0.84 * cr + 0.03, 0.78 * cg + 0.03, 0.70 * cb + 0.03};
            for (int c = 0; c < 3; ++c) {
                float g_s = srgbEncode(static_cast<float>(wb[c]));
                float s_c = g_s + 0.085f * std::sin(2.0f * 3.14159265f * g_s - 3.14159265f);
                enc[c] = std::max(0.0f, std::min(1.0f, s_c));
            }
        }
        return {
            static_cast<uint8_t>(std::round(enc[0] * 255.0f)),
            static_cast<uint8_t>(std::round(enc[1] * 255.0f)),
            static_cast<uint8_t>(std::round(enc[2] * 255.0f))
        };
    };

    auto renderScene = [&](const SynthCamera& cam) -> fia::ImageU8 {
        fia::ImageU8 img(W, H, fia::PixelFormat::RGBA8, 0);
        const float cy0 = 280.0f + cam.cy_shift_px;
        const float hl = 0.5f * cam.rect_l_mm;
        const float hw = 0.5f * cam.rect_w_mm;
        const float t = 0.5f * cam.square_mm; // sub-square side = square_mm / 2
        const float border_mm = 0.22f;        // tight black border directly around outer 2x2 square (zero white halo!)
        const float tan5 = std::tan(5.0f * 3.14159265f / 180.0f);
        const std::array<fia::Point2f, 4> corners = {{
            {cam.off_l_mm - hl, cam.off_w_mm - hw},
            {cam.off_l_mm + hl, cam.off_w_mm - hw},
            {cam.off_l_mm - hl, cam.off_w_mm + hw},
            {cam.off_l_mm + hl, cam.off_w_mm + hw}
        }};
        const std::array<float, 4> mid_grays = {0.72f, 0.52f, 0.34f, 0.18f};

        for (int y = 0; y < H; ++y) {
            uint8_t* row = img.row(y);
            const float v_mm = (static_cast<float>(y) - cy0) / ppm;
            for (int x = 0; x < W; ++x) {
                const float u_mm = (static_cast<float>(x) - cx0) / ppm;
                // Default dark matte bench/cassette housing
                std::array<float, 3> lin = {0.10f, 0.11f, 0.12f};

                // Bright nitrocellulose membrane strip (26.0 x 4.5 mm; wet NC blank ~0.72 linear)
                if (std::abs(u_mm) <= 13.0f && std::abs(v_mm) <= 2.25f) {
                    const float g_c = std::exp(-0.5f * std::pow((u_mm - ctrl_u_mm) / sigma_mm, 2.0f));
                    const float g_t = std::exp(-0.5f * std::pow((u_mm - test_u_mm) / sigma_mm, 2.0f));
                    // NanoAct Red spectral drops (strong Green/Blue absorption, mild Red absorption)
                    float r = 0.72f - 0.08f * g_c - 0.036f * g_t;
                    float g = 0.72f - 0.44f * g_c - 0.198f * g_t;
                    float b = 0.71f - 0.35f * g_c - 0.1575f * g_t;
                    // Optional strip-only uniform glare (wet glossy NC surface specular reflection)
                    r += cam.strip_only_glare;
                    g += cam.strip_only_glare;
                    b += cam.strip_only_glare;
                    // Optional localized glare band over Test line (non-saturated sheen)
                    if (cam.test_zone_glare > 0.0f) {
                        const float gl = cam.test_zone_glare * std::exp(-0.5f * std::pow((u_mm - test_u_mm) / 1.4f, 2.0f));
                        r += gl; g += gl; b += gl;
                    }
                    lin = {std::min(0.95f, r), std::min(0.95f, g), std::min(0.95f, b)};
                } else if (cam.draw_fiducials) {
                    // Check the 4 Smart Fiducial 2x2 corner quads
                    for (int ci = 0; ci < 4; ++ci) {
                        const float du = u_mm - corners[static_cast<size_t>(ci)].x;
                        const float dv = v_mm - corners[static_cast<size_t>(ci)].y;
                        if (std::abs(du) <= t && std::abs(dv) <= t) {
                            if (std::abs(du) >= t - border_mm || std::abs(dv) >= t - border_mm) {
                                // Tight black border directly hugging the 4 sub-squares (zero 90% white halo)
                                lin = {0.03f, 0.03f, 0.03f};
                            } else if (dv < 0.0f) {
                                // Top half: K 5% (left) vs W 90% (right) with 5-deg slanted MTF edge!
                                const float edge_u = (dv + 0.5f * t) * tan5;
                                const float refl = (du < edge_u) ? 0.05f : 0.90f;
                                lin = {refl, refl, refl};
                            } else if (du < 0.0f) {
                                // Bottom-left tile: corner-specific mid-gray [72, 52, 34, 18%]
                                const float g_val = mid_grays[static_cast<size_t>(ci)];
                                lin = {g_val, g_val, g_val};
                            } else {
                                // Bottom-right tile: Red-L (TL), Red-M (TR), Red-D (BL), Gray 52% anchor (BR)
                                if (ci < 3) {
                                    lin = sf_cfg.red_d65_srgb[static_cast<size_t>(ci)];
                                } else {
                                    lin = {0.52f, 0.52f, 0.52f};
                                }
                            }
                            break;
                        }
                    }
                }

                const auto rgb = applyISP(lin, cam.harsh_phone_b);
                row[x * 4 + 0] = rgb[0];
                row[x * 4 + 1] = rgb[1];
                row[x * 4 + 2] = rgb[2];
                row[x * 4 + 3] = 255;
            }
        }
        return img;
    };

    // 1. Compare Legacy vs SmartFiducial across Phone A (clean D65) and Phone B (S-curve + CCM + 10% strip-only glare!)
    const auto img_a = renderScene({false, 0.00f, 0.0f, 0.0f, true});
    const auto img_b = renderScene({true,  0.10f, 0.0f, 0.0f, true});

    auto runCalMode = [&](const char* cal_mode, const char* hydration, const fia::ImageU8& img) -> fia::ResultPacket {
        fia::computers::LfaComputer comp;
        std::string cfg_json = std::string("{") +
            "\"guide_orientation\":\"landscape\"," +
            "\"local_bg_mode\":\"warrick\"," +
            "\"compute_auc\":true," +
            "\"rolling_frames\":1," +
            "\"calibration_mode\":\"" + cal_mode + "\"," +
            "\"hydration_state\":\"" + hydration + "\"" +
            "}";
        std::string err;
        EXPECT_TRUE(comp.configure(cfg_json, err));
        return comp.compute(img.view(), {1, 33.3});
    };

    const auto leg_a = runCalMode("legacy", "dry", img_a);
    const auto leg_b = runCalMode("legacy", "dry", img_b);
    const auto sf_a  = runCalMode("smart_fiducial", "dry", img_a);
    const auto sf_b  = runCalMode("smart_fiducial", "wet", img_b);

    EXPECT_TRUE(leg_a.status.ok && leg_b.status.ok);
    EXPECT_TRUE(sf_a.status.ok && sf_b.status.ok);

    const double leg_ra = extractJsonNum(leg_a.data_json, "auc_ratio_to_control", leg_a.data_json.find("\"T_A\""));
    const double leg_rb = extractJsonNum(leg_b.data_json, "auc_ratio_to_control", leg_b.data_json.find("\"T_A\""));
    const double sf_ra  = extractJsonNum(sf_a.data_json,  "auc_ratio_to_control", sf_a.data_json.find("\"T_A\""));
    const double sf_rb  = extractJsonNum(sf_b.data_json,  "auc_ratio_to_control", sf_b.data_json.find("\"T_A\""));

    const double sf_fids_b = extractJsonNum(sf_b.data_json, "fiducials_found");
    const double sf_psf_b  = extractJsonNum(sf_b.data_json, "psf_sigma_mm");
    const double sf_rmse_b = extractJsonNum(sf_b.data_json, "ccm_fit_rmse");

    const double leg_diff_pct = 100.0 * std::abs(leg_rb - leg_ra) / std::max(1e-6, leg_ra);
    const double sf_diff_pct  = 100.0 * std::abs(sf_rb - sf_ra) / std::max(1e-6, sf_ra);
    const double sf_err_a_pct = 100.0 * std::abs(sf_ra - true_ratio) / true_ratio;
    const double sf_err_b_pct = 100.0 * std::abs(sf_rb - true_ratio) / true_ratio;

    std::printf("[SmartFiducial Calib] true=%.4f | Legacy A=%.4f B=%.4f (diff=%.1f%%) | SmartFid A=%.4f B=%.4f (diff=%.1f%%, errA=%.1f%%, errB=%.1f%%, fids=%.0f, psf=%.3fmm, rmse=%.4f)\n",
                true_ratio, leg_ra, leg_rb, leg_diff_pct, sf_ra, sf_rb, sf_diff_pct, sf_err_a_pct, sf_err_b_pct,
                sf_fids_b, sf_psf_b, sf_rmse_b);

    EXPECT_TRUE(sf_fids_b == 4.0);
    EXPECT_TRUE(sf_psf_b > 0.01 && sf_psf_b < 0.5);
    EXPECT_TRUE(sf_rmse_b < 0.03);
    EXPECT_TRUE(sf_a.data_json.find("\"hydration_state\":\"dry\"") != std::string::npos);
    EXPECT_TRUE(sf_b.data_json.find("\"hydration_state\":\"wet\"") != std::string::npos);
    // SmartFiducial must dramatically beat Legacy on Phone A vs harsh Phone B + 10% strip-only glare!
    EXPECT_TRUE(sf_diff_pct < 5.0);
    EXPECT_TRUE(sf_diff_pct < leg_diff_pct);
    EXPECT_TRUE(sf_err_a_pct < 5.0);
    EXPECT_TRUE(sf_err_b_pct < 6.0);

    // 2. Graceful fallback when smart_fiducial is enabled on a label-free strip
    {
        const auto img_nolabel = renderScene({false, 0.0f, 0.0f, 0.0f, false});
        const auto pkt_fb = runCalMode("smart_fiducial", "wet", img_nolabel);
        EXPECT_TRUE(pkt_fb.status.ok);
        EXPECT_TRUE(!pkt_fb.status.stable); // Never falsely LOCKED without fiducials in SmartFiducial mode!
        EXPECT_TRUE(pkt_fb.data_json.find("\"fallback\":\"linear_srgb\"") != std::string::npos);
        const double fids = extractJsonNum(pkt_fb.data_json, "fiducials_found");
        EXPECT_TRUE(fids < 4.0);
        std::printf("[SmartFiducial Fallback] no-label strip -> ok=true, fids=%.0f, fallback=linear_srgb\n", fids);
    }

    // 3. Fiducial-free linear_srgb + glide_lower_envelope multi-angle glare rejection
    {
        fia::computers::LfaComputer comp_glide;
        std::string err;
        EXPECT_TRUE(comp_glide.configure(
            "{\"guide_orientation\":\"auto\",\"local_bg_mode\":\"warrick\",\"compute_auc\":true,"
            "\"calibration_mode\":\"linear_srgb\",\"hydration_state\":\"wet\","
            "\"scan_mode\":\"glide_lower_envelope\",\"rolling_frames\":5,\"rolling_outlier_confidence\":0.0}", err));

        // 5-frame perpendicular glide across the frame (-140..+140 px -> ~18 deg angular span),
        // with a localized non-saturated specular sheen hitting the Test line on frames 2 & 3!
        const float shifts[5] = {-140.0f, -70.0f, 0.0f, 70.0f, 140.0f};
        const float test_glares[5] = {0.0f, 0.10f, 0.16f, 0.0f, 0.0f};
        fia::ResultPacket last_glide;
        for (int i = 0; i < 5; ++i) {
            auto f_img = renderScene({false, 0.0f, test_glares[i], shifts[i], false});
            last_glide = comp_glide.compute(f_img.view(), {static_cast<uint64_t>(i + 1), (i + 1) * 33.3});
        }
        EXPECT_TRUE(last_glide.status.ok);
        const double span_deg = extractJsonNum(last_glide.data_json, "angle_span_deg");
        const double glide_ratio = extractJsonNum(last_glide.data_json, "auc_ratio_to_control",
                                                  last_glide.data_json.find("\"T_A\""));

        // Compare against a single glared frame (frame 3 with 0.16 localized sheen on Test line)
        auto f_glared = renderScene({false, 0.0f, 0.16f, 0.0f, false});
        const auto single_glared = runCalMode("linear_srgb", "wet", f_glared);
        const double glared_ratio = extractJsonNum(single_glared.data_json, "auc_ratio_to_control",
                                                   single_glared.data_json.find("\"T_A\""));

        std::printf("[Glide Lower Envelope] span=%.1f deg | glared_single=%.4f -> glide_fused=%.4f (true=%.4f)\n",
                    span_deg, glared_ratio, glide_ratio, true_ratio);
        EXPECT_TRUE(span_deg > 10.0);
        EXPECT_TRUE(last_glide.data_json.find("\"scan_mode\":\"glide_lower_envelope\"") != std::string::npos);
        EXPECT_TRUE(std::abs(glide_ratio - true_ratio) < std::abs(glared_ratio - true_ratio));
        EXPECT_NEAR(glide_ratio, true_ratio, 0.04);
    }

    // 4. Custom repositioned sticker geometry (L/W + outer square_mm + offset + tight black border + 4-square guide + visual score)
    {
        SynthCamera custom_cam;
        custom_cam.harsh_phone_b = true;
        custom_cam.strip_only_glare = 0.08f;
        custom_cam.rect_l_mm = 34.0f;
        custom_cam.rect_w_mm = 11.0f;
        custom_cam.square_mm = 5.0f; // 5.0 mm outer square -> 2.5 mm sub-squares with tight black border!
        // True sticker applied at (-2.0, +0.8) + 1.4mm hand placement error -> (-0.8, +1.5)!
        custom_cam.off_l_mm = -0.8f;
        custom_cam.off_w_mm = +1.5f;
        const auto img_custom = renderScene(custom_cam);

        fia::computers::LfaComputer comp_cust;
        std::string err;
        EXPECT_TRUE(comp_cust.configure(
            "{\"guide_orientation\":\"landscape\",\"local_bg_mode\":\"warrick\",\"compute_auc\":true,"
            "\"rolling_frames\":1,\"calibration_mode\":\"smart_fiducial\",\"hydration_state\":\"wet\","
            "\"fiducial_square_mm\":5.0,\"fiducial_rect_l_mm\":34.0,\"fiducial_rect_w_mm\":11.0,"
            "\"fiducial_offset_l_mm\":-2.0,\"fiducial_offset_w_mm\":0.8}", err));
        const auto pkt_c = comp_cust.compute(img_custom.view(), {1, 33.3});
        EXPECT_TRUE(pkt_c.status.ok);
        const double fids_c = extractJsonNum(pkt_c.data_json, "fiducials_found");
        const size_t ta_pos = pkt_c.data_json.find("\"T_A\"");
        const double ratio_c = extractJsonNum(pkt_c.data_json, "auc_ratio_to_control", ta_pos);
        const double vscore_t = extractJsonNum(pkt_c.data_json, "visual_score", ta_pos);
        const double vscore_c = extractJsonNum(pkt_c.data_json, "visual_score", pkt_c.data_json.find("\"control\""));

        // Verify live overlay shows the 4 fiducial guide squares INSTEAD of the Control tick mark!
        int guide_fid_cnt = 0;
        int guide_tick_cnt = 0;
        int detected_fid_poly_cnt = 0;
        for (const auto& ov : pkt_c.overlays) {
            if (ov.role.rfind("guide_fid_", 0) == 0) ++guide_fid_cnt;
            if (ov.role == "guide_tick") ++guide_tick_cnt;
            if (ov.role.rfind("fid_", 0) == 0 && ov.kind == fia::OverlayPrimitive::Kind::Polygon) ++detected_fid_poly_cnt;
        }
        std::printf("[Custom Sticker Layout] sq=5.0mm (tight border), LxW=34x11mm, off=(-2.0,+0.8)+jitter -> fids=%.0f, ratio=%.4f (true=%.4f), visual_score T=%.2f C=%.2f, guide_sq=%d, ticks=%d\n",
                    fids_c, ratio_c, true_ratio, vscore_t, vscore_c, guide_fid_cnt, guide_tick_cnt);
        EXPECT_TRUE(fids_c == 4.0);
        EXPECT_NEAR(ratio_c, true_ratio, 0.025);
        EXPECT_TRUE(guide_fid_cnt == 4);
        EXPECT_TRUE(guide_tick_cnt == 0);
        EXPECT_TRUE(detected_fid_poly_cnt == 4);
        // Verify continuous Flow Flip decimal visual score (0..9) & cross-phone consistency vs clean Phone A!
        const double vscore_ta_clean = extractJsonNum(sf_a.data_json, "visual_score", sf_a.data_json.find("\"T_A\""));
        EXPECT_TRUE(vscore_t > 2.5 && vscore_t < 4.5);
        EXPECT_NEAR(vscore_t, vscore_ta_clean, 0.75);
        EXPECT_TRUE(vscore_c > vscore_t && vscore_c <= 9.0);
    }
}

void testPortraitDefaultFlipControlSideAndFiducialAuto() {
    // Helper: render an oriented RGBA strip at arbitrary angle_deg (0=Right, 180=Left, +90=Bottom, -90=Top)
    // with optional 4-corner Smart Fiducial sticker aligned to the strip's true (+L, +W) axes!
    const fia::tools::SmartFiducialConfig sf_cfg;
    const float ppm = 18.0f;
    const float sigma_mm = 0.90f / 2.35482f;
    const double true_ratio = 0.198 / 0.44;
    auto srgbEncode = [](float lin) -> uint8_t {
        float x = std::max(0.0f, std::min(1.0f, lin));
        float s = (x <= 0.0031308f) ? (12.92f * x) : (1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f);
        return static_cast<uint8_t>(std::round(s * 255.0f));
    };

    auto renderOrientedStrip = [&](int W, int H, float strip_angle_deg, bool add_wrong_side_decoy, bool with_fiducials) -> fia::ImageU8 {
        fia::ImageU8 img(W, H, fia::PixelFormat::RGBA8, 0);
        const float cx0 = 0.5f * static_cast<float>(W);
        const float cy0 = 0.5f * static_cast<float>(H);
        const float rad = strip_angle_deg * 3.14159265f / 180.0f;
        const float ux = std::cos(rad), uy = std::sin(rad);
        const float vx = -uy, vy = ux;
        const float ctrl_u_mm = 4.16f;
        const float test_u_mm = ctrl_u_mm - 5.2f;
        const float decoy_u_mm = ctrl_u_mm + 5.0f;
        const float hl = 0.5f * 42.0f, hw = 0.5f * 13.0f, t = 3.0f;
        const float tan5 = std::tan(5.0f * 3.14159265f / 180.0f);
        const std::array<fia::Point2f, 4> corners = {{{-hl, -hw}, {+hl, -hw}, {-hl, +hw}, {+hl, +hw}}};
        const std::array<float, 4> mid_grays = {0.72f, 0.52f, 0.34f, 0.18f};

        for (int y = 0; y < H; ++y) {
            uint8_t* row = img.row(y);
            for (int x = 0; x < W; ++x) {
                const float dx = static_cast<float>(x) - cx0;
                const float dy = static_cast<float>(y) - cy0;
                const float u_mm = (dx * ux + dy * uy) / ppm;
                const float v_mm = (dx * vx + dy * vy) / ppm;
                std::array<float, 3> lin = {0.10f, 0.11f, 0.12f};

                if (std::abs(u_mm) <= 13.0f && std::abs(v_mm) <= 2.25f) {
                    const float g_c = std::exp(-0.5f * std::pow((u_mm - ctrl_u_mm) / sigma_mm, 2.0f));
                    const float g_t = std::exp(-0.5f * std::pow((u_mm - test_u_mm) / sigma_mm, 2.0f));
                    const float g_d = add_wrong_side_decoy
                        ? std::exp(-0.5f * std::pow((u_mm - decoy_u_mm) / sigma_mm, 2.0f))
                        : 0.0f;
                    float r = 0.78f - 0.08f * g_c - 0.036f * g_t - 0.07f * g_d;
                    float g = 0.78f - 0.44f * g_c - 0.198f * g_t - 0.38f * g_d;
                    float b = 0.77f - 0.35f * g_c - 0.1575f * g_t - 0.30f * g_d;
                    lin = {std::max(0.02f, r), std::max(0.02f, g), std::max(0.02f, b)};
                } else if (with_fiducials) {
                    for (int ci = 0; ci < 4; ++ci) {
                        const float du = u_mm - corners[static_cast<size_t>(ci)].x;
                        const float dv = v_mm - corners[static_cast<size_t>(ci)].y;
                        if (std::abs(du) <= t && std::abs(dv) <= t) {
                            if (std::abs(du) >= t - 0.22f || std::abs(dv) >= t - 0.22f) {
                                lin = {0.03f, 0.03f, 0.03f};
                            } else if (dv < 0.0f) {
                                const float edge_u = (dv + 0.5f * t) * tan5;
                                const float refl = (du < edge_u) ? 0.05f : 0.90f;
                                lin = {refl, refl, refl};
                            } else if (du < 0.0f) {
                                const float gv = mid_grays[static_cast<size_t>(ci)];
                                lin = {gv, gv, gv};
                            } else if (ci < 3) {
                                lin = sf_cfg.red_d65_srgb[static_cast<size_t>(ci)];
                            } else {
                                lin = {0.52f, 0.52f, 0.52f};
                            }
                            break;
                        }
                    }
                }
                row[x * 4 + 0] = srgbEncode(lin[0]);
                row[x * 4 + 1] = srgbEncode(lin[1]);
                row[x * 4 + 2] = srgbEncode(lin[2]);
                row[x * 4 + 3] = 255;
            }
        }
        return img;
    };

    // 1. Portrait NEW DEFAULT: Control BELOW Test (+90 deg), rejecting a strong decoy BELOW Control!
    {
        auto img_p = renderOrientedStrip(640, 960, +90.0f, true, false);
        fia::computers::LfaComputer comp;
        std::string err;
        EXPECT_TRUE(comp.configure(
            "{\"guide_orientation\":\"portrait\",\"local_bg_mode\":\"warrick\",\"rolling_frames\":1}", err));
        auto pkt = comp.compute(img_p.view(), {1, 33.3});
        EXPECT_TRUE(pkt.status.ok);
        EXPECT_TRUE(pkt.data_json.find("\"effective_control_side\":\"bottom\"") != std::string::npos);
        const double ang = extractJsonNum(pkt.data_json, "angle_deg");
        const double pk_mm = extractJsonNum(pkt.data_json, "peak_x_mm", pkt.data_json.find("\"T_A\""));
        float tick_y = -1.0f;
        for (const auto& ov : pkt.overlays) {
            if (ov.role == "guide_tick" && ov.coords.size() >= 4) { tick_y = ov.coords[1]; break; }
        }
        std::printf("[Portrait Default (Bottom)] ang=%.1f deg, tick_y=%.0f/960, T_A peak=%.2f mm (decoy below rejected!)\n",
                    ang, tick_y, pk_mm);
        EXPECT_NEAR(ang, 90.0, 2.0);
        EXPECT_TRUE(tick_y > 540.0f); // Bottom half of 960px frame (0.65 * 959 = 623)
        EXPECT_NEAR(pk_mm, -5.2, 0.45);
    }

    // 2. Portrait parameterized override: control_side="top" (-90 deg, Control ABOVE Test)
    {
        auto img_pt = renderOrientedStrip(640, 960, -90.0f, false, false);
        fia::computers::LfaComputer comp;
        std::string err;
        EXPECT_TRUE(comp.configure(
            "{\"guide_orientation\":\"portrait\",\"control_side\":\"top\",\"local_bg_mode\":\"warrick\",\"rolling_frames\":1}", err));
        auto pkt = comp.compute(img_pt.view(), {1, 33.3});
        EXPECT_TRUE(pkt.status.ok);
        EXPECT_TRUE(pkt.data_json.find("\"effective_control_side\":\"top\"") != std::string::npos);
        const double ang = extractJsonNum(pkt.data_json, "angle_deg");
        const double pk_mm = extractJsonNum(pkt.data_json, "peak_x_mm", pkt.data_json.find("\"T_A\""));
        float tick_y = 9999.0f;
        for (const auto& ov : pkt.overlays) {
            if (ov.role == "guide_tick" && ov.coords.size() >= 4) { tick_y = ov.coords[1]; break; }
        }
        std::printf("[Portrait Top Override]     ang=%.1f deg, tick_y=%.0f/960, T_A peak=%.2f mm\n", ang, tick_y, pk_mm);
        EXPECT_NEAR(ang, -90.0, 2.0);
        EXPECT_TRUE(tick_y < 420.0f); // Top half of 960px frame (0.35 * 959 = 336)
        EXPECT_NEAR(pk_mm, -5.2, 0.45);
    }

    // 3. Landscape parameterized override: control_side="left" (180 deg, Control on LEFT, Test on RIGHT)
    {
        auto img_ll = renderOrientedStrip(960, 640, 180.0f, false, false);
        fia::computers::LfaComputer comp;
        std::string err;
        EXPECT_TRUE(comp.configure(
            "{\"guide_orientation\":\"landscape\",\"control_side\":\"left\",\"local_bg_mode\":\"warrick\",\"rolling_frames\":1}", err));
        auto pkt = comp.compute(img_ll.view(), {1, 33.3});
        EXPECT_TRUE(pkt.status.ok);
        EXPECT_TRUE(pkt.data_json.find("\"effective_control_side\":\"left\"") != std::string::npos);
        float tick_x = 9999.0f;
        for (const auto& ov : pkt.overlays) {
            if (ov.role == "guide_tick" && ov.coords.size() >= 4) { tick_x = ov.coords[0]; break; }
        }
        const double pk_mm = extractJsonNum(pkt.data_json, "peak_x_mm", pkt.data_json.find("\"T_A\""));
        std::printf("[Landscape Left Override]   tick_x=%.0f/960, T_A peak=%.2f mm\n", tick_x, pk_mm);
        EXPECT_TRUE(tick_x < 420.0f); // Left half of 960px frame (0.35 * 959 = 336)
        EXPECT_NEAR(pk_mm, -5.2, 0.45);
    }

    // 4. Calibrated (SmartFiducial) mode auto-disables manual control_side ("right") and
    //    auto-resolves a 180-deg upside-down strip + fiducials (180 deg) cleanly!
    {
        auto img_flip = renderOrientedStrip(1060, 560, 180.0f, false, true);
        fia::computers::LfaComputer comp;
        std::string err;
        EXPECT_TRUE(comp.configure(
            "{\"guide_orientation\":\"landscape\",\"control_side\":\"right\",\"calibration_mode\":\"smart_fiducial\","
            "\"fiducial_rect_l_mm\":42.0,\"fiducial_rect_w_mm\":13.0,\"fiducial_square_mm\":6.0,"
            "\"local_bg_mode\":\"warrick\",\"compute_auc\":true,\"rolling_frames\":1}", err));
        auto pkt = comp.compute(img_flip.view(), {1, 33.3});
        EXPECT_TRUE(pkt.status.ok);
        EXPECT_TRUE(pkt.data_json.find("\"effective_control_side\":\"auto\"") != std::string::npos);
        const double fids = extractJsonNum(pkt.data_json, "fiducials_found");
        const double ang_f = extractJsonNum(pkt.data_json, "angle_deg");
        const double csig_f = extractJsonNum(pkt.data_json, "signal", pkt.data_json.find("\"control\""));
        const double tsig_f = extractJsonNum(pkt.data_json, "signal", pkt.data_json.find("\"T_A\""));
        const double ratio = extractJsonNum(pkt.data_json, "auc_ratio_to_control", pkt.data_json.find("\"T_A\""));
        const double pk_mm = extractJsonNum(pkt.data_json, "peak_x_mm", pkt.data_json.find("\"T_A\""));
        const bool fl180 = (pkt.data_json.find("\"fiducials_flipped_180\":true") != std::string::npos);
        std::printf("[Calibrated Auto-Side Flip] req=right -> eff=auto, ang=%.1f, fl180=%d, fids=%.0f, C=%.1f, T=%.1f, T_A=%.2f mm, ratio=%.4f (true=%.4f)\n",
                    ang_f, fl180 ? 1 : 0, fids, csig_f, tsig_f, pk_mm, ratio, true_ratio);
        EXPECT_TRUE(fids == 4.0);
        EXPECT_TRUE(pkt.data_json.find("\"fiducials_upstream\":true") != std::string::npos);
        EXPECT_NEAR(pk_mm, -5.2, 0.45);
        EXPECT_NEAR(ratio, true_ratio, 0.03);
    }

    // 5. Standalone Upstream Fiducial Registration at +90 deg Portrait AND tilted +15 deg off-center!
    {
        auto img_p90 = renderOrientedStrip(640, 1020, +90.0f, false, true);
        fia::computers::LfaComputer comp_p;
        std::string err;
        EXPECT_TRUE(comp_p.configure(
            "{\"guide_orientation\":\"portrait\",\"calibration_mode\":\"smart_fiducial\","
            "\"fiducial_rect_l_mm\":42.0,\"fiducial_rect_w_mm\":13.0,\"fiducial_square_mm\":6.0,"
            "\"fiducial_roi_tighten_frac\":0.45,\"local_bg_mode\":\"warrick\",\"compute_auc\":true,\"rolling_frames\":1}", err));
        auto pkt_p = comp_p.compute(img_p90.view(), {1, 33.3});
        EXPECT_TRUE(pkt_p.status.ok);
        EXPECT_TRUE(pkt_p.data_json.find("\"fiducials_upstream\":true") != std::string::npos);
        const double ang_p = extractJsonNum(pkt_p.data_json, "angle_deg");
        const double ratio_p = extractJsonNum(pkt_p.data_json, "auc_ratio_to_control", pkt_p.data_json.find("\"T_A\""));
        std::printf("[Upstream Fiducial +90 deg] ang=%.1f deg, upstream=true, ratio=%.4f (true=%.4f)\n",
                    ang_p, ratio_p, true_ratio);
        EXPECT_NEAR(ang_p, 90.0, 2.0);
        EXPECT_NEAR(ratio_p, true_ratio, 0.03);

        // Tilted +15 deg (tests Tier-2 rotation-invariant X-junction quad finder!)
        auto img_t15 = renderOrientedStrip(1060, 620, +15.0f, false, true);
        fia::computers::LfaComputer comp_t;
        EXPECT_TRUE(comp_t.configure(
            "{\"guide_orientation\":\"auto\",\"calibration_mode\":\"smart_fiducial\","
            "\"fiducial_rect_l_mm\":42.0,\"fiducial_rect_w_mm\":13.0,\"fiducial_square_mm\":6.0,"
            "\"local_bg_mode\":\"warrick\",\"compute_auc\":true,\"rolling_frames\":1}", err));
        auto pkt_t = comp_t.compute(img_t15.view(), {1, 33.3});
        EXPECT_TRUE(pkt_t.status.ok);
        EXPECT_TRUE(pkt_t.data_json.find("\"fiducials_upstream\":true") != std::string::npos);
        const double ang_t = extractJsonNum(pkt_t.data_json, "angle_deg");
        const double ratio_t = extractJsonNum(pkt_t.data_json, "auc_ratio_to_control", pkt_t.data_json.find("\"T_A\""));
        std::printf("[Upstream Fiducial +15 deg] ang=%.1f deg, upstream=true, ratio=%.4f (true=%.4f)\n",
                    ang_t, ratio_t, true_ratio);
        EXPECT_NEAR(ang_t, 15.0, 2.0);
        EXPECT_NEAR(ratio_t, true_ratio, 0.03);
    }

    // 6. Negative-Strip 9-Frame Rolling Lock + Python/R Honest Background Noise Parity
    {
        fia::corpus::LfaPhantomSpec neg_spec;
        neg_spec.px_per_mm = 22.0f;
        neg_spec.control_offset_from_center_mm = 4.5f;
        // Negative strip: Control ONLY (zero Test line!)
        neg_spec.lines = {
            {"C", 0.0f, 0.90f, 85.0f, 0.18f, 1.00f, 0.72f}
        };
        auto neg_master = fia::corpus::renderMasterLfaScene(neg_spec);
        auto neg_traj = fia::corpus::generateTrajectory(fia::corpus::TrajectoryKind::FreeHandJitterHold, neg_master, 30.0);
        fia::computers::LfaComputer comp_neg;
        std::string err;
        EXPECT_TRUE(comp_neg.configure(
            "{\"guide_orientation\":\"landscape\",\"local_bg_mode\":\"warrick\",\"compute_auc\":true,"
            "\"rolling_frames\":9,\"rolling_outlier_confidence\":0.99}", err));

        fia::ResultPacket last_neg;
        for (int i = 0; i < 9; ++i) {
            auto fr = fia::corpus::renderTrajectoryFrame(neg_master, neg_traj.frames[static_cast<size_t>(i)],
                                                         9000u + static_cast<uint32_t>(i));
            last_neg = comp_neg.compute(fr.view(), {static_cast<uint64_t>(i + 1), (i + 1) * 33.3});
        }
        const double neg_t_sig = extractJsonNum(last_neg.data_json, "signal", last_neg.data_json.find("\"T_A\""));
        const double neg_c_sig = extractJsonNum(last_neg.data_json, "signal", last_neg.data_json.find("\"control\""));
        std::printf("[Negative 9-Frame Lock]     state=%s, stable=%d, C=%.1f, honest_neg_T=%.2f\n",
                    fia::statusStateToString(last_neg.status.state), last_neg.status.stable ? 1 : 0, neg_c_sig, neg_t_sig);
        EXPECT_TRUE(last_neg.status.ok);
        EXPECT_TRUE(last_neg.status.stable);
        EXPECT_TRUE(last_neg.status.state == fia::StatusState::Locked);
        EXPECT_TRUE(neg_t_sig >= 0.0 && neg_t_sig < 8.0);
    }

    // 7. Stationary Glare & Inter-Fiducial Consistency Gates (clean, smooth gradient, 1-corner glare, approaching clip)
    {
        auto renderFidGlareScene = [&](float lr_grad_frac, float tl_corner_glare_lin, float strip_boost_lin) -> fia::ImageU8 {
            const int W = 1060, H = 560;
            fia::ImageU8 img(W, H, fia::PixelFormat::RGBA8, 0);
            const float cx0 = 0.5f * static_cast<float>(W);
            const float cy0 = 0.5f * static_cast<float>(H);
            const float hl = 21.0f, hw = 6.5f, t = 3.0f, border_mm = 0.22f;
            const float tan5 = std::tan(5.0f * 3.14159265f / 180.0f);
            const std::array<fia::Point2f, 4> corners = {{{-hl, -hw}, {+hl, -hw}, {-hl, +hw}, {+hl, +hw}}};
            const std::array<float, 4> mid_grays = {0.72f, 0.52f, 0.34f, 0.18f};
            for (int y = 0; y < H; ++y) {
                uint8_t* row = img.row(y);
                const float v_mm = (static_cast<float>(y) - cy0) / ppm;
                for (int x = 0; x < W; ++x) {
                    const float u_mm = (static_cast<float>(x) - cx0) / ppm;
                    // Smooth left-to-right lighting gradient (1.0 +/- 0.5*lr_grad_frac)
                    const float illum = 0.86f * (1.0f + 0.5f * lr_grad_frac * std::max(-1.0f, std::min(1.0f, u_mm / hl)));
                    std::array<float, 3> lin = {0.10f, 0.11f, 0.12f};
                    if (std::abs(u_mm) <= 13.0f && std::abs(v_mm) <= 2.25f) {
                        const float g_c = std::exp(-0.5f * std::pow((u_mm - 4.0f) / sigma_mm, 2.0f));
                        const float g_t = std::exp(-0.5f * std::pow((u_mm + 1.2f) / sigma_mm, 2.0f));
                        lin = {
                            illum * (0.74f - 0.08f * g_c - 0.036f * g_t) + strip_boost_lin,
                            illum * (0.74f - 0.44f * g_c - 0.198f * g_t) + strip_boost_lin,
                            illum * (0.73f - 0.35f * g_c - 0.1575f * g_t) + strip_boost_lin
                        };
                    } else {
                        for (int ci = 0; ci < 4; ++ci) {
                            const float du = u_mm - corners[static_cast<size_t>(ci)].x;
                            const float dv = v_mm - corners[static_cast<size_t>(ci)].y;
                            if (std::abs(du) <= t && std::abs(dv) <= t) {
                                if (std::abs(du) >= t - border_mm || std::abs(dv) >= t - border_mm) {
                                    lin = {0.03f, 0.03f, 0.03f};
                                } else if (dv < 0.0f) {
                                    const float edge_u = (dv + 0.5f * t) * tan5;
                                    const float refl = (du < edge_u) ? 0.05f : 0.90f;
                                    lin = {illum * refl, illum * refl, illum * refl};
                                } else if (du < 0.0f) {
                                    const float gv = mid_grays[static_cast<size_t>(ci)];
                                    lin = {illum * gv, illum * gv, illum * gv};
                                } else if (ci < 3) {
                                    const auto& rd = sf_cfg.red_d65_srgb[static_cast<size_t>(ci)];
                                    lin = {illum * rd[0], illum * rd[1], illum * rd[2]};
                                } else {
                                    lin = {illum * 0.52f, illum * 0.52f, illum * 0.52f};
                                }
                                // Optional punctate glare spot hitting ONLY corner 0 (TL)
                                if (ci == 0 && tl_corner_glare_lin > 0.0f) {
                                    lin[0] += tl_corner_glare_lin;
                                    lin[1] += tl_corner_glare_lin;
                                    lin[2] += tl_corner_glare_lin;
                                }
                                break;
                            }
                        }
                    }
                    row[x * 4 + 0] = srgbEncode(lin[0]);
                    row[x * 4 + 1] = srgbEncode(lin[1]);
                    row[x * 4 + 2] = srgbEncode(lin[2]);
                    row[x * 4 + 3] = 255;
                }
            }
            return img;
        };

        const std::string cfg_sf =
            "{\"guide_orientation\":\"landscape\",\"calibration_mode\":\"smart_fiducial\","
            "\"fiducial_rect_l_mm\":42.0,\"fiducial_rect_w_mm\":13.0,\"fiducial_square_mm\":6.0,"
            "\"local_bg_mode\":\"warrick\",\"rolling_frames\":1,\"lock_required_frames\":1}";

        // (a) Smooth 18% left-to-right lighting gradient -> planar twist ~0 -> passes cleanly & locks!
        {
            auto img_grad = renderFidGlareScene(0.18f, 0.0f, 0.0f);
            fia::computers::LfaComputer comp;
            std::string err;
            EXPECT_TRUE(comp.configure(cfg_sf, err));
            auto pkt = comp.compute(img_grad.view(), {1, 33.3});
            const double twist = extractJsonNum(pkt.data_json, "w90_twist_pct");
            std::printf("[Glare Gate Smooth 18%% Grad] ok=%d, stable=%d, twist=%.2f%%, warn=%d\n",
                        pkt.status.ok ? 1 : 0, pkt.status.stable ? 1 : 0, twist,
                        pkt.data_json.find("\"glare_warning\":true") != std::string::npos ? 1 : 0);
            EXPECT_TRUE(pkt.status.ok);
            EXPECT_TRUE(pkt.status.stable);
            EXPECT_TRUE(pkt.data_json.find("\"fiducial_consistency_ok\":true") != std::string::npos);
            EXPECT_TRUE(pkt.data_json.find("\"glare_warning\":false") != std::string::npos);
            EXPECT_TRUE(twist < 2.0);
        }

        // (b) Sub-clipping punctate glare (+0.09 linear) on ONLY TL fiducial corner -> breaks K05 spread & planarity -> warns FIDUCIAL_GLARE_SKEW & blocks lock!
        {
            auto img_skew = renderFidGlareScene(0.0f, 0.09f, 0.0f);
            fia::computers::LfaComputer comp;
            std::string err;
            EXPECT_TRUE(comp.configure(cfg_sf, err));
            auto pkt = comp.compute(img_skew.view(), {1, 33.3});
            const double twist = extractJsonNum(pkt.data_json, "w90_twist_pct");
            const double ksp = extractJsonNum(pkt.data_json, "k05_spread_pct");
            std::printf("[Glare Gate 1-Corner Skew]   ok=%d, stable=%d, twist=%.2f%%, k05_spread=%.2f%%, msg=\"%s\"\n",
                        pkt.status.ok ? 1 : 0, pkt.status.stable ? 1 : 0, twist, ksp, pkt.status.message.c_str());
            EXPECT_TRUE(pkt.status.ok);
            EXPECT_TRUE(!pkt.status.stable);
            EXPECT_TRUE(pkt.data_json.find("\"fiducial_consistency_ok\":false") != std::string::npos);
            EXPECT_TRUE(pkt.data_json.find("\"glare_warning\":true") != std::string::npos);
            EXPECT_TRUE(pkt.data_json.find("\"warning_code\":\"FIDUCIAL_GLARE_SKEW\"") != std::string::npos);
        }

        // (c) Strip highlight approaching clip (~248 DN, below 252 hard clip) -> warns & blocks lock!
        {
            auto img_clip = renderFidGlareScene(0.0f, 0.0f, 0.30f);
            fia::computers::LfaComputer comp;
            std::string err;
            EXPECT_TRUE(comp.configure(cfg_sf, err));
            auto pkt = comp.compute(img_clip.view(), {1, 33.3});
            const double p98 = extractJsonNum(pkt.data_json, "strip_p98_rgb");
            std::printf("[Glare Gate Approaching Clip] ok=%d, stable=%d, strip_p98=%.1f, msg=\"%s\"\n",
                        pkt.status.ok ? 1 : 0, pkt.status.stable ? 1 : 0, p98, pkt.status.message.c_str());
            EXPECT_TRUE(pkt.status.ok);
            EXPECT_TRUE(!pkt.status.stable);
            EXPECT_TRUE(p98 >= 245.0 && p98 < 252.0);
            EXPECT_TRUE(pkt.data_json.find("\"glare_warning\":true") != std::string::npos);
        }
    }

    // 8. End-to-End 1D Code 128C Device ID Barcode Decode on Portrait 33x35 mm Sticker (Black on 50% Gray!)
    {
        // Encode "0427" in ISO/IEC 15417 Code 128C: StartC(105) + 04 + 27 + Check((105+1*4+2*27)%103=60) + Stop(106)
        const std::string pat_0427 =
            std::string("211232") + // 105 Start C
            "121322" +              // 04
            "312212" +              // 27
            "314111" +              // 60 Checksum
            "2331112";              // 106 Stop (total 57 modules)
        std::vector<int> bar_mods;
        bar_mods.reserve(57);
        for (size_t i = 0; i < pat_0427.size(); ++i) {
            const int cnt = pat_0427[i] - '0';
            const int is_bar = (i % 2 == 0) ? 1 : 0;
            for (int k = 0; k < cnt; ++k) bar_mods.push_back(is_bar);
        }
        EXPECT_TRUE(bar_mods.size() == 57);

        auto renderPortraitCassetteWithBarcode = [&](bool draw_barcode, float extra_angle_deg) -> fia::ImageU8 {
            const int W = 720, H = 960;
            const float ppm_b = 22.0f;
            fia::ImageU8 img(W, H, fia::PixelFormat::RGBA8, 0);
            const float cx0 = 0.5f * static_cast<float>(W);
            const float cy0 = 0.5f * static_cast<float>(H);
            const float rad = (90.0f + extra_angle_deg) * 0.017453292519943295f;
            const float ux = std::cos(rad), uy = std::sin(rad); // +L downward
            const float vx = -uy, vy = ux;                      // +W leftward
            const float hl = 12.5f, hw = 11.5f, t = 3.0f, border_mm = 0.22f;
            const float tan5 = std::tan(5.0f * 3.14159265f / 180.0f);
            const std::array<fia::Point2f, 4> corners = {{{-hl, -hw}, {+hl, -hw}, {-hl, +hw}, {+hl, +hw}}};
            const std::array<float, 4> mid_grays = {0.72f, 0.52f, 0.34f, 0.18f};
            const float mod_mm = 0.22f;
            const float bar_total_mm = 57.0f * mod_mm; // 12.54 mm

            for (int y = 0; y < H; ++y) {
                uint8_t* row = img.row(y);
                const float dy = static_cast<float>(y) - cy0;
                for (int x = 0; x < W; ++x) {
                    const float dx = static_cast<float>(x) - cx0;
                    const float l_mm = (dx * ux + dy * uy) / ppm_b;
                    const float w_mm = (dx * vx + dy * vy) / ppm_b;
                    // 50% matte gray sticker surround inside 33x35 mm, dark bench outside
                    const bool on_sticker = (std::abs(l_mm) <= 17.5f && std::abs(w_mm) <= 16.5f);
                    std::array<float, 3> lin = on_sticker
                        ? std::array<float, 3>{0.48f, 0.48f, 0.48f}
                        : std::array<float, 3>{0.10f, 0.11f, 0.12f};

                    // Strip centered inside 11.5 x 15.5 mm window: T at L=-1.5 mm, C at L=+3.5 mm
                    if (std::abs(l_mm) <= 7.75f && std::abs(w_mm) <= 2.25f) {
                        const float g_c = std::exp(-0.5f * std::pow((l_mm - 3.5f) / sigma_mm, 2.0f));
                        const float g_t = std::exp(-0.5f * std::pow((l_mm + 1.5f) / sigma_mm, 2.0f));
                        lin = {
                            0.74f - 0.08f * g_c - 0.036f * g_t,
                            0.74f - 0.44f * g_c - 0.198f * g_t,
                            0.73f - 0.35f * g_c - 0.1575f * g_t
                        };
                    } else if (draw_barcode && std::abs(l_mm + hl) <= 3.0f && std::abs(w_mm) <= 0.5f * bar_total_mm) {
                        // Portrait left-to-right X = -w_mm -> map [-bar_total/2..+bar_total/2] to [0..57)
                        const float x_bar = (-w_mm) + 0.5f * bar_total_mm;
                        const int mi = std::max(0, std::min(56, static_cast<int>(std::floor(x_bar / mod_mm))));
                        if (bar_mods[static_cast<size_t>(mi)] == 1) {
                            lin = {0.04f, 0.04f, 0.04f}; // Black bar directly on 50% matte gray!
                        }
                    } else {
                        for (int ci = 0; ci < 4; ++ci) {
                            const float du = l_mm - corners[static_cast<size_t>(ci)].x;
                            const float dv = w_mm - corners[static_cast<size_t>(ci)].y;
                            if (std::abs(du) <= t && std::abs(dv) <= t) {
                                if (std::abs(du) >= t - border_mm || std::abs(dv) >= t - border_mm) {
                                    lin = {0.03f, 0.03f, 0.03f};
                                } else if (dv < 0.0f) {
                                    const float edge_u = (dv + 0.5f * t) * tan5;
                                    const float refl = (du < edge_u) ? 0.05f : 0.90f;
                                    lin = {refl, refl, refl};
                                } else if (du < 0.0f) {
                                    const float gv = mid_grays[static_cast<size_t>(ci)];
                                    lin = {gv, gv, gv};
                                } else if (ci < 3) {
                                    const auto& rd = sf_cfg.red_d65_srgb[static_cast<size_t>(ci)];
                                    lin = {rd[0], rd[1], rd[2]};
                                } else {
                                    lin = {0.52f, 0.52f, 0.52f};
                                }
                                break;
                            }
                        }
                    }
                    row[x * 4 + 0] = srgbEncode(lin[0]);
                    row[x * 4 + 1] = srgbEncode(lin[1]);
                    row[x * 4 + 2] = srgbEncode(lin[2]);
                    row[x * 4 + 3] = 255;
                }
            }
            return img;
        };

        const std::string cfg_bc =
            "{\"guide_orientation\":\"portrait\",\"calibration_mode\":\"smart_fiducial\","
            "\"fiducial_rect_l_mm\":25.0,\"fiducial_rect_w_mm\":23.0,\"fiducial_square_mm\":6.0,"
            "\"local_bg_mode\":\"warrick\",\"rolling_frames\":1,\"lock_required_frames\":1}";

        // (a) Tilted +6 deg Portrait cassette with black-on-gray Code 128C "0427" -> decodes "0427" + exact T/C!
        {
            auto img_bc = renderPortraitCassetteWithBarcode(true, 6.0f);
            fia::computers::LfaComputer comp;
            std::string err;
            EXPECT_TRUE(comp.configure(cfg_bc, err));
            auto pkt = comp.compute(img_bc.view(), {1, 33.3});
            const double pk_mm = extractJsonNum(pkt.data_json, "peak_x_mm", pkt.data_json.find("\"T_A\""));
            const bool has_id = (pkt.data_json.find("\"device_id\":\"0427\"") != std::string::npos);
            std::printf("[Code 128C Device ID (+6°)] ok=%d, stable=%d, decoded_0427=%d, T_A=%.2f mm\n",
                        pkt.status.ok ? 1 : 0, pkt.status.stable ? 1 : 0, has_id ? 1 : 0, pk_mm);
            EXPECT_TRUE(pkt.status.ok);
            EXPECT_TRUE(has_id);
            EXPECT_NEAR(pk_mm, -5.0, 0.40);
        }

        // (b) Same cassette WITHOUT barcode -> returns empty device_id:"" (zero false positives!)
        {
            auto img_no = renderPortraitCassetteWithBarcode(false, 0.0f);
            fia::computers::LfaComputer comp;
            std::string err;
            EXPECT_TRUE(comp.configure(cfg_bc, err));
            auto pkt = comp.compute(img_no.view(), {1, 33.3});
            EXPECT_TRUE(pkt.status.ok);
            EXPECT_TRUE(pkt.data_json.find("\"device_id\":\"\"") != std::string::npos);
        }

        // (c) Raw-frame guide coordinates are controlled explicitly by `fiducial_guide_fill_frac`
        //     (default 0.37 = comfortable handheld working distance), emit zero text labels on corner squares,
        //     and remain strictly INVARIANT to client UI `guide_view_zoom`!
        {
            fia::ImageU8 blank(640, 960, fia::PixelFormat::RGBA8, 128);

            fia::computers::LfaComputer comp_def, comp_vz, comp_wide;
            std::string err;
            EXPECT_TRUE(comp_def.configure(
                "{\"guide_orientation\":\"portrait\",\"calibration_mode\":\"smart_fiducial\","
                "\"fiducial_rect_l_mm\":25.0,\"fiducial_rect_w_mm\":23.0,\"fiducial_square_mm\":6.0}", err));
            EXPECT_TRUE(comp_vz.configure(
                "{\"guide_orientation\":\"portrait\",\"calibration_mode\":\"smart_fiducial\","
                "\"fiducial_rect_l_mm\":25.0,\"fiducial_rect_w_mm\":23.0,\"fiducial_square_mm\":6.0,"
                "\"guide_view_zoom\":3.0}", err));
            EXPECT_TRUE(comp_wide.configure(
                "{\"guide_orientation\":\"portrait\",\"calibration_mode\":\"smart_fiducial\","
                "\"fiducial_rect_l_mm\":25.0,\"fiducial_rect_w_mm\":23.0,\"fiducial_square_mm\":6.0,"
                "\"fiducial_guide_fill_frac\":0.74}", err));

            auto p_def = comp_def.compute(blank.view(), {1, 33.3});
            auto p_vz  = comp_vz.compute(blank.view(), {1, 33.3});
            auto p_wid = comp_wide.compute(blank.view(), {1, 33.3});
            float sq_def = 0.0f, sq_vz = 0.0f, sq_wid = 0.0f;
            bool any_fid_label = false;
            for (const auto& ov : p_def.overlays) {
                if (ov.role == "guide_fid_tl") sq_def = ov.coords[2];
                if (ov.role.rfind("guide_fid_", 0) == 0 && !ov.label.empty()) any_fid_label = true;
            }
            for (const auto& ov : p_vz.overlays) if (ov.role == "guide_fid_tl") sq_vz = ov.coords[2];
            for (const auto& ov : p_wid.overlays) if (ov.role == "guide_fid_tl") sq_wid = ov.coords[2];
            EXPECT_TRUE(!any_fid_label);
            EXPECT_TRUE(sq_def > 10.0f);
            EXPECT_NEAR(sq_vz, sq_def, 1e-3);           // Strictly invariant to view zoom!
            EXPECT_NEAR(sq_def / sq_wid, 0.5, 0.01);    // Default 0.37 is exact half of old 0.74!

            // Legacy mode: raw guide tick & perimeter stay strictly invariant to view zoom
            fia::computers::LfaComputer leg1, leg2;
            EXPECT_TRUE(leg1.configure(
                "{\"guide_orientation\":\"portrait\",\"calibration_mode\":\"legacy\",\"guide_tick_norm\":0.59,\"guide_view_zoom\":1.0}", err));
            EXPECT_TRUE(leg2.configure(
                "{\"guide_orientation\":\"portrait\",\"calibration_mode\":\"legacy\",\"guide_tick_norm\":0.59,\"guide_view_zoom\":2.0}", err));
            auto lp1 = leg1.compute(blank.view(), {1, 33.3});
            auto lp2 = leg2.compute(blank.view(), {1, 33.3});
            float ty1 = 0.0f, ty2 = 0.0f, pw1 = 0.0f, pw2 = 0.0f;
            for (const auto& ov : lp1.overlays) {
                if (ov.role == "guide_tick") ty1 = ov.coords[1];
                if (ov.role == "guide_perimeter") pw1 = ov.coords[2];
            }
            for (const auto& ov : lp2.overlays) {
                if (ov.role == "guide_tick") ty2 = ov.coords[1];
                if (ov.role == "guide_perimeter") pw2 = ov.coords[2];
            }
            EXPECT_NEAR(ty1 / 959.0, 0.59, 0.01);
            EXPECT_NEAR(ty2, ty1, 1e-3);
            EXPECT_NEAR(pw2, pw1, 1e-3);
        }

        // (d) Realistic handheld smartphone distance (~9.5 px/mm -> 2.09 px/module!) + Gaussian PSF blur (sigma=0.85 px)
        //     + 5 deg tilt: upstream fiducial detection AND Code 128C "0427" decoding must both succeed cleanly!
        {
            const int W = 960, H = 1280;
            const float ppm_far = 9.5f;
            fia::ImageU8 raw_far(W, H, fia::PixelFormat::RGBA8, 0);
            const float cx0 = 0.5f * static_cast<float>(W);
            const float cy0 = 0.5f * static_cast<float>(H);
            const float rad = (90.0f + 5.0f) * 0.017453292519943295f;
            const float ux = std::cos(rad), uy = std::sin(rad);
            const float vx = -uy, vy = ux;
            const float hl = 12.5f, hw = 11.5f, t = 3.0f, border_mm = 0.22f;
            const float tan5 = std::tan(5.0f * 3.14159265f / 180.0f);
            const std::array<fia::Point2f, 4> corners = {{{-hl, -hw}, {+hl, -hw}, {-hl, +hw}, {+hl, +hw}}};
            const std::array<float, 4> mid_grays = {0.72f, 0.52f, 0.34f, 0.18f};
            const float mod_mm = 0.22f;
            const float bar_total_mm = 57.0f * mod_mm;

            for (int y = 0; y < H; ++y) {
                uint8_t* row = raw_far.row(y);
                const float dy = static_cast<float>(y) - cy0;
                for (int x = 0; x < W; ++x) {
                    const float dx = static_cast<float>(x) - cx0;
                    const float l_mm = (dx * ux + dy * uy) / ppm_far;
                    const float w_mm = (dx * vx + dy * vy) / ppm_far;
                    const bool on_sticker = (std::abs(l_mm) <= 17.5f && std::abs(w_mm) <= 16.5f);
                    std::array<float, 3> lin = on_sticker
                        ? std::array<float, 3>{0.48f, 0.48f, 0.48f}
                        : std::array<float, 3>{0.12f, 0.12f, 0.13f};
                    if (std::abs(l_mm) <= 7.75f && std::abs(w_mm) <= 2.25f) {
                        const float g_c = std::exp(-0.5f * std::pow((l_mm - 3.5f) / sigma_mm, 2.0f));
                        const float g_t = std::exp(-0.5f * std::pow((l_mm + 1.5f) / sigma_mm, 2.0f));
                        lin = {
                            0.74f - 0.08f * g_c - 0.036f * g_t,
                            0.74f - 0.44f * g_c - 0.198f * g_t,
                            0.73f - 0.35f * g_c - 0.1575f * g_t
                        };
                    } else if (std::abs(l_mm + hl) <= 3.0f && std::abs(w_mm) <= 0.5f * bar_total_mm) {
                        const float x_bar = (-w_mm) + 0.5f * bar_total_mm;
                        const int mi = std::max(0, std::min(56, static_cast<int>(std::floor(x_bar / mod_mm))));
                        if (bar_mods[static_cast<size_t>(mi)] == 1) lin = {0.05f, 0.05f, 0.05f};
                    } else {
                        for (int ci = 0; ci < 4; ++ci) {
                            const float du = l_mm - corners[static_cast<size_t>(ci)].x;
                            const float dv = w_mm - corners[static_cast<size_t>(ci)].y;
                            if (std::abs(du) <= t && std::abs(dv) <= t) {
                                if (std::abs(du) >= t - border_mm || std::abs(dv) >= t - border_mm) {
                                    lin = {0.03f, 0.03f, 0.03f};
                                } else if (dv < 0.0f) {
                                    const float edge_u = (dv + 0.5f * t) * tan5;
                                    const float refl = (du < edge_u) ? 0.05f : 0.90f;
                                    lin = {refl, refl, refl};
                                } else if (du < 0.0f) {
                                    const float gv = mid_grays[static_cast<size_t>(ci)];
                                    lin = {gv, gv, gv};
                                } else if (ci < 3) {
                                    const auto& rd = sf_cfg.red_d65_srgb[static_cast<size_t>(ci)];
                                    lin = {rd[0], rd[1], rd[2]};
                                } else {
                                    lin = {0.52f, 0.52f, 0.52f};
                                }
                                break;
                            }
                        }
                    }
                    row[x * 4 + 0] = srgbEncode(lin[0]);
                    row[x * 4 + 1] = srgbEncode(lin[1]);
                    row[x * 4 + 2] = srgbEncode(lin[2]);
                    row[x * 4 + 3] = 255;
                }
            }

            // Apply realistic smartphone lens PSF blur (separable 5-tap Gaussian, sigma ~ 0.85 px)
            const float k5[5] = {0.0625f, 0.2442f, 0.3866f, 0.2442f, 0.0625f};
            fia::ImageU8 tmp_b(W, H, fia::PixelFormat::RGBA8, 255);
            fia::ImageU8 blurred(W, H, fia::PixelFormat::RGBA8, 255);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    for (int ch = 0; ch < 3; ++ch) {
                        float acc = 0.0f;
                        for (int k = -2; k <= 2; ++k) {
                            const int xx = std::max(0, std::min(W - 1, x + k));
                            acc += k5[k + 2] * static_cast<float>(raw_far.row(y)[xx * 4 + ch]);
                        }
                        tmp_b.row(y)[x * 4 + ch] = static_cast<uint8_t>(std::max(0.0f, std::min(255.0f, std::round(acc))));
                    }
                }
            }
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    for (int ch = 0; ch < 3; ++ch) {
                        float acc = 0.0f;
                        for (int k = -2; k <= 2; ++k) {
                            const int yy = std::max(0, std::min(H - 1, y + k));
                            acc += k5[k + 2] * static_cast<float>(tmp_b.row(yy)[x * 4 + ch]);
                        }
                        blurred.row(y)[x * 4 + ch] = static_cast<uint8_t>(std::max(0.0f, std::min(255.0f, std::round(acc))));
                    }
                }
            }

            fia::computers::LfaComputer comp_far;
            std::string err;
            EXPECT_TRUE(comp_far.configure(cfg_bc, err));
            auto pkt_far = comp_far.compute(blurred.view(), {1, 33.3});
            const bool has_id_far = (pkt_far.data_json.find("\"device_id\":\"0427\"") != std::string::npos);
            std::printf("[Code 128C Handheld 9.5 px/mm + PSF Blur] ok=%d, stable=%d, decoded_0427=%d\n",
                        pkt_far.status.ok ? 1 : 0, pkt_far.status.stable ? 1 : 0, has_id_far ? 1 : 0);
            EXPECT_TRUE(pkt_far.status.ok);
            EXPECT_TRUE(pkt_far.status.stable);
            EXPECT_TRUE(has_id_far);
        }

        // (e) Black T/C tick decoys right beside the recessed window must NEVER fool detectStripByControlLine!
        {
            const int W = 960, H = 1280;
            const float ppm_t = 11.5f;
            fia::ImageU8 img_decoy(W, H, fia::PixelFormat::RGBA8, 255);
            const float cx0 = 0.5f * static_cast<float>(W);
            const float cy0 = 0.5f * static_cast<float>(H);
            for (int y = 0; y < H; ++y) {
                uint8_t* row = img_decoy.row(y);
                const float y_mm = (static_cast<float>(y) - cy0) / ppm_t;
                for (int x = 0; x < W; ++x) {
                    const float x_mm = (static_cast<float>(x) - cx0) / ppm_t;
                    std::array<float, 3> lin = {0.48f, 0.48f, 0.48f}; // 50% matte gray sticker
                    // Recessed 5.0 x 12.0 mm strip with subtle magenta Control (+3.5 mm) & Test (-1.5 mm)
                    if (std::abs(x_mm) <= 2.5f && std::abs(y_mm) <= 6.0f) {
                        const float g_c = std::exp(-0.5f * std::pow((y_mm - 3.5f) / sigma_mm, 2.0f));
                        const float g_t = std::exp(-0.5f * std::pow((y_mm + 1.5f) / sigma_mm, 2.0f));
                        lin = {
                            0.74f - 0.08f * g_c - 0.036f * g_t,
                            0.74f - 0.44f * g_c - 0.198f * g_t,
                            0.73f - 0.35f * g_c - 0.1575f * g_t
                        };
                    } else if (std::abs(x_mm) <= 4.25f && std::abs(y_mm) <= 6.0f) {
                        lin = {0.36f, 0.36f, 0.36f}; // Recessed cassette bevel floor
                    }
                    // Strong pitch-black horizontal T & C tick marks at X in [5.5, 7.8] mm, Y = -1.5 & +3.5 mm!
                    if (x_mm >= 5.5f && x_mm <= 7.8f &&
                        (std::abs(y_mm + 1.5f) <= 0.30f || std::abs(y_mm - 3.5f) <= 0.30f)) {
                        lin = {0.02f, 0.02f, 0.02f};
                    }
                    row[x * 4 + 0] = srgbEncode(lin[0]);
                    row[x * 4 + 1] = srgbEncode(lin[1]);
                    row[x * 4 + 2] = srgbEncode(lin[2]);
                    row[x * 4 + 3] = 255;
                }
            }
            fia::computers::LfaComputer comp_d;
            std::string err;
            EXPECT_TRUE(comp_d.configure(
                "{\"registration_mode\":\"guide_assisted\",\"guide_orientation\":\"portrait\","
                "\"calibration_mode\":\"legacy\",\"guide_tick_norm\":0.53,\"guide_roi_perp_frac\":0.10,"
                "\"conjugate_color\":\"magenta\",\"strip_length_mm\":11.4,\"strip_width_mm\":5.0,"
                "\"rolling_frames\":1,\"lock_required_frames\":1}", err));
            auto pkt_d = comp_d.compute(img_decoy.view(), {1, 33.3});
            const double pose_cx = extractJsonNum(pkt_d.data_json, "cx");
            std::printf("[Black T/C Tick Decoy Rejection] ok=%d, pose_cx=%.1f (true=%.1f, ticks=%.1f)\n",
                        pkt_d.status.ok ? 1 : 0, pose_cx, cx0, cx0 + 6.65 * ppm_t);
            EXPECT_TRUE(pkt_d.status.ok);
            EXPECT_NEAR(pose_cx, cx0, 12.0);
        }

        // (f) Free-Hand Misalignment (+/-18% off-center, +18 deg roll, 0.72x scale),
        //     26-deg Out-of-Plane 3D Perspective Trapezoid, 4-Frame Tier-0 Drift, & Office-Print Tolerance!
        {
            const std::array<float, 4> c_gray_lin = {0.72f, 0.52f, 0.34f, 0.18f};
            const std::array<std::array<float, 3>, 4> c_col_lin = {{
                {{0.7835f, 0.1714f, 0.1384f}},
                {{0.6240f, 0.0273f, 0.0194f}},
                {{0.2664f, 0.0075f, 0.0075f}},
                {{0.5200f, 0.5200f, 0.5200f}}
            }};
            const float hl = 12.5f, hw = 11.5f, t = 3.0f, border_mm = 0.22f;
            const float tan5 = std::tan(5.0f * 3.14159265f / 180.0f);
            const std::array<std::pair<float, float>, 4> c_pos = {{
                {-hl, -hw}, {+hl, -hw}, {-hl, +hw}, {+hl, +hw}
            }};

            // Exact 3D pinhole camera renderer of the 33x35 mm portrait SmartFiducial cassette
            auto renderCassette3D = [&](int W, int H, float off_x_frac, float off_y_frac,
                                        float scale_mult, float roll_deg, float pitch_deg,
                                        bool office_print_jitter,
                                        float strip_du_mm = 0.0f, float strip_dv_mm = 0.0f,
                                        float strip_dtheta_deg = 0.0f, bool with_barcode = true,
                                        bool bezel_decoy_shadow = false) -> fia::ImageU8 {
                fia::ImageU8 img(W, H, fia::PixelFormat::RGBA8, 255);
                const float f_px = 0.85f * static_cast<float>(H);
                const float ppm_cur = (0.37f * static_cast<float>(H) / 35.0f) * scale_mult;
                const float Z = f_px / std::max(1.0f, ppm_cur);
                const float d2r = 0.017453292519943295f;
                const float cr = std::cos(roll_deg * d2r), sr = std::sin(roll_deg * d2r);
                const float cp = std::cos(pitch_deg * d2r), sp = std::sin(pitch_deg * d2r);

                // Sheet portrait coords: X_mm = -W_metric (+right), Y_mm = +L_metric (+down)
                const float r00 = cr,       r01 = -sr * cp;
                const float r10 = sr,       r11 =  cr * cp;
                const float r20 = 0.0f,     r21 =  sp;
                const float cx_c = 0.5f * static_cast<float>(W);
                const float cy_c = 0.5f * static_cast<float>(H);
                const float tx = (off_x_frac * static_cast<float>(W)) * Z / f_px;
                const float ty = (off_y_frac * static_cast<float>(H)) * Z / f_px;

                double M[3][3] = {
                    {f_px * r00 + cx_c * r20, f_px * r01 + cx_c * r21, f_px * tx + cx_c * Z},
                    {f_px * r10 + cy_c * r20, f_px * r11 + cy_c * r21, f_px * ty + cy_c * Z},
                    {r20,                     r21,                     Z}
                };
                const double det = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1])
                                 - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0])
                                 + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
                const double id = 1.0 / det;
                double inv[3][3] = {
                    { (M[1][1]*M[2][2]-M[1][2]*M[2][1])*id, -(M[0][1]*M[2][2]-M[0][2]*M[2][1])*id,  (M[0][1]*M[1][2]-M[0][2]*M[1][1])*id},
                    {-(M[1][0]*M[2][2]-M[1][2]*M[2][0])*id,  (M[0][0]*M[2][2]-M[0][2]*M[2][0])*id, -(M[0][0]*M[1][2]-M[0][2]*M[1][0])*id},
                    { (M[1][0]*M[2][1]-M[1][1]*M[2][0])*id, -(M[0][0]*M[2][1]-M[0][1]*M[2][0])*id,  (M[0][0]*M[1][1]-M[0][1]*M[1][0])*id}
                };

                for (int y = 0; y < H; ++y) {
                    uint8_t* row = img.row(y);
                    for (int x = 0; x < W; ++x) {
                        const double w = inv[2][0] * x + inv[2][1] * y + inv[2][2];
                        const float x_sh = static_cast<float>((inv[0][0] * x + inv[0][1] * y + inv[0][2]) / w);
                        const float y_sh = static_cast<float>((inv[1][0] * x + inv[1][1] * y + inv[1][2]) / w);
                        // Map sheet (x_sh, y_sh) -> metric (u = +L downward, v = +W leftward)
                        const float u = y_sh;
                        const float v = -x_sh;

                        std::array<float, 3> lin = {0.88f, 0.88f, 0.88f}; // White paper background
                        if (std::abs(u) <= 17.5f && std::abs(v) <= 16.5f) {
                            lin = {0.50f, 0.50f, 0.50f}; // 50% matte gray sticker
                            const float cr_s = std::cos(strip_dtheta_deg * d2r);
                            const float sr_s = std::sin(strip_dtheta_deg * d2r);
                            const float u_p = (u * cr_s + (v - strip_dv_mm) * sr_s) - strip_du_mm;
                            const float v_p = -u * sr_s + (v - strip_dv_mm) * cr_s;
                            if (std::abs(u_p) <= 6.0f && std::abs(v_p) <= 2.5f) {
                                const float g_c = std::exp(-0.5f * std::pow((u_p - 3.5f) / sigma_mm, 2.0f));
                                const float g_t = std::exp(-0.5f * std::pow((u_p + 1.5f) / sigma_mm, 2.0f));
                                lin = {
                                    0.86f - 0.10f * g_c - 0.045f * g_t,
                                    0.86f - 0.52f * g_c - 0.234f * g_t,
                                    0.86f - 0.37f * g_c - 0.167f * g_t
                                };
                                if (bezel_decoy_shadow && v_p > 1.60f) {
                                    // 48-deg side cast shadow encroaching onto right 0.90 mm of strip (+1.60..+2.50 mm)
                                    const float sh = 0.48f;
                                    lin = {lin[0] * sh, lin[1] * sh, lin[2] * sh};
                                }
                            } else if (std::abs(u_p) <= 6.0f && std::abs(v_p) <= 4.25f) {
                                if (bezel_decoy_shadow && std::abs(v_p) >= 3.85f) {
                                    // Strong dark bezel AO rim at +/-4.0 mm (stronger gradient than strip edge at +/-2.5 mm!)
                                    lin = {0.06f, 0.06f, 0.06f};
                                } else {
                                    lin = {0.38f, 0.38f, 0.38f};
                                }
                            } else if (bezel_decoy_shadow && std::abs(u_p) <= 7.2f && std::abs(v_p) <= 5.5f) {
                                // Bright lit outer plastic bezel chamfer at +/-4.25..5.5 mm
                                lin = {0.66f, 0.66f, 0.66f};
                            }

                            // Top-corridor Code 128C barcode "0427"
                            if (with_barcode && std::abs(u + hl) <= 3.0f && std::abs(v) <= 7.0f) {
                                const float mod_mm = 0.22f;
                                const float total_w = 57.0f * mod_mm;
                                const float bx = -v + 0.5f * total_w;
                                if (bx >= 0.0f && bx < total_w) {
                                    const int mi = std::min(56, static_cast<int>(bx / mod_mm));
                                    if (bar_mods[static_cast<size_t>(mi)] == 1) lin = {0.03f, 0.03f, 0.03f};
                                }
                            }

                            // 4 corner SmartFiducial squares
                            for (int ci = 0; ci < 4; ++ci) {
                                const float du = u - c_pos[static_cast<size_t>(ci)].first;
                                const float dv = v - c_pos[static_cast<size_t>(ci)].second;
                                if (std::abs(du) <= t + border_mm && std::abs(dv) <= t + border_mm) {
                                    if (std::abs(du) > t || std::abs(dv) > t) {
                                        lin = {0.03f, 0.03f, 0.03f};
                                    } else if (dv < 0.0f) {
                                        const float slant_u = (0.5f - (dv + t) / t) * t * tan5;
                                        lin = (du < slant_u)
                                            ? std::array<float, 3>{0.05f, 0.05f, 0.05f}
                                            : std::array<float, 3>{0.90f, 0.90f, 0.90f};
                                    } else if (du < 0.0f) {
                                        float gv = c_gray_lin[static_cast<size_t>(ci)];
                                        // Simulate non-ideal office printer swapping G52/G34 slightly on B channel!
                                        if (office_print_jitter && ci == 1) gv = 0.32f;
                                        if (office_print_jitter && ci == 2) gv = 0.35f;
                                        lin = {gv, gv, gv};
                                    } else {
                                        lin = c_col_lin[static_cast<size_t>(ci)];
                                        if (office_print_jitter && ci < 3) {
                                            // Elevated printer gamut compression -> advisory CCM residual > 6%
                                            lin[0] = 0.04f + 0.82f * lin[0];
                                            lin[1] = 0.06f + 0.85f * lin[1];
                                            lin[2] = 0.08f + 0.85f * lin[2];
                                        }
                                    }
                                    break;
                                }
                            }
                        }
                        row[x * 4 + 0] = srgbEncode(lin[0]);
                        row[x * 4 + 1] = srgbEncode(lin[1]);
                        row[x * 4 + 2] = srgbEncode(lin[2]);
                        row[x * 4 + 3] = 255;
                    }
                }
                return img;
            };

            const std::string cfg_fh =
                "{\"registration_mode\":\"guide_assisted\",\"guide_orientation\":\"portrait\","
                "\"fiducial_guide_fill_frac\":0.37,\"calibration_mode\":\"smart_fiducial\","
                "\"control_side\":\"auto\",\"strip_length_mm\":11.4,\"strip_width_mm\":5.0,"
                "\"control_guess_norm_x\":0.81,\"fiducial_rect_l_mm\":25.0,\"fiducial_rect_w_mm\":23.0,"
                "\"fiducial_square_mm\":6.0,\"local_bg_mode\":\"warrick\",\"rolling_frames\":1,"
                "\"lock_required_frames\":1,\"compute_auc\":true}";

            // (f1) Free-hand +/-18% off-center + 18 deg roll + 0.72x scale (farther handheld)
            {
                auto img_fh = renderCassette3D(960, 1280, +0.18f, -0.16f, 0.72f, +18.0f, 0.0f, false);
                fia::computers::LfaComputer comp_fh;
                std::string err;
                EXPECT_TRUE(comp_fh.configure(cfg_fh, err));
                auto pkt = comp_fh.compute(img_fh.view(), {1, 33.3});
                const double ratio = extractJsonNum(pkt.data_json, "auc_ratio_to_control");
                const bool has_id = (pkt.data_json.find("\"device_id\":\"0427\"") != std::string::npos);
                std::printf("[FreeHand Off+18/-16%% 0.72x +18°] ok=%d, stable=%d, id=%d, ratio=%.3f (true=0.450)\n",
                            pkt.status.ok ? 1 : 0, pkt.status.stable ? 1 : 0, has_id ? 1 : 0, ratio);
                EXPECT_TRUE(pkt.status.ok);
                EXPECT_TRUE(pkt.status.stable);
                EXPECT_TRUE(has_id);
                EXPECT_NEAR(ratio, 0.45, 0.04);
            }

            // (f2) 26-deg Out-of-Plane 3D Perspective Trapezoid -> locks, tracks tilt_deg > 18°, decodes 0427!
            {
                auto img_tilt = renderCassette3D(960, 1280, -0.10f, +0.04f, 0.95f, -8.0f, 26.0f, false);
                fia::computers::LfaComputer comp_t;
                std::string err;
                EXPECT_TRUE(comp_t.configure(cfg_fh, err));
                auto pkt = comp_t.compute(img_tilt.view(), {1, 33.3});
                const double tilt = extractJsonNum(pkt.data_json, "perspective_tilt_deg");
                const double ratio = extractJsonNum(pkt.data_json, "auc_ratio_to_control");
                const bool has_id = (pkt.data_json.find("\"device_id\":\"0427\"") != std::string::npos);
                std::printf("[Perspective 26° Trapezoid] ok=%d, stable=%d, tilt=%.1f°, id=%d, ratio=%.3f\n",
                            pkt.status.ok ? 1 : 0, pkt.status.stable ? 1 : 0, tilt, has_id ? 1 : 0, ratio);
                EXPECT_TRUE(pkt.status.ok);
                EXPECT_TRUE(pkt.status.stable);
                EXPECT_TRUE(tilt > 18.0 && tilt < 36.0);
                EXPECT_TRUE(has_id);
                EXPECT_NEAR(ratio, 0.45, 0.04);
            }

            // (f3) 4-Frame Continuous Free-Hand Pan + Scale Drift via Tier-0 Temporal Tracker
            {
                fia::computers::LfaComputer comp_tr;
                std::string err;
                EXPECT_TRUE(comp_tr.configure(cfg_fh, err));
                int locked_cnt = 0;
                for (int fi = 0; fi < 4; ++fi) {
                    const float t_f = static_cast<float>(fi) / 3.0f;
                    auto img_f = renderCassette3D(960, 1280, -0.14f + 0.24f * t_f, +0.10f - 0.16f * t_f,
                                                  0.80f + 0.30f * t_f, -10.0f + 16.0f * t_f, 12.0f, false);
                    auto pkt = comp_tr.compute(img_f.view(), {static_cast<uint64_t>(fi + 1), (fi + 1) * 50.0});
                    if (pkt.status.ok && pkt.status.stable) ++locked_cnt;
                }
                std::printf("[Tier-0 4-Frame FreeHand Drift] locked=%d/4\n", locked_cnt);
                EXPECT_TRUE(locked_cnt == 4);
            }

            // (f4) Office-Printed Swatch Jitter (non-monotone G52/G34 + printer gamut compression):
            //      Must STILL lock cleanly (stable=1, fids=4) while reporting advisory consistency_ok=false!
            {
                auto img_op = renderCassette3D(960, 1280, +0.12f, -0.10f, 0.90f, +6.0f, 10.0f, true);
                fia::computers::LfaComputer comp_op;
                std::string err;
                EXPECT_TRUE(comp_op.configure(cfg_fh, err));
                auto pkt = comp_op.compute(img_op.view(), {1, 33.3});
                const bool cons_false = (pkt.data_json.find("\"fiducial_consistency_ok\":false") != std::string::npos);
                const bool glare_false = (pkt.data_json.find("\"glare_warning\":false") != std::string::npos);
                std::printf("[OfficePrint Advisory Tolerance] ok=%d, stable=%d, consistency_ok=%d, glare=%d\n",
                            pkt.status.ok ? 1 : 0, pkt.status.stable ? 1 : 0, cons_false ? 0 : 1, glare_false ? 0 : 1);
                EXPECT_TRUE(pkt.status.ok);
                EXPECT_TRUE(pkt.status.stable);
                EXPECT_TRUE(cons_false);
                EXPECT_TRUE(glare_false);
            }

            // (f5) Large Sticker Misalignment (du=+1.8 mm, dv=-1.5 mm, dtheta=+4.5 deg):
            //      Independent two-edge robust midline + Control longitudinal anchor recovers all 3 DOFs!
            {
                auto img_sh = renderCassette3D(960, 1280, +0.05f, -0.04f, 0.95f, +4.0f, 8.0f, false,
                                               +1.8f, -1.5f, +4.5f, true);
                fia::computers::LfaComputer comp_sh;
                std::string err;
                EXPECT_TRUE(comp_sh.configure(cfg_fh, err));
                auto pkt = comp_sh.compute(img_sh.view(), {1, 33.3});
                const double du = extractJsonNum(pkt.data_json, "strip_offset_u_mm");
                const double dv = extractJsonNum(pkt.data_json, "strip_offset_v_mm");
                const double dt = extractJsonNum(pkt.data_json, "strip_skew_deg");
                const double ratio = extractJsonNum(pkt.data_json, "auc_ratio_to_control");
                std::printf("[Large Sticker Shift+Skew] ok=%d, stable=%d, dU=%.2f (exp +1.77), dV=%.2f (exp -1.50), dTh=%.2f° (exp +4.50°), ratio=%.3f\n",
                            pkt.status.ok ? 1 : 0, pkt.status.stable ? 1 : 0, du, dv, dt, ratio);
                EXPECT_TRUE(pkt.status.ok);
                EXPECT_TRUE(pkt.status.stable);
                EXPECT_NEAR(du, 1.77, 0.25);
                EXPECT_NEAR(dv, -1.50, 0.25);
                EXPECT_NEAR(dt, 4.50, 0.80);
                EXPECT_NEAR(ratio, 0.45, 0.04);
            }

            // (f6) 3D Recessed-Window Parallax Sweep (0 deg -> 22 deg pitch with ~1.0 mm apparent strip shift):
            //      Sliding consensus adapts smoothly without clipping bezel walls!
            {
                fia::computers::LfaComputer comp_px;
                std::string err;
                EXPECT_TRUE(comp_px.configure(cfg_fh, err));
                int ok_cnt = 0;
                double last_du = 0.0;
                double last_ratio = 0.0;
                for (int fi = 0; fi < 10; ++fi) {
                    const float frac = static_cast<float>(fi) / 9.0f;
                    const float pitch = 22.0f * frac;
                    const float parallax_du = 1.0f * frac; // 3.0 mm recess * tan(22 deg) ~ 1.2 mm
                    auto img_p = renderCassette3D(960, 1280, 0.0f, 0.0f, 0.95f, 0.0f, pitch, false,
                                                  parallax_du, 0.25f * frac, 0.0f, true);
                    auto pkt = comp_px.compute(img_p.view(), {static_cast<uint64_t>(fi + 1), (fi + 1) * 50.0});
                    if (pkt.status.ok) ++ok_cnt;
                    last_du = extractJsonNum(pkt.data_json, "strip_offset_u_mm");
                    last_ratio = extractJsonNum(pkt.data_json, "auc_ratio_to_control");
                }
                std::printf("[3D Parallax Sweep 0->22°] ok=%d/10, final_dU=%.2f (exp ~0.9), ratio=%.3f\n",
                            ok_cnt, last_du, last_ratio);
                EXPECT_TRUE(ok_cnt == 10);
                EXPECT_TRUE(last_du > 0.55);
                EXPECT_NEAR(last_ratio, 0.45, 0.05);
            }

            // (f7) Un-Barcoded Cassette Switch (dv=+1.0 mm -> dv=-1.0 mm, no barcode):
            //      Innovation flush detects jump and re-centers within 2 frames!
            {
                fia::computers::LfaComputer comp_sw;
                std::string err;
                EXPECT_TRUE(comp_sw.configure(cfg_fh, err));
                // Settle on cassette A (dv = +1.0 mm)
                for (int fi = 0; fi < 5; ++fi) {
                    auto img_a = renderCassette3D(960, 1280, 0.0f, 0.0f, 0.95f, 0.0f, 0.0f, false,
                                                  0.0f, +1.0f, 0.0f, false);
                    auto pkt = comp_sw.compute(img_a.view(), {static_cast<uint64_t>(fi + 1), (fi + 1) * 50.0});
                    EXPECT_TRUE(pkt.status.ok);
                }
                // Switch immediately to un-barcoded cassette B (dv = -1.0 mm)
                double dv_f1 = 0.0, dv_f2 = 0.0;
                for (int fi = 0; fi < 2; ++fi) {
                    auto img_b = renderCassette3D(960, 1280, 0.0f, 0.0f, 0.95f, 0.0f, 0.0f, false,
                                                  0.0f, -1.0f, 0.0f, false);
                    auto pkt = comp_sw.compute(img_b.view(), {static_cast<uint64_t>(fi + 6), (fi + 6) * 50.0});
                    EXPECT_TRUE(pkt.status.ok);
                    const double dv = extractJsonNum(pkt.data_json, "strip_offset_v_mm");
                    if (fi == 0) dv_f1 = dv;
                    if (fi == 1) dv_f2 = dv;
                }
                std::printf("[Un-Barcoded Cassette Switch] dv_f1=%.2f (glitch-guarded), dv_f2=%.2f (exp -1.00)\n",
                            dv_f1, dv_f2);
                EXPECT_NEAR(dv_f1, +1.0, 0.25); // Frame 1 immune to single-frame glitch
                EXPECT_NEAR(dv_f2, -1.0, 0.25); // Frame 2 confirms jump & flushes consensus!
            }

            // (f8) Bezel Rim Decoy (+/-4.0 mm stronger than strip edge!) + 48 deg Cast Shadow (+1.60..+2.50 mm):
            //      Outward first-edge march MUST stop at -2.50 mm (strip edge) & +1.60 mm (shadow boundary),
            //      centering cleanly on the unshaded lit corridor (-0.45 mm) instead of jumping to bezel rim!
            {
                auto img_bz = renderCassette3D(960, 1280, +0.03f, -0.02f, 0.95f, +2.0f, 6.0f, false,
                                               0.0f, 0.0f, 0.0f, true, true);
                fia::computers::LfaComputer comp_bz;
                std::string err;
                EXPECT_TRUE(comp_bz.configure(cfg_fh, err));
                auto pkt = comp_bz.compute(img_bz.view(), {1, 33.3});
                const double dv = extractJsonNum(pkt.data_json, "strip_offset_v_mm");
                const double dt = extractJsonNum(pkt.data_json, "strip_skew_deg");
                const double ratio = extractJsonNum(pkt.data_json, "auc_ratio_to_control");
                std::printf("[Bezel Rim Decoy + Cast Shadow] ok=%d, stable=%d, dV=%.2f (exp -0.45), dTh=%.2f°, ratio=%.3f (true=0.450)\n",
                            pkt.status.ok ? 1 : 0, pkt.status.stable ? 1 : 0, dv, dt, ratio);
                EXPECT_TRUE(pkt.status.ok);
                EXPECT_TRUE(pkt.status.stable);
                EXPECT_NEAR(dv, -0.45, 0.25);
                EXPECT_NEAR(dt, 0.0, 0.60);
                EXPECT_NEAR(ratio, 0.45, 0.04);
            }
        }
    }
}

} // namespace

int main() {
    testHarshLightingExposureTiltAndZoom();
    testAllSixSimulatedVideoTrajectories();
    testFixedRoiAndHotReloadConfig();
    testRollingProfileAggregationAndDualLocalBg();
    testFiniteBetaPriorAndAssumedDirection();
    testCalibratedAucLinSmartFiducialAndGlide();
    testPortraitDefaultFlipControlSideAndFiducialAuto();

    if (g_failures == 0) {
        std::cout << "\n[PASS] All LfaComputer harsh-lighting & 6-trajectory stress tests passed!\n";
        return 0;
    }
    std::cerr << "\n[FAIL] " << g_failures << " assertion(s) failed.\n";
    return 1;
}
