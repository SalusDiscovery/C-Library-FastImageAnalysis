#include "synthetic_lfa.hpp"

#include "fia/tools/color.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/geometry.hpp"
#include "fia/tools/signal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <vector>

namespace {

int g_failures = 0;

void expectTrue(bool cond, const char* msg, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << msg << "\n";
        ++g_failures;
    }
}

#define EXPECT_TRUE(c) expectTrue((c), #c, __LINE__)

// Coarse-to-fine strip pose detector using fia::tools:
// 1. Coarse anti-aliased downsample + Otsu + 2nd moments for fast initial pose & angle (< 0.2 deg)
// 2. Full-resolution vertical-edge refinement for exact sub-pixel strip width (px_per_mm) & center Y
//    (eliminating coarse downsample quantization bias!)
fia::Pose2D detectStripPose(const fia::ImageF32& gray, float strip_width_mm) {
    float ds_scale = 1.0f;
    auto small = fia::tools::downsampleToMaxDim(gray, 240, ds_scale);
    float thresh = fia::tools::computeOtsuThreshold(small, 0.0f, 255.0f);
    auto regions = fia::tools::findConnectedRegions(small, thresh, 50, true);
    if (regions.empty()) return {};

    // Pick largest elongated region (strip aspect ratio > 2.0)
    fia::Pose2D pose;
    for (const auto& r : regions) {
        if (r.minor_length < 2.0f) continue;
        const float aspect = r.major_length / r.minor_length;
        if (aspect >= 2.5f && aspect <= 10.0f) {
            pose.valid = true;
            pose.cx = r.centroid_x / ds_scale;
            pose.cy = r.centroid_y / ds_scale;
            pose.angle_deg = r.angle_deg;
            pose.px_per_mm = (r.minor_length / ds_scale) / strip_width_mm;
            break;
        }
    }
    if (!pose.valid) return pose;

    // Full-res sub-pixel refinement of strip width & transverse center via 1D vertical cross-section
    const int probe_h = std::max(40, static_cast<int>(std::round(pose.px_per_mm * strip_width_mm * 1.8f)));
    const int probe_w = std::max(40, static_cast<int>(std::round(pose.px_per_mm * 8.0f)));
    auto probe = fia::tools::sampleOrientedPatch(gray, {pose.cx, pose.cy}, pose.angle_deg, probe_w, probe_h);
    std::vector<float> y_prof(static_cast<size_t>(probe_h), 0.0f);
    for (int y = 0; y < probe_h; ++y) {
        const float* row = probe.row(y);
        double sum = 0.0;
        for (int x = 0; x < probe_w; ++x) sum += row[x];
        y_prof[static_cast<size_t>(y)] = static_cast<float>(sum / probe_w);
    }
    const auto mm_y = std::minmax_element(y_prof.begin(), y_prof.end());
    const float mid_thresh = 0.5f * (*mm_y.first + *mm_y.second);
    const float y_top = fia::tools::findFirstUpCrossing({}, y_prof, mid_thresh, -1.0f);
    const float y_bot = fia::tools::findFirstDownCrossing({}, y_prof, mid_thresh, -1.0f);
    if (y_top >= 0.0f && y_bot > y_top + 10.0f) {
        const float exact_width_px = y_bot - y_top;
        const float y_shift = 0.5f * (y_top + y_bot) - 0.5f * static_cast<float>(probe_h - 1);
        pose.px_per_mm = exact_width_px / strip_width_mm;
        const auto refined_center = fia::tools::patchToImage(
            {0.5f * static_cast<float>(probe_w - 1), 0.5f * static_cast<float>(probe_h - 1) + y_shift},
            {pose.cx, pose.cy}, pose.angle_deg, probe_w, probe_h);
        pose.cx = refined_center.x;
        pose.cy = refined_center.y;
    }

    // Full-res sub-pixel refinement of longitudinal center via horizontal strip edge crossings
    const int probe_len = std::max(80, static_cast<int>(std::round(pose.px_per_mm * 28.0f)));
    const int probe_band = std::max(12, static_cast<int>(std::round(pose.px_per_mm * strip_width_mm * 0.5f)));
    auto hprobe = fia::tools::sampleOrientedPatch(gray, {pose.cx, pose.cy}, pose.angle_deg, probe_len, probe_band);
    std::vector<float> x_prof(static_cast<size_t>(probe_len), 0.0f);
    for (int x = 0; x < probe_len; ++x) {
        double sum = 0.0;
        for (int y = 0; y < probe_band; ++y) sum += hprobe.at(x, y);
        x_prof[static_cast<size_t>(x)] = static_cast<float>(sum / probe_band);
    }
    const float x_left = fia::tools::findFirstUpCrossing({}, x_prof, mid_thresh, -1.0f);
    const float x_right = fia::tools::findFirstDownCrossing({}, x_prof, mid_thresh, -1.0f);
    if (x_left >= 0.0f && x_right > x_left + 40.0f) {
        const float x_shift = 0.5f * (x_left + x_right) - 0.5f * static_cast<float>(probe_len - 1);
        const auto refined_center = fia::tools::patchToImage(
            {0.5f * static_cast<float>(probe_len - 1) + x_shift, 0.5f * static_cast<float>(probe_band - 1)},
            {pose.cx, pose.cy}, pose.angle_deg, probe_len, probe_band);
        pose.cx = refined_center.x;
        pose.cy = refined_center.y;
    }
    return pose;
}

// Compute baseline-subtracted 1D profile from a canonical rectified patch
std::vector<float> profileFromCanonicalPatch(const fia::ImageF32& patch) {
    const float mid_y = 0.5f * static_cast<float>(patch.height - 1);
    const float band = static_cast<float>(patch.height) * 0.6f;
    auto lp = fia::tools::extractLineProfile(
        patch, {0.0f, mid_y}, {static_cast<float>(patch.width - 1), mid_y},
        band, fia::tools::ProfileAgg::Mean);
    auto inv = fia::tools::adjustIntensity(lp.signal, 0.0f, 255.0f, 255.0f, 0.0f);
    auto als = fia::tools::baselineALS(inv, 2500.0, 0.002, 25);
    return als.corrected;
}

double computeRMSE(const std::vector<float>& a, const std::vector<float>& b, int margin = 20) {
    const int n = static_cast<int>(std::min(a.size(), b.size()));
    if (n <= 2 * margin) return 0.0;
    double ss = 0.0;
    int cnt = 0;
    for (int i = margin; i < n - margin; ++i) {
        double d = static_cast<double>(a[static_cast<size_t>(i)]) - static_cast<double>(b[static_cast<size_t>(i)]);
        ss += d * d;
        ++cnt;
    }
    return std::sqrt(ss / static_cast<double>(cnt));
}

void testTrajectorySmoothness() {
    fia::corpus::LfaPhantomSpec spec;
    auto master = fia::corpus::renderMasterLfaScene(spec);

    const fia::corpus::TrajectoryKind kinds[] = {
        fia::corpus::TrajectoryKind::SlideInAndLock,
        fia::corpus::TrajectoryKind::QuietStationaryNoise,
        fia::corpus::TrajectoryKind::FreeHandJitterHold,
        fia::corpus::TrajectoryKind::ZoomAndTiltArc,
        fia::corpus::TrajectoryKind::LightingAndGlareArc,
        fia::corpus::TrajectoryKind::FocusShakeBurst
    };

    for (auto kind : kinds) {
        auto traj = fia::corpus::generateTrajectory(kind, master, 30.0);
        EXPECT_TRUE(traj.frames.size() >= 30);

        // Verify smooth frame-to-frame motion (no random jumps!)
        float max_dtheta = 0.0f;
        float max_dscale = 0.0f;
        for (size_t i = 1; i < traj.frames.size(); ++i) {
            const auto& prev = traj.frames[i - 1];
            const auto& cur = traj.frames[i];
            if (prev.expected_phase == fia::corpus::TrajectoryPhase::Empty ||
                cur.expected_phase == fia::corpus::TrajectoryPhase::Empty) {
                continue;
            }
            max_dtheta = std::max(max_dtheta, std::abs(cur.angle_deg - prev.angle_deg));
            max_dscale = std::max(max_dscale, std::abs(cur.scale - prev.scale));
        }
        EXPECT_TRUE(max_dtheta < 4.0f);
        EXPECT_TRUE(max_dscale < 0.15f);
    }
}

void testAveragingComparisonStationaryAndFreeHand() {
    fia::corpus::LfaPhantomSpec spec;
    spec.canvas_width = 800;
    spec.canvas_height = 500;
    spec.px_per_mm = 26.0f;
    auto master = fia::corpus::renderMasterLfaScene(spec);

    // Canonical patch geometry: 20 mm length x 3.6 mm width at fixed 20 px/mm -> 400 x 72 px
    const float canon_px_per_mm = 20.0f;
    const int canon_w = 400;
    const int canon_h = 72;

    // Ground-truth clean profile from master scene
    auto master_green = fia::tools::extractChannel(master.rgba.view(), fia::tools::ChannelMode::Green);
    const float master_step = master.strip_pose.px_per_mm / canon_px_per_mm;
    auto gt_patch = fia::tools::sampleOrientedPatch(
        master_green, {master.strip_pose.cx, master.strip_pose.cy},
        0.0f, canon_w, canon_h, master_step, master_step);
    auto gt_profile = profileFromCanonicalPatch(gt_patch);

    // Test 1: Quiet Stationary Noise (Mounted Dino-Lite)
    {
        auto traj = fia::corpus::generateTrajectory(fia::corpus::TrajectoryKind::QuietStationaryNoise, master, 30.0);
        const int N = 16;
        fia::ImageF32 sum_patch(canon_w, canon_h, 0.0f);
        double single_rmse_sum = 0.0;

        for (int i = 0; i < N; ++i) {
            auto frame = fia::corpus::renderTrajectoryFrame(master, traj.frames[static_cast<size_t>(i)], 100u);
            auto gray = fia::tools::extractChannel(frame.view(), fia::tools::ChannelMode::Green);
            auto pose = detectStripPose(gray, spec.strip_width_mm);
            EXPECT_TRUE(pose.valid);
            const float step = pose.px_per_mm / canon_px_per_mm;
            auto patch = fia::tools::sampleOrientedPatch(gray, {pose.cx, pose.cy}, pose.angle_deg, canon_w, canon_h, step, step);
            auto prof = profileFromCanonicalPatch(patch);
            single_rmse_sum += computeRMSE(prof, gt_profile);
            for (size_t k = 0; k < sum_patch.size(); ++k) sum_patch.data[k] += patch.data[k];
        }
        for (float& v : sum_patch.data) v /= static_cast<float>(N);
        auto avg_prof = profileFromCanonicalPatch(sum_patch);
        const double single_rmse = single_rmse_sum / N;
        const double avg_rmse = computeRMSE(avg_prof, gt_profile);

        std::printf("\n=== Scenario A: Quiet Stationary Dwell (%d frames, CMOS noise) ===\n", N);
        std::printf("  Single Frame Mean RMSE        : %.4f\n", single_rmse);
        std::printf("  16-Frame Registered Avg RMSE  : %.4f  (%.2fx error reduction)\n", avg_rmse, single_rmse / std::max(1e-6, avg_rmse));
        EXPECT_TRUE(avg_rmse < single_rmse * 0.65);
    }

    // Test 2: Free-Hand Jitter Hold — Prove Pose-Registered Averaging Dramatically Beats Brute Averaging!
    {
        auto traj = fia::corpus::generateTrajectory(fia::corpus::TrajectoryKind::FreeHandJitterHold, master, 30.0);
        const int N = 16;

        fia::ImageF32 brute_sum_frame(spec.canvas_width, spec.canvas_height, 0.0f);
        fia::ImageF32 reg_sum_patch(canon_w, canon_h, 0.0f);
        double single_rmse_sum = 0.0;
        double max_angle_err = 0.0;

        for (int i = 0; i < N; ++i) {
            const auto& tf = traj.frames[static_cast<size_t>(i)];
            auto frame = fia::corpus::renderTrajectoryFrame(master, tf, 200u);
            auto gray = fia::tools::extractChannel(frame.view(), fia::tools::ChannelMode::Green);

            // Accumulate brute-force (unregistered) sensor frame average
            for (size_t k = 0; k < brute_sum_frame.size(); ++k) {
                brute_sum_frame.data[k] += gray.data[k];
            }

            // Detect strip pose automatically & align into canonical strip space before averaging!
            auto pose = detectStripPose(gray, spec.strip_width_mm);
            EXPECT_TRUE(pose.valid);
            max_angle_err = std::max(max_angle_err, static_cast<double>(std::abs(pose.angle_deg - tf.ground_truth_pose.angle_deg)));

            const float step = pose.px_per_mm / canon_px_per_mm;
            auto patch = fia::tools::sampleOrientedPatch(gray, {pose.cx, pose.cy}, pose.angle_deg, canon_w, canon_h, step, step);
            auto prof = profileFromCanonicalPatch(patch);
            single_rmse_sum += computeRMSE(prof, gt_profile);

            for (size_t k = 0; k < reg_sum_patch.size(); ++k) {
                reg_sum_patch.data[k] += patch.data[k];
            }
        }

        for (float& v : brute_sum_frame.data) v /= static_cast<float>(N);
        for (float& v : reg_sum_patch.data) v /= static_cast<float>(N);

        // Extract profile from brute-force averaged frame (using detected pose on blurred frame)
        auto brute_pose = detectStripPose(brute_sum_frame, spec.strip_width_mm);
        EXPECT_TRUE(brute_pose.valid);
        const float brute_step = brute_pose.px_per_mm / canon_px_per_mm;
        auto brute_patch = fia::tools::sampleOrientedPatch(
            brute_sum_frame, {brute_pose.cx, brute_pose.cy}, brute_pose.angle_deg,
            canon_w, canon_h, brute_step, brute_step);

        auto brute_prof = profileFromCanonicalPatch(brute_patch);
        auto reg_prof = profileFromCanonicalPatch(reg_sum_patch);

        // Peak heights on Control line (~x = 200 + 4*20 = 280) and Test B (~280 - 5.5*20 = 170)
        auto gt_c = fia::tools::findMaxPeakInWindow1D(gt_profile, 250, 310);
        auto brute_c = fia::tools::findMaxPeakInWindow1D(brute_prof, 250, 310);
        auto reg_c = fia::tools::findMaxPeakInWindow1D(reg_prof, 250, 310);

        auto gt_tb = fia::tools::findMaxPeakInWindow1D(gt_profile, 140, 200);
        auto brute_tb = fia::tools::findMaxPeakInWindow1D(brute_prof, 140, 200);
        auto reg_tb = fia::tools::findMaxPeakInWindow1D(reg_prof, 140, 200);

        const double single_rmse = single_rmse_sum / N;
        const double brute_rmse = computeRMSE(brute_prof, gt_profile);
        const double reg_rmse = computeRMSE(reg_prof, gt_profile);

        std::printf("\n=== Scenario B: Free-Hand Jitter Hold (%d frames, drift + tremor + roll + CMOS noise) ===\n", N);
        std::printf("  Max Auto-Detected Angle Error : %.2f deg\n", max_angle_err);
        std::printf("  Single Frame Mean RMSE        : %.4f\n", single_rmse);
        std::printf("  Brute Unregistered Avg RMSE   : %.4f  (motion-blurred!)\n", brute_rmse);
        std::printf("  Pose-Registered Avg RMSE      : %.4f  (%.2fx lower error than brute avg!)\n",
                    reg_rmse, brute_rmse / std::max(1e-6, reg_rmse));
        std::printf("  Control Peak (GT=%.1f)        : Brute=%.1f  |  Registered=%.1f\n", gt_c.value, brute_c.value, reg_c.value);
        std::printf("  Test B Peak  (GT=%.1f)        : Brute=%.1f  |  Registered=%.1f\n", gt_tb.value, brute_tb.value, reg_tb.value);

        // Assert pose-registered averaging dramatically beats brute averaging AND beats single noisy frames!
        EXPECT_TRUE(max_angle_err < 1.5);
        EXPECT_TRUE(reg_rmse < brute_rmse * 0.35);
        EXPECT_TRUE(reg_rmse < single_rmse * 0.85);
        EXPECT_TRUE(std::abs(reg_c.value - gt_c.value) < std::abs(brute_c.value - gt_c.value));
    }
}

} // namespace

int main() {
    testTrajectorySmoothness();
    testAveragingComparisonStationaryAndFreeHand();

    if (g_failures == 0) {
        std::cout << "\n[PASS] All trajectory simulator & registered-averaging tests passed!\n";
        return 0;
    }
    std::cerr << "\n[FAIL] " << g_failures << " assertion(s) failed.\n";
    return 1;
}
