#include "fia/tools/background.hpp"
#include "fia/tools/blob_snap.hpp"
#include "fia/tools/color.hpp"
#include "fia/tools/color_calib.hpp"
#include "fia/tools/computer.hpp"
#include "fia/tools/edge_snap.hpp"
#include "fia/tools/fft.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/geometry.hpp"
#include "fia/tools/math.hpp"
#include "fia/tools/morphology.hpp"
#include "fia/tools/param_checks_autogen.hpp"
#include "fia/tools/radon.hpp"
#include "fia/tools/result.hpp"
#include "fia/tools/roi.hpp"
#include "fia/tools/signal.hpp"
#include "fia/tools/symmetry.hpp"
#include "fia/tools/tie.hpp"
#include "fia/tools/types.hpp"

#include <chrono>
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

void testColorAndCropRotate() {
    fia::ImageU8 img(4, 3, fia::PixelFormat::RGBA8, 0);
    // Set pixel (x=1, y=2) to R=100, G=200, B=50, A=255
    uint8_t* p = img.row(2) + 1 * 4;
    p[0] = 100; p[1] = 200; p[2] = 50; p[3] = 255;
    // Set pixel (x=0, y=0) to R=0, G=150, B=0 (tests zero-guard in G/R!)
    uint8_t* p0 = img.row(0);
    p0[0] = 0; p0[1] = 150; p0[2] = 0; p0[3] = 255;

    auto g = fia::tools::extractChannel(img.view(), fia::tools::ChannelMode::Green);
    EXPECT_TRUE(g.width == 4 && g.height == 3);
    EXPECT_NEAR(g.at(1, 2), 200.0, 1e-5);

    auto gr = fia::tools::extractChannel(img.view(), fia::tools::ChannelMode::GreenOverRed);
    EXPECT_NEAR(gr.at(1, 2), 2.0, 1e-5);
    EXPECT_NEAR(gr.at(0, 0), 150.0, 1e-5); // safe zero-guard denom=1.0

    // Test 90 deg CW rotation: (x=1, y=2) in 4x3 -> (dx = 3-1-2 = 0, dy = 1) in 3x4
    auto g90 = fia::tools::extractChannel(img.view(), fia::tools::ChannelMode::Green, {}, 90);
    EXPECT_TRUE(g90.width == 3 && g90.height == 4);
    EXPECT_NEAR(g90.at(0, 1), 200.0, 1e-5);

    // Test area downsampling (2x2 block average)
    fia::ImageF32 hi(4, 4, 0.0f);
    hi.at(0, 0) = 10; hi.at(1, 0) = 20; hi.at(0, 1) = 30; hi.at(1, 1) = 40;
    auto lo = fia::tools::downsampleArea(hi, 2);
    EXPECT_TRUE(lo.width == 2 && lo.height == 2);
    EXPECT_NEAR(lo.at(0, 0), 25.0, 1e-5);
    EXPECT_NEAR(lo.at(1, 1), 0.0, 1e-5);
}

void testOrientedPatchAndGeometryRoundTrip() {
    // Create a 200x200 image with a crisp dark stripe tilted by +18 degrees passing through (100, 100)
    fia::ImageF32 img(200, 200, 220.0f);
    const float angle_deg = 18.0f;
    const float rad = angle_deg * 3.14159265358979323846f / 180.0f;
    const float ca = std::cos(rad);
    const float sa = std::sin(rad);

    // Draw a perpendicular stripe at u = +15 px along strip axis
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 200; ++x) {
            const float dx = static_cast<float>(x) - 100.0f;
            const float dy = static_cast<float>(y) - 100.0f;
            const float u = dx * ca + dy * sa;
            const float v = -dx * sa + dy * ca;
            if (std::abs(v) < 35.0f) {
                const float dip = 100.0f * std::exp(-0.5f * ((u - 15.0f) / 3.0f) * ((u - 15.0f) / 3.0f));
                img.at(x, y) = 220.0f - dip;
            }
        }
    }

    // Sample rectified 101x61 patch centered at (100, 100) along +18 deg
    auto patch = fia::tools::sampleOrientedPatch(img, {100.0f, 100.0f}, angle_deg, 101, 61);
    EXPECT_TRUE(patch.width == 101 && patch.height == 61);

    // The stripe at u = +15 should appear cleanly vertical at patch x = 50 + 15 = 65 across all y!
    EXPECT_NEAR(patch.at(65, 10), 120.0, 3.0);
    EXPECT_NEAR(patch.at(65, 30), 120.0, 3.0);
    EXPECT_NEAR(patch.at(65, 50), 120.0, 3.0);
    EXPECT_NEAR(patch.at(20, 30), 220.0, 1.0);

    // Verify patchToImage <-> imageToPatch exact inverse
    fia::Point2f p_in = {65.0f, 12.5f};
    fia::Point2f p_img = fia::tools::patchToImage(p_in, {100.0f, 100.0f}, angle_deg, 101, 61);
    fia::Point2f p_back = fia::tools::imageToPatch(p_img, {100.0f, 100.0f}, angle_deg, 101, 61);
    EXPECT_NEAR(p_back.x, p_in.x, 1e-4);
    EXPECT_NEAR(p_back.y, p_in.y, 1e-4);

    // Verify robust line fit with an outlier
    std::vector<fia::Point2f> pts = {
        {50.0f, 0.0f}, {51.0f, 10.0f}, {52.0f, 20.0f},
        {80.0f, 30.0f}, // gross outlier!
        {54.0f, 40.0f}, {55.0f, 50.0f}
    };
    auto fit = fia::tools::fitRobustLineXofY(pts, 2.5f);
    EXPECT_TRUE(fit.valid);
    EXPECT_NEAR(fit.slope, 0.1, 1e-3);
    EXPECT_NEAR(fit.intercept, 50.0, 1e-2);
    EXPECT_TRUE(fit.inliers == 5);
}

void testIntegralImageAndStripeFilterExactness() {
    // Compare O(1) IntegralImage stripeMatchedFilter against brute-force naive convolution on interior
    const int W = 80, H = 50;
    fia::ImageF32 img(W, H, 200.0f);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float bg = 180.0f + 0.3f * x + 0.2f * y;
            float stripe = (x >= 35 && x <= 41 && y >= 10 && y <= 40) ? -90.0f : 0.0f;
            img.at(x, y) = bg + stripe;
        }
    }

    const int sw = 7, sh = 9;
    auto fast = fia::tools::stripeMatchedFilter(img, sw, sh, true);

    const int hw = sw / 2;
    const int hh = sh / 2;
    double max_err = 0.0;
    for (int y = hh; y < H - hh; ++y) {
        for (int x = hw + sw; x < W - hw - sw; ++x) {
            double left_sum = 0.0, center_sum = 0.0, right_sum = 0.0;
            for (int ky = -hh; ky <= hh; ++ky) {
                for (int kx = -hw; kx <= hw; ++kx) {
                    left_sum += img.at(x + kx - sw, y + ky);
                    center_sum += img.at(x + kx, y + ky);
                    right_sum += img.at(x + kx + sw, y + ky);
                }
            }
            const double area = static_cast<double>(sw * sh);
            const double naive = 0.5 * (left_sum / area + right_sum / area) - (center_sum / area);
            max_err = std::max(max_err, std::abs(static_cast<double>(fast.at(x, y)) - naive));
        }
    }
    EXPECT_NEAR(max_err, 0.0, 1e-4);

    // Peak should sit right at x = 38 (center of [35..41]) with response ~90
    auto peaks = fia::tools::findLocalMaxima2D(fast, 5, 20.0f, 5);
    EXPECT_TRUE(!peaks.empty());
    EXPECT_TRUE(peaks[0].x == 38);
    EXPECT_NEAR(peaks[0].value, 90.0, 1e-3);

    // Verify single-seed BFS half-max centroid matches exact stripe center (38.0, 25.0)
    auto reg = fia::tools::measureConnectedRegionBFS(fast, peaks[0].x, peaks[0].y, peaks[0].value * 0.5f, true);
    EXPECT_TRUE(reg.valid);
    EXPECT_NEAR(reg.centroid_x, 38.0, 0.5);
    EXPECT_NEAR(reg.centroid_y, 25.0, 1.0);
}

void testConnectedRegionsOrientationAndOtsu() {
    // Draw a bright 100x20 strip rotated by -22 degrees on dark background
    fia::ImageF32 img(200, 200, 25.0f);
    const float target_angle = -22.0f;
    const float rad = target_angle * 3.14159265358979323846f / 180.0f;
    const float ca = std::cos(rad);
    const float sa = std::sin(rad);

    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 200; ++x) {
            const float dx = static_cast<float>(x) - 105.0f;
            const float dy = static_cast<float>(y) - 95.0f;
            const float u = dx * ca + dy * sa;
            const float v = -dx * sa + dy * ca;
            if (std::abs(u) <= 50.0f && std::abs(v) <= 10.0f) {
                img.at(x, y) = 215.0f;
            }
        }
    }

    float thresh = fia::tools::computeOtsuThreshold(img, 0.0f, 255.0f);
    EXPECT_TRUE(thresh > 50.0f && thresh < 190.0f);

    auto regions = fia::tools::findConnectedRegions(img, thresh, 100, true);
    EXPECT_TRUE(regions.size() == 1);
    EXPECT_NEAR(regions[0].centroid_x, 105.0, 0.5);
    EXPECT_NEAR(regions[0].centroid_y, 95.0, 0.5);
    EXPECT_NEAR(regions[0].angle_deg, target_angle, 0.6);
    EXPECT_NEAR(regions[0].major_length, 101.0, 2.5);
    EXPECT_NEAR(regions[0].minor_length, 21.0, 2.0);
}

void testPentadiagonalALSAndSignalPrimitives() {
    // Construct a 600-sample LFA-like 1D profile: curved illumination baseline + 2 Gaussian peaks
    const int N = 600;
    std::vector<float> true_bg(N);
    std::vector<float> true_sig(N);
    std::vector<float> y(N);
    for (int i = 0; i < N; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(N - 1);
        const double bg = 20.0 + 35.0 * t + 12.0 * std::sin(3.14159265 * t);
        const double p1 = 65.0 * std::exp(-0.5 * std::pow((i - 420.0) / 10.0, 2.0)); // Control
        const double p2 = 18.0 * std::exp(-0.5 * std::pow((i - 180.0) / 10.0, 2.0)); // Test
        true_bg[static_cast<size_t>(i)] = static_cast<float>(bg);
        true_sig[static_cast<size_t>(i)] = static_cast<float>(p1 + p2);
        y[static_cast<size_t>(i)] = static_cast<float>(bg + p1 + p2);
    }

    auto als = fia::tools::baselineALS(y, 1e5, 0.001, 30);
    EXPECT_TRUE(als.baseline.size() == static_cast<size_t>(N));
    EXPECT_TRUE(als.iterations > 0 && als.iterations <= 30);

    // Check recovered Control and Test peak heights against ground truth (within 1.5%)
    auto ctrl = fia::tools::findMaxPeakInWindow1D(als.corrected, 390, 450);
    auto test = fia::tools::findMaxPeakInWindow1D(als.corrected, 150, 210);
    EXPECT_TRUE(ctrl.valid && test.valid);
    EXPECT_NEAR(ctrl.sub_index, 420.0, 0.2);
    EXPECT_NEAR(test.sub_index, 180.0, 0.2);
    EXPECT_NEAR(ctrl.value, 65.0, 1.0);
    EXPECT_NEAR(test.value, 18.0, 0.8);

    // Check parabolic sub-pixel peak accuracy on a shifted fractional Gaussian peak at x = 50.35
    std::vector<float> sub_y(100);
    for (int i = 0; i < 100; ++i) {
        sub_y[static_cast<size_t>(i)] = static_cast<float>(100.0 * std::exp(-0.5 * std::pow((i - 50.35) / 4.0, 2.0)));
    }
    auto sp = fia::tools::findMaxPeakInWindow1D(sub_y, 40, 60);
    EXPECT_NEAR(sp.sub_index, 50.35, 0.03);

    // Check suppressNoise: small values below noiseLevel are strongly attenuated; large values preserved
    std::vector<float> ns_in = {0.5f, 1.0f, 2.0f, 4.0f, 20.0f, 60.0f};
    auto ns_out = fia::tools::suppressNoise(ns_in, 1, 4.0f, 5.0f);
    EXPECT_TRUE(ns_out[0] < 0.05f);              // 0.5 well below noiseLevel=4 -> strongly suppressed
    EXPECT_NEAR(ns_out[3], 4.0f, 1e-4);          // at noiseLevel=4 -> ratio=1 -> preserved
    EXPECT_NEAR(ns_out[5], 60.0f, 1e-3);         // well above noiseLevel -> linearly preserved

    // Exact dense-matrix parity verification of O(N) Pentadiagonal ALS vs explicit (W + lambda*D^T*D)z = Wx
    {
        const int M = 60;
        std::vector<float> sx(M);
        for (int i = 0; i < M; ++i) {
            sx[static_cast<size_t>(i)] = static_cast<float>(
                15.0 + 0.4 * i + 45.0 * std::exp(-0.5 * std::pow((i - 30.0) / 4.0, 2.0)));
        }
        const double lam = 500.0;
        const double p = 0.005;
        const int iters = 15;
        auto fast_als = fia::tools::baselineALS(sx, lam, p, iters);

        // Build explicit dense matrix G = D^T D and iterate identically to jbase.baselineALS
        std::vector<std::vector<double>> G(M, std::vector<double>(M, 0.0));
        for (int k = 0; k < M - 2; ++k) {
            const double row[3] = {1.0, -2.0, 1.0};
            for (int a = 0; a < 3; ++a) {
                for (int b = 0; b < 3; ++b) {
                    G[static_cast<size_t>(k + a)][static_cast<size_t>(k + b)] += lam * row[a] * row[b];
                }
            }
        }
        std::vector<double> w(M, 1.0), z(M, 0.0);
        for (int it = 0; it < iters; ++it) {
            std::vector<std::vector<double>> A = G;
            std::vector<double> b(M);
            for (int i = 0; i < M; ++i) {
                A[static_cast<size_t>(i)][static_cast<size_t>(i)] += w[static_cast<size_t>(i)];
                b[static_cast<size_t>(i)] = w[static_cast<size_t>(i)] * static_cast<double>(sx[static_cast<size_t>(i)]);
            }
            // Partial-pivot dense Gaussian elimination
            for (int col = 0; col < M; ++col) {
                int piv = col;
                for (int r = col + 1; r < M; ++r) {
                    if (std::abs(A[static_cast<size_t>(r)][static_cast<size_t>(col)]) >
                        std::abs(A[static_cast<size_t>(piv)][static_cast<size_t>(col)])) piv = r;
                }
                std::swap(A[static_cast<size_t>(col)], A[static_cast<size_t>(piv)]);
                std::swap(b[static_cast<size_t>(col)], b[static_cast<size_t>(piv)]);
                for (int r = col + 1; r < M; ++r) {
                    double f = A[static_cast<size_t>(r)][static_cast<size_t>(col)] /
                               A[static_cast<size_t>(col)][static_cast<size_t>(col)];
                    for (int c = col; c < M; ++c) {
                        A[static_cast<size_t>(r)][static_cast<size_t>(c)] -= f * A[static_cast<size_t>(col)][static_cast<size_t>(c)];
                    }
                    b[static_cast<size_t>(r)] -= f * b[static_cast<size_t>(col)];
                }
            }
            for (int r = M - 1; r >= 0; --r) {
                double sum = b[static_cast<size_t>(r)];
                for (int c = r + 1; c < M; ++c) sum -= A[static_cast<size_t>(r)][static_cast<size_t>(c)] * z[static_cast<size_t>(c)];
                z[static_cast<size_t>(r)] = sum / A[static_cast<size_t>(r)][static_cast<size_t>(r)];
            }
            for (int i = 0; i < M; ++i) {
                double xi = static_cast<double>(sx[static_cast<size_t>(i)]);
                w[static_cast<size_t>(i)] = (xi > z[static_cast<size_t>(i)]) ? p : ((xi < z[static_cast<size_t>(i)]) ? (1.0 - p) : 0.0);
            }
        }

        double max_diff = 0.0;
        for (int i = 0; i < M; ++i) {
            max_diff = std::max(max_diff, std::abs(static_cast<double>(fast_als.baseline[static_cast<size_t>(i)]) - z[static_cast<size_t>(i)]));
        }
        EXPECT_NEAR(max_diff, 0.0, 1e-4);
    }

    // Check trapezoidAUC of a unit triangle (base 10, height 2 -> area = 10)
    std::vector<float> tri(11, 0.0f);
    for (int i = 0; i <= 5; ++i) tri[static_cast<size_t>(i)] = 0.4f * i;
    for (int i = 6; i <= 10; ++i) tri[static_cast<size_t>(i)] = 0.4f * (10 - i);
    EXPECT_NEAR(fia::tools::trapezoidAUC({}, tri, 0, 10), 10.0, 1e-5);
}

void testExtendedVectorAndBackgroundTools() {
    // 1. computeRanks with ties: [10, 30, 20, 20] -> [1.0, 4.0, 2.5, 2.5]
    auto ranks = fia::tools::computeRanks({10.0f, 30.0f, 20.0f, 20.0f});
    EXPECT_NEAR(ranks[0], 1.0, 1e-5);
    EXPECT_NEAR(ranks[1], 4.0, 1e-5);
    EXPECT_NEAR(ranks[2], 2.5, 1e-5);
    EXPECT_NEAR(ranks[3], 2.5, 1e-5);

    // 2. normalizeMinMax
    auto norm = fia::tools::normalizeMinMax({10.0f, 20.0f, 30.0f});
    EXPECT_NEAR(norm[0], 0.0, 1e-5);
    EXPECT_NEAR(norm[1], 0.5, 1e-5);
    EXPECT_NEAR(norm[2], 1.0, 1e-5);

    // 3. medMAD & estimateBackgroundMAD on signal with quiet noise + giant spike
    std::vector<float> noisy(120, 0.0f);
    const float cycle5[5] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f}; // median=0, |x-med|={0,0.5,0.5,1,1} -> MAD = 0.7413
    for (int i = 0; i < 120; ++i) {
        noisy[static_cast<size_t>(i)] = cycle5[i % 5];
    }
    // Add a huge peak in the middle that should NOT corrupt estimateBackgroundMAD
    for (int i = 50; i < 70; ++i) {
        noisy[static_cast<size_t>(i)] += static_cast<float>(80.0 * std::exp(-0.5 * std::pow((i - 60.0) / 3.0, 2.0)));
    }
    auto mm = fia::tools::medMAD({1.0f, 2.0f, 3.0f, 4.0f, 5.0f});
    EXPECT_NEAR(mm.median, 3.0, 1e-5);
    EXPECT_NEAR(mm.mad, 1.4826, 1e-4);
    float bg_mad = fia::tools::estimateBackgroundMAD(noisy, 5, 7);
    EXPECT_NEAR(bg_mad, 0.7413, 0.02);

    // 4. quantileMean / quantileMedian / weightedQuantile
    EXPECT_NEAR(fia::tools::quantileMean({1.0f, 2.0f, 3.0f, 4.0f, 5.0f}, 0.5f, 1.0f), 4.0, 1e-5);
    EXPECT_NEAR(fia::tools::quantileMedian({1.0f, 2.0f, 3.0f, 4.0f, 5.0f}, 0.5f, 1.0f), 4.0, 1e-5);
    // Heavily weight value 10.0 over 100.0 -> weighted median should be close to 10.0
    float wq = fia::tools::weightedQuantile({10.0f, 100.0f}, {9.0f, 1.0f}, 0.5f);
    EXPECT_NEAR(wq, 10.0, 1e-4);

    // 5. getWeightedBG (Lower DNorm & Lower InverseRank resist high positive peaks)
    // Raw unweighted mean of skewed is 29.375; lower weighted BG strongly downweights 80 & 95
    std::vector<float> skewed = {10.0f, 10.2f, 9.8f, 10.1f, 9.9f, 10.0f, 80.0f, 95.0f};
    fia::tools::WeightedBGOptions bg_opts;
    bg_opts.bg_type = fia::tools::WeightedBGType::Lower;
    bg_opts.weight_mode = fia::tools::WeightedBGWeight::InverseRank;
    float wbg_ir_mean = fia::tools::getWeightedBG(skewed, bg_opts);
    EXPECT_TRUE(wbg_ir_mean < 18.0f && wbg_ir_mean > 9.5f);

    bg_opts.use_median_center = true;
    float wbg_ir_med = fia::tools::getWeightedBG(skewed, bg_opts);
    EXPECT_TRUE(wbg_ir_med >= 9.7f && wbg_ir_med <= 10.3f);

    bg_opts.weight_mode = fia::tools::WeightedBGWeight::DNorm;
    float wbg_dn = fia::tools::getWeightedBG(skewed, bg_opts);
    EXPECT_TRUE(wbg_dn >= 9.5f && wbg_dn <= 10.5f);

    // 6. weightedMeanSubtraction recovers flat baseline under a narrow peak
    std::vector<float> prof(200, 20.0f);
    for (int i = 0; i < 200; ++i) {
        prof[static_cast<size_t>(i)] += static_cast<float>(50.0 * std::exp(-0.5 * std::pow((i - 100.0) / 5.0, 2.0)));
    }
    auto wms = fia::tools::weightedMeanSubtraction(prof, 6.0f, 2.0f, true);
    EXPECT_TRUE(wms.corrected.size() == 200);
    EXPECT_NEAR(wms.baseline[100], 20.0, 2.0);
    EXPECT_NEAR(wms.corrected[100], 50.0, 2.0);

    // 7. Rolling suite (mean, min, max, sd, rank)
    std::vector<float> seq = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
    auto rmean = fia::tools::rollingMean1D(seq, 3, fia::tools::RollAlign::Center);
    auto rmin  = fia::tools::rollingMin1D(seq, 3, fia::tools::RollAlign::Center);
    auto rmax  = fia::tools::rollingMax1D(seq, 3, fia::tools::RollAlign::Center);
    auto rsd   = fia::tools::rollingSD1D(seq, 3, fia::tools::RollAlign::Center);
    auto rrank = fia::tools::rollingRank1D(seq, 3, fia::tools::RollAlign::Center);
    EXPECT_NEAR(rmean[2], 3.0, 1e-5);
    EXPECT_NEAR(rmin[2], 2.0, 1e-5);
    EXPECT_NEAR(rmax[2], 4.0, 1e-5);
    EXPECT_NEAR(rsd[2], 1.0, 1e-5);   // sd({2,3,4}) = 1.0
    EXPECT_NEAR(rrank[2], 2.0, 1e-5); // 3 is rank 2 in {2,3,4}

    // 8. 3-point Lagrange derivative on y = x^2 (uneven x spacing!) -> exact dy/dx = 2x
    std::vector<float> ux = {0.0f, 0.5f, 2.0f, 3.5f, 6.0f};
    std::vector<float> uy;
    for (float v : ux) uy.push_back(v * v);
    auto dy = fia::tools::derivative1D(uy, ux);
    for (size_t i = 0; i < ux.size(); ++i) {
        EXPECT_NEAR(dy[i], 2.0 * ux[i], 1e-4);
    }

    // 9. aucDiff & rollingAUCDiff (convex curve y = x^2 has chord > curve => positive aucDiff)
    std::vector<float> cvx(10);
    for (int i = 0; i < 10; ++i) cvx[static_cast<size_t>(i)] = static_cast<float>(i * i);
    EXPECT_TRUE(fia::tools::aucDiff(cvx, 0, 9) > 0.0f);
    auto rad = fia::tools::rollingAUCDiff(cvx, 5);
    EXPECT_NEAR(rad[0], 0.0, 1e-5);
    EXPECT_TRUE(rad[9] > 0.0f);

    // 10. findPeaks1D & calculatePeakAUCs on a 2-peak Gaussian signal
    std::vector<float> gx(200), gy(200);
    const double s1 = 6.0, a1 = 40.0;
    const double s2 = 6.0, a2 = 20.0;
    for (int i = 0; i < 200; ++i) {
        gx[static_cast<size_t>(i)] = static_cast<float>(i);
        gy[static_cast<size_t>(i)] = static_cast<float>(
            a1 * std::exp(-0.5 * std::pow((i - 60.0) / s1, 2.0)) +
            a2 * std::exp(-0.5 * std::pow((i - 140.0) / s2, 2.0)));
    }
    auto pks = fia::tools::calculatePeakAUCs(gx, gy, 10, 10, 0.02f, true, true);
    EXPECT_TRUE(pks.size() == 2);
    EXPECT_TRUE(pks[0].peak_index == 60 && pks[1].peak_index == 140);
    // Analytical Gaussian area = a * s * sqrt(2*pi)
    const double expected_auc1 = a1 * s1 * std::sqrt(2.0 * 3.14159265358979323846);
    const double expected_auc2 = a2 * s2 * std::sqrt(2.0 * 3.14159265358979323846);
    EXPECT_NEAR(pks[0].auc, expected_auc1, expected_auc1 * 0.03);
    EXPECT_NEAR(pks[1].auc, expected_auc2, expected_auc2 * 0.05);

    // 11. Threshold crossings (with transient spike ignored by reliable crossing)
    std::vector<float> cx = {0, 1, 2, 3, 4, 5, 6, 7};
    std::vector<float> cy = {0, 12, 2, 0, 5, 15, 20, 4};
    // First up crossing of 10 happens between x=0 (0) and x=1 (12) -> 10/12 = 0.8333
    EXPECT_NEAR(fia::tools::findFirstUpCrossing(cx, cy, 10.0f, -1.0f), 10.0 / 12.0, 1e-4);
    // Reliable up crossing requiring 2 consecutive points >= 10 skips x=1 and hits x=4..5 (5->15) -> 4.5!
    EXPECT_NEAR(fia::tools::findFirstReliableUpCrossing(cx, cy, 10.0f, 2, -1.0f), 4.5, 1e-4);
    // First down crossing of 10 happens between x=1 (12) and x=2 (2) -> 1.2
    EXPECT_NEAR(fia::tools::findFirstDownCrossing(cx, cy, 10.0f, -1.0f), 1.2, 1e-4);

    // 12. Warrick chord-window peak shoulder & AUC detection (window.auc / find.peaks parity)
    {
        // Construct a single 11-point window matching the Warrick method figure geometry:
        // Chord connects (0, 0.0) to (10, 5.0) => L(k) = 0.5 * k.
        // At k=2, L(2)=1.0, y[2]=0.95 -> below chord by a=0.05 (< precision 0.2 -> INCLUDED as x1=2)
        // At k=8, L(8)=4.0, y[8]=3.0  -> below chord by b=1.0  (> precision 0.2 -> EXCLUDED -> x2=7)
        std::vector<float> wy = {0.0f, 0.3f, 0.95f, 4.0f, 7.5f, 10.0f, 9.0f, 6.5f, 3.0f, 4.2f, 5.0f};
        auto wp = fia::tools::evalWindowAUC(wy, 0, 11, false, 0.2f);
        EXPECT_TRUE(wp.valid);
        EXPECT_TRUE(wp.x1 == 2);
        EXPECT_TRUE(wp.x2 == 7);
        EXPECT_TRUE(wp.peak_index == 5);
        EXPECT_NEAR(wp.peak_max, 10.0, 1e-4);
        EXPECT_TRUE(wp.auc_to_zero > wp.auc_above_chord);
        EXPECT_NEAR(wp.auc, wp.auc_to_zero, 1e-6);

        // Multi-peak rolling sweep on two Gaussian peaks (tall peak ranked first by AUC)
        std::vector<float> sig(160, 0.0f);
        for (int i = 0; i < 160; ++i) {
            sig[static_cast<size_t>(i)] = static_cast<float>(
                50.0 * std::exp(-0.5 * std::pow((i - 45.0) / 4.0, 2.0)) +
                20.0 * std::exp(-0.5 * std::pow((i - 110.0) / 4.0, 2.0)));
        }
        auto wpks = fia::tools::findPeaksWindowAUC(sig, 25, false, 1e-4f);
        EXPECT_TRUE(wpks.size() >= 2);
        EXPECT_TRUE(std::abs(wpks[0].peak_index - 45) <= 1);
        EXPECT_TRUE(wpks[0].x1 < wpks[0].peak_index && wpks[0].peak_index < wpks[0].x2);
        bool found_second = false;
        for (const auto& p : wpks) {
            if (std::abs(p.peak_index - 110) <= 1 && p.x1 < p.peak_index && p.peak_index < p.x2) {
                found_second = true;
                break;
            }
        }
        EXPECT_TRUE(found_second);
    }

    // 13. Student-t lookup table accuracy & Rosner Generalized ESD (0, 1, and 2 masked upper outliers)
    {
        // Exact table checks vs R qt(1 - p, df)
        EXPECT_NEAR(fia::tools::studentTQuantile(0.025f, 5), 2.5706, 0.005);
        EXPECT_NEAR(fia::tools::studentTQuantile(0.005f, 10), 3.1693, 0.005);
        EXPECT_NEAR(fia::tools::studentTQuantile(0.01f, 100), 2.364, 0.02); // 1/df interp to Normal

        // Clean 9-frame bench -> 0 outliers flagged
        std::vector<float> clean = {0.82f, 0.91f, 0.79f, 0.88f, 0.95f, 0.84f, 0.86f, 0.90f, 0.83f};
        auto r_clean = fia::tools::detectUpperOutliersESD(clean, 0.99f);
        EXPECT_TRUE(r_clean.outlier_count == 0);

        // Ultra-clean near-constant bench (floor guard prevents false positive culling!)
        std::vector<float> flat = {0.500f, 0.501f, 0.499f, 0.500f, 0.502f, 0.500f, 0.520f};
        auto r_flat = fia::tools::detectUpperOutliersESD(flat, 0.99f);
        EXPECT_TRUE(r_flat.outlier_count == 0);

        // 1 glare outlier in N = 7 -> caught cleanly
        std::vector<float> one_bad = {0.85f, 0.90f, 0.82f, 14.5f, 0.88f, 0.91f, 0.84f};
        auto r_one = fia::tools::detectUpperOutliersESD(one_bad, 0.99f);
        EXPECT_TRUE(r_one.outlier_count == 1 && r_one.is_outlier[3]);

        // 2 masked glare outliers in N = 9 -> Rosner backward scan defeats masking and catches BOTH!
        std::vector<float> two_bad = {0.85f, 13.8f, 0.82f, 0.89f, 14.2f, 0.88f, 0.91f, 0.84f, 0.86f};
        auto r_two = fia::tools::detectUpperOutliersESD(two_bad, 0.99f);
        EXPECT_TRUE(r_two.outlier_count == 2 && r_two.is_outlier[1] && r_two.is_outlier[4]);

        // Disabled (confidence = 0.0) -> 0 outliers culled
        auto r_off = fia::tools::detectUpperOutliersESD(two_bad, 0.0f);
        EXPECT_TRUE(r_off.outlier_count == 0);
    }
}

void testResultPacketJsonSerialization() {
    fia::ResultPacket pkt;
    pkt.analyzer_id = "lfa";
    pkt.analyzer_version = "0.1.0";
    pkt.frame_index = 42;
    pkt.timestamp_ms = 12345.67;
    pkt.elapsed_ms = 3.21;
    pkt.width = 1280;
    pkt.height = 960;
    pkt.status.state = fia::StatusState::Degraded;
    pkt.status.ok = false;
    pkt.status.stable = false;
    pkt.status.confidence = 0.65f;
    pkt.status.codes = {"GLARE_SATURATED", "TOO_FAR"};
    pkt.status.message = "Move closer & tilt";
    pkt.data_json = "null";
    pkt.overlays.push_back(fia::OverlayPrimitive::makeLine(10, 20, 100, 20, "control", "#ef4444", 2.0f, false, "C"));
    pkt.vectors.push_back({"sig_rel", std::vector<float>(1000, 12.345f)});

    std::string json_none = fia::toJson(pkt, fia::VectorSerializeMode::None);
    EXPECT_TRUE(json_none.find("\"schema_version\":\"1.0\"") != std::string::npos);
    EXPECT_TRUE(json_none.find("\"state\":\"degraded\"") != std::string::npos);
    EXPECT_TRUE(json_none.find("\"GLARE_SATURATED\"") != std::string::npos);
    EXPECT_TRUE(json_none.find("\"vectors\"") == std::string::npos);

    std::string json_ds = fia::toJson(pkt, fia::VectorSerializeMode::Downsampled, 20, 2);
    EXPECT_TRUE(json_ds.find("\"vectors\":{\"sig_rel\":[") != std::string::npos);
    EXPECT_TRUE(json_ds.size() < 900); // Downsampled to 20 pts is compact!
}

void testColorCalibPrimitives() {
    // 1. Exact IEC 61966-2-1 sRGB EOTF checks
    EXPECT_NEAR(fia::tools::srgbToLinear01(0.0f), 0.0, 1e-6);
    EXPECT_NEAR(fia::tools::srgbToLinear01(1.0f), 1.0, 1e-6);
    EXPECT_NEAR(fia::tools::srgbToLinear01(0.5f), 0.214041, 1e-4);
    EXPECT_NEAR(fia::tools::srgbByteToLinear01(127.5f), 0.214041, 1e-4);
    EXPECT_NEAR(fia::tools::srgbToLinear01(0.04045f), 0.04045 / 12.92, 1e-5);

    // 2. MonotonePchip1D: exact monotone inversion of a harsh synthetic Phone B S-curve + glare offset
    auto encodePhoneB = [](float lin) -> float {
        float x = std::max(0.0f, std::min(1.0f, 0.92f * lin + 0.04f));
        float g = (x <= 0.0031308f) ? (12.92f * x) : (1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f);
        // Punchy S-curve contrast boost
        float s = g + 0.08f * std::sin(2.0f * 3.14159265f * g - 3.14159265f);
        return std::max(0.0f, std::min(1.0f, s));
    };
    const std::vector<float> ref_R = {0.90f, 0.72f, 0.52f, 0.34f, 0.18f, 0.05f};
    std::vector<float> obs_x;
    for (float r : ref_R) obs_x.push_back(encodePhoneB(r));

    fia::tools::MonotonePchip1D pchip;
    EXPECT_TRUE(pchip.fit(obs_x, ref_R));
    EXPECT_TRUE(pchip.valid());
    // Must pass exactly through all 6 knots and remain strictly monotone between them
    for (size_t i = 0; i < ref_R.size(); ++i) {
        EXPECT_NEAR(pchip.eval(obs_x[i]), ref_R[i], 1e-4);
    }
    float prev_y = -1.0f;
    for (int k = 10; k <= 95; ++k) {
        float y = pchip.eval(static_cast<float>(k) * 0.01f);
        EXPECT_TRUE(y >= prev_y - 1e-5f);
        prev_y = y;
    }
    // Mid-interval accuracy check at true reflectance 0.42
    EXPECT_NEAR(pchip.eval(encodePhoneB(0.42f)), 0.42, 0.012);

    // 3. Homography3x3 projective warp accuracy
    std::array<fia::Point2f, 4> src_pts = {{{-22.5f, -6.5f}, {22.5f, -6.5f}, {-22.5f, 6.5f}, {22.5f, 6.5f}}};
    // Apply a known perspective transform: scale=15 px/mm, shift=(400,250), slight keystone
    auto trueWarp = [](fia::Point2f p) -> fia::Point2f {
        double x = p.x, y = p.y;
        double w = 1.0 + 0.0025 * x - 0.003 * y;
        return {
            static_cast<float>((400.0 + 15.0 * x + 1.2 * y) / w),
            static_cast<float>((250.0 - 0.8 * x + 14.5 * y) / w)
        };
    };
    std::array<fia::Point2f, 4> dst_pts = {
        trueWarp(src_pts[0]), trueWarp(src_pts[1]), trueWarp(src_pts[2]), trueWarp(src_pts[3])
    };
    fia::tools::Homography3x3 H;
    EXPECT_TRUE(H.solveFrom4Points(src_pts, dst_pts));
    fia::Point2f test_m = {7.3f, -2.1f};
    fia::Point2f mapped = H.map(test_m);
    fia::Point2f expected = trueWarp(test_m);
    EXPECT_NEAR(mapped.x, expected.x, 1e-3);
    EXPECT_NEAR(mapped.y, expected.y, 1e-3);

    // 4. End-to-end 2-Ink Smart Fiducial color model under harsh Phone B ISP:
    //    warm illuminant + aggressive negative off-diagonal CCM + 8% uniform flare + S-curve CRF!
    fia::tools::SmartFiducialConfig sf_cfg;
    auto simHarshPhoneB = [&](std::array<float, 3> d65_rgb) -> std::array<float, 3> {
        // Aggressive Phone B CCM (rows sum to 1.0 on neutrals, strong R->G cross-talk)
        const double r = d65_rgb[0], g = d65_rgb[1], b = d65_rgb[2];
        double cr = std::max(0.0, 1.32 * r - 0.24 * g - 0.08 * b);
        double cg = std::max(0.0, -0.26 * r + 1.54 * g - 0.28 * b);
        double cb = std::max(0.0, -0.06 * r - 0.18 * g + 1.24 * b);
        // Add 8% uniform optical flare and warm white-balance shift before S-curve CRF
        return {
            encodePhoneB(static_cast<float>(0.96 * cr + 0.08)),
            encodePhoneB(static_cast<float>(0.90 * cg + 0.08)),
            encodePhoneB(static_cast<float>(0.82 * cb + 0.08))
        };
    };

    std::array<std::array<float, 3>, 6> obs_neut;
    for (int i = 0; i < 6; ++i) {
        float r = sf_cfg.neutral_reflectances[static_cast<size_t>(i)];
        obs_neut[static_cast<size_t>(i)] = simHarshPhoneB({r, r, r});
    }
    std::array<std::array<float, 3>, 3> obs_red;
    for (int i = 0; i < 3; ++i) {
        obs_red[static_cast<size_t>(i)] = simHarshPhoneB(sf_cfg.red_d65_srgb[static_cast<size_t>(i)]);
    }

    fia::tools::SmartFiducialModel model;
    EXPECT_TRUE(fia::tools::fitSmartFiducialColorModel(obs_neut, obs_red, sf_cfg, model));
    EXPECT_TRUE(model.valid);
    EXPECT_TRUE(model.ccm_fit_rmse < 0.02f);

    // Test on an UNSEEN NanoAct Red test line reflectance (interpolated crimson between Red-L & Red-M)
    std::array<float, 3> true_nanoact = {0.72f, 0.11f, 0.09f};
    auto obs_nanoact = simHarshPhoneB(true_nanoact);
    auto cal_nanoact = model.calibrateByteRGB(obs_nanoact[0] * 255.0f, obs_nanoact[1] * 255.0f, obs_nanoact[2] * 255.0f);
    // Green channel (primary NanoAct Red quantification channel) should recover true 0.11 within 0.025!
    EXPECT_NEAR(cal_nanoact[0], true_nanoact[0], 0.03);
    EXPECT_NEAR(cal_nanoact[1], true_nanoact[1], 0.025);
    EXPECT_NEAR(cal_nanoact[2], true_nanoact[2], 0.03);

    // 5. Flow Flip 0..9 Visual Scoring Card monotonic PCHIP translation
    fia::tools::VisualScoreCard vsc;
    EXPECT_NEAR(vsc.mapLinearDropToScore(0.0f), 0.0, 1e-4);
    EXPECT_NEAR(vsc.mapLinearDropToScore(-0.05f), 0.0, 1e-4);
    EXPECT_NEAR(vsc.mapLinearDropToScore(0.1037f), 2.0, 1e-3);
    EXPECT_NEAR(vsc.mapLinearDropToScore(0.1531f), 3.0, 1e-3);
    EXPECT_NEAR(vsc.mapLinearDropToScore(0.5713f), 6.0, 1e-3);
    EXPECT_NEAR(vsc.mapLinearDropToScore(0.9877f), 9.0, 1e-3);
    EXPECT_NEAR(vsc.mapLinearDropToScore(1.10f), 9.0, 1e-4);
    // Mid-interval decimal visual score check between 2 (0.1037) and 3 (0.1531) -> ~2.3
    const float sc23 = vsc.mapLinearDropToScore(0.1185f);
    EXPECT_TRUE(sc23 > 2.2f && sc23 < 2.4f);
    // Verify strict monotonicity across entire [0..1] range
    float prev_sc = -1.0f;
    for (int k = 0; k <= 100; ++k) {
        float sc = vsc.mapLinearDropToScore(static_cast<float>(k) * 0.01f);
        EXPECT_TRUE(sc >= prev_sc - 1e-5f);
        prev_sc = sc;
    }
    EXPECT_NEAR(vsc.mapSrgbDropToScore(0.3137f), 6.0, 1e-3);
}

void testEdgeSnapAllThreeMethodsAndQuadRect() {
    using namespace fia::tools;
    constexpr float kD2R = 3.14159265358979323846f / 180.0f;

    // 1. Clean tilted edge (+14.25 px offset, +5.4 deg tilt) + stronger outer bezel decoy at +24 px!
    {
        const int W = 240, H = 160;
        fia::ImageF32 img(W, H, 210.0f);
        const float cx = 120.0f, cy = 80.0f;
        const float m_true = std::tan(5.4f * kD2R);
        const float a_near = 14.25f;
        const float a_decoy = 24.0f;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const float u = static_cast<float>(x) - cx;
                const float v = static_cast<float>(y) - cy;
                const float v_e1 = a_near + m_true * u;
                const float v_e2 = a_decoy + m_true * u;
                const float s1 = 0.5f * (1.0f + std::tanh((v - v_e1) / 1.1f));
                const float s2 = 0.5f * (1.0f + std::tanh((v - v_e2) / 1.1f));
                img.at(x, y) = 210.0f - 60.0f * s1 - 130.0f * s2;
            }
        }

        const EdgeSnapMethod methods[3] = {
            EdgeSnapMethod::OutwardPoints,
            EdgeSnapMethod::ContinuousRadonNewton,
            EdgeSnapMethod::BalloonSnake
        };
        for (auto meth : methods) {
            EdgeSnapConfig cfg;
            cfg.method = meth;
            cfg.nearest_edge = true;
            cfg.min_offset = 4.0f;
            cfg.max_offset = 34.0f;
            cfg.step_v = 0.75f;
            cfg.outer_step_lo = 1.5f;
            cfg.outer_step_hi = 4.5f;
            cfg.robust_delta = 1.2f;
            cfg.msac_inlier_tol = 1.5f;
            cfg.longitudinal_samples = 17;
            auto r = snapSingleEdge(img, {cx - 60.0f, cy}, {cx + 60.0f, cy}, +1, cfg);
            EXPECT_TRUE(r.valid);
            EXPECT_NEAR(r.offset, a_near, 0.35);
            EXPECT_NEAR(r.angle_deg, 5.4, 0.35);
        }

        // Global strongest mode (nearest_edge=false) should jump to the 2x stronger decoy at +24.0 px!
        EdgeSnapConfig cfg_glob;
        cfg_glob.method = EdgeSnapMethod::ContinuousRadonNewton;
        cfg_glob.nearest_edge = false;
        cfg_glob.min_offset = 4.0f;
        cfg_glob.max_offset = 34.0f;
        cfg_glob.step_v = 0.75f;
        cfg_glob.outer_step_lo = 1.5f;
        cfg_glob.outer_step_hi = 4.5f;
        cfg_glob.edge_saturation = 120.0f;
        auto rg = snapSingleEdge(img, {cx - 60.0f, cy}, {cx + 60.0f, cy}, +1, cfg_glob);
        EXPECT_TRUE(rg.valid);
        EXPECT_NEAR(rg.offset, a_decoy, 0.45);
    }

    // 2. Slanted C/T line blip inside membrane + endpoint corner shadow -> all 3 methods clear the blip!
    {
        const int W = 240, H = 160;
        fia::ImageF32 img(W, H, 110.0f);
        const float cx = 120.0f, cy = 80.0f;
        const float m_true = std::tan(-3.5f * kD2R);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const float u = static_cast<float>(x) - cx;
                const float v = static_cast<float>(y) - cy;
                const float vL = -16.0f + m_true * u;
                const float vR = +18.0f + m_true * u;
                const float inL = 0.5f * (1.0f + std::tanh((v - vL) / 1.0f));
                const float inR = 0.5f * (1.0f + std::tanh((vR - v) / 1.0f));
                float val = 100.0f + 120.0f * inL * inR;
                // Slanted +12 deg C-band blip at u = +22 px causing nonzero perpendicular gradient inside strip!
                const float d_band = (u - 22.0f) - 0.21f * v;
                val -= 75.0f * std::exp(-0.5f * (d_band * d_band) / (3.0f * 3.0f)) * inL * inR;
                // Endpoint corner shadow artifact at u < -50 px pulling left edge inward locally
                if (u < -50.0f && v < -10.0f) val *= 0.55f;
                img.at(x, y) = val;
            }
        }
        for (auto meth : {EdgeSnapMethod::OutwardPoints, EdgeSnapMethod::ContinuousRadonNewton, EdgeSnapMethod::BalloonSnake}) {
            EdgeSnapConfig cfg;
            cfg.method = meth;
            cfg.parallel = true;
            cfg.spatial_window = SpatialWindowMode::TukeyTaper;
            cfg.robust_mode = RobustWeightMode::Cauchy;
            cfg.min_offset = 4.0f;
            cfg.max_offset = 32.0f;
            cfg.step_v = 0.75f;
            cfg.outer_step_lo = 1.5f;
            cfg.outer_step_hi = 4.5f;
            cfg.robust_delta = 1.2f;
            cfg.msac_inlier_tol = 1.5f;
            cfg.longitudinal_samples = 17;
            auto cor = snapCorridorEdges(img, {cx - 60.0f, cy}, {cx + 60.0f, cy}, cfg);
            EXPECT_TRUE(cor.valid);
            EXPECT_TRUE(cor.parallel_constrained);
            EXPECT_NEAR(cor.left.offset, -16.0, 0.50);
            EXPECT_NEAR(cor.right.offset, +18.0, 0.50);
            EXPECT_NEAR(cor.mid_offset, +1.0, 0.40);
            EXPECT_NEAR(cor.mid_angle_deg, -3.5, 0.45);
        }
    }

    // 3. EdgeInputMode::PreFilteredEdge (custom external ridge map)
    {
        const int W = 200, H = 120;
        fia::ImageF32 ridge(W, H, 0.0f);
        const float cx = 100.0f, cy = 60.0f;
        const float m_true = std::tan(4.2f * kD2R);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const float u = static_cast<float>(x) - cx;
                const float v = static_cast<float>(y) - cy;
                const float d = v - (11.5f + m_true * u);
                ridge.at(x, y) = 45.0f * std::exp(-0.5f * d * d / (1.8f * 1.8f));
            }
        }
        EdgeSnapConfig cfg;
        cfg.method = EdgeSnapMethod::ContinuousRadonNewton;
        cfg.input_mode = EdgeInputMode::PreFilteredEdge;
        cfg.smooth_sigma_steps = 0.0f;
        cfg.min_offset = 3.0f;
        cfg.max_offset = 24.0f;
        cfg.step_v = 0.75f;
        cfg.robust_delta = 1.0f;
        cfg.longitudinal_samples = 15;
        auto r = snapSingleEdge(ridge, {cx - 50.0f, cy}, {cx + 50.0f, cy}, +1, cfg);
        EXPECT_TRUE(r.valid);
        EXPECT_NEAR(r.offset, 11.5, 0.20);
        EXPECT_NEAR(r.angle_deg, 4.2, 0.25);
    }

    // 4. 4-Corner Perspective Trapezoid via fromOutputToQuad() + warpImageHomography() + dumb snapCorridorEdges()!
    {
        const int W = 320, H = 240;
        const std::array<fia::Point2f, 4> quad = {{
            { 60.0f,  40.0f}, // TL (-12, -10 mm)
            {260.0f,  52.0f}, // TR (+12, -10 mm)
            { 42.0f, 198.0f}, // BL (-12, +10 mm)
            {284.0f, 206.0f}  // BR (+12, +10 mm)
        }};
        const std::array<fia::Point2f, 4> rect_mm = {{{-12.0f, -10.0f}, {+12.0f, -10.0f}, {-12.0f, +10.0f}, {+12.0f, +10.0f}}};
        Homography3x3 H_img2mm;
        EXPECT_TRUE(H_img2mm.solveFrom4Points(quad, rect_mm));
        fia::ImageF32 img(W, H, 95.0f);
        const float m_mm = std::tan(3.0f * kD2R);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const auto p = H_img2mm.map({static_cast<float>(x), static_cast<float>(y)});
                const float vL = -2.8f + m_mm * p.x;
                const float vR = +2.2f + m_mm * p.x;
                const float inL = 0.5f * (1.0f + std::tanh((p.y - vL) / 0.14f));
                const float inR = 0.5f * (1.0f + std::tanh((vR - p.y) / 0.14f));
                img.at(x, y) = 95.0f + 125.0f * inL * inR;
            }
        }
        // Warp to 120x100 (5 px/mm): corridor walls sit at y = 50 + (-2.8*5) = 36 and 50 + (+2.2*5) = 61
        const Homography3x3 H_out = Homography3x3::fromOutputToQuad(quad, 120, 100);
        EXPECT_TRUE(H_out.valid);
        auto crop = warpImageHomography(img, H_out, 120, 100);
        EXPECT_TRUE(crop.width == 120 && crop.height == 100);
        EXPECT_TRUE(crop.at(60, 50) > 190.0f);

        // Verify warpMaskHomography & warpLabelsHomography preserve binary/integer labels
        fia::MaskU8 raw_m(W, H, 0);
        fia::LabelImageI32 raw_l(W, H, 0);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                if (img.at(x, y) > 160.0f) { raw_m.at(x, y) = 1; raw_l.at(x, y) = 7; }
            }
        }
        auto wm = warpMaskHomography(raw_m, H_out, 120, 100);
        auto wl = warpLabelsHomography(raw_l, H_out, 120, 100);
        EXPECT_TRUE(wm.at(60, 50) == 1 && wl.at(60, 50) == 7 && wl.num_labels == 7);

        EdgeSnapConfig cfg;
        cfg.method = EdgeSnapMethod::ContinuousRadonNewton;
        cfg.parallel = true;
        cfg.min_offset = 3.0f;
        cfg.max_offset = 25.0f;
        cfg.step_v = 0.5f;
        cfg.outer_step_lo = 1.0f;
        cfg.outer_step_hi = 3.0f;
        cfg.robust_delta = 1.0f;
        cfg.longitudinal_samples = 15;
        auto cor = snapCorridorEdges(crop, {28.0f, 49.5f}, {92.0f, 49.5f}, cfg);
        EXPECT_TRUE(cor.valid);
        EXPECT_NEAR(cor.width, 25.0, 1.0);
        EXPECT_NEAR(cor.mid_angle_deg, 3.0, 0.35);
    }

    // 5. Explicit Non-Parallel Perspective Taper Validation (parallel=false vs parallel=true vs quad-rectified!)
    {
        const int W = 280, H = 180;
        // True perspective trapezoid in raw image pixels: Top wall +4.5 deg, Bottom wall -3.5 deg (8.0 deg convergence!)
        const float cx = 140.0f, cy = 90.0f;
        const float m_top = std::tan(+4.5f * kD2R);
        const float m_bot = std::tan(-3.5f * kD2R);
        fia::ImageF32 img(W, H, 85.0f);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const float u = static_cast<float>(x) - cx;
                const float v = static_cast<float>(y) - cy;
                const float vT = -20.0f + m_top * u;
                const float vB = +22.0f + m_bot * u;
                const float inT = 0.5f * (1.0f + std::tanh((v - vT) / 1.1f));
                const float inB = 0.5f * (1.0f + std::tanh((vB - v) / 1.1f));
                img.at(x, y) = 85.0f + 130.0f * inT * inB;
            }
        }
        for (auto meth : {EdgeSnapMethod::OutwardPoints, EdgeSnapMethod::ContinuousRadonNewton, EdgeSnapMethod::BalloonSnake}) {
            EdgeSnapConfig cfg_free;
            cfg_free.method = meth;
            cfg_free.parallel = false;
            cfg_free.max_non_parallel_slope = 0.30f; // Permit strong 8 deg convergence!
            cfg_free.min_offset = 5.0f;
            cfg_free.max_offset = 36.0f;
            cfg_free.step_v = 0.75f;
            cfg_free.outer_step_lo = 1.5f;
            cfg_free.outer_step_hi = 4.5f;
            cfg_free.robust_delta = 1.2f;
            cfg_free.msac_inlier_tol = 1.5f;
            cfg_free.longitudinal_samples = 17;

            auto c_free = snapCorridorEdges(img, {cx - 65.0f, cy}, {cx + 65.0f, cy}, cfg_free);
            EXPECT_TRUE(c_free.valid);
            EXPECT_TRUE(!c_free.parallel_constrained);
            EXPECT_NEAR(c_free.left.angle_deg, +4.5, 0.40);
            EXPECT_NEAR(c_free.right.angle_deg, -3.5, 0.40);
            EXPECT_NEAR(c_free.left.offset, -20.0, 0.40);
            EXPECT_NEAR(c_free.right.offset, +22.0, 0.40);

            EdgeSnapConfig cfg_par = cfg_free;
            cfg_par.parallel = true;
            auto c_par = snapCorridorEdges(img, {cx - 65.0f, cy}, {cx + 65.0f, cy}, cfg_par);
            EXPECT_TRUE(c_par.valid);
            EXPECT_TRUE(c_par.parallel_constrained);
            EXPECT_NEAR(c_par.left.slope, c_par.right.slope, 1e-5);
            // On an 8 deg taper (wider than the 1.5 px trough!), a robust M-estimator aligns flush with the
            // lower-tilt wall (-3.5 deg) rather than missing both walls at +0.5 deg!
            EXPECT_TRUE(c_par.mid_angle_deg >= -4.2f && c_par.mid_angle_deg <= +5.0f);
            EXPECT_TRUE(std::abs(c_free.left.angle_deg - c_free.right.angle_deg) > 7.0f);
        }

        // Now warp the trapezoid's 4 corners via fromOutputToQuad + warpImageHomography -> rectified walls become parallel (0 deg)!
        const std::array<fia::Point2f, 4> trap_quad = {{
            {cx - 80.0f, cy - 20.0f + m_top * (-80.0f)},
            {cx + 80.0f, cy - 20.0f + m_top * (+80.0f)},
            {cx - 80.0f, cy + 22.0f + m_bot * (-80.0f)},
            {cx + 80.0f, cy + 22.0f + m_bot * (+80.0f)}
        }};
        // Outer reference quad slightly wider than the strip so walls sit inside at +/-20 px in rectified space!
        const std::array<fia::Point2f, 4> ref_quad = {{
            {trap_quad[0].x, trap_quad[0].y - 16.0f},
            {trap_quad[1].x, trap_quad[1].y - 16.0f},
            {trap_quad[2].x, trap_quad[2].y + 16.0f},
            {trap_quad[3].x, trap_quad[3].y + 16.0f}
        }};
        const Homography3x3 H_trap = Homography3x3::fromOutputToQuad(ref_quad, 160, 74);
        auto warped_trap = warpImageHomography(img, H_trap, 160, 74);
        EdgeSnapConfig cfg_q;
        cfg_q.method = EdgeSnapMethod::ContinuousRadonNewton;
        cfg_q.parallel = true;
        cfg_q.min_offset = 5.0f;
        cfg_q.max_offset = 36.0f;
        cfg_q.step_v = 0.75f;
        cfg_q.outer_step_lo = 1.5f;
        cfg_q.outer_step_hi = 4.5f;
        cfg_q.robust_delta = 1.2f;
        cfg_q.longitudinal_samples = 17;
        auto c_rect = snapCorridorEdges(warped_trap, {20.0f, 36.5f}, {140.0f, 36.5f}, cfg_q);
        EXPECT_TRUE(c_rect.valid);
        EXPECT_NEAR(c_rect.mid_angle_deg, 0.0, 0.80);
    }

    // 6. Four-Sided Snapping: FreeQuad (8 DOF), Parallelogram (6 DOF, 14 deg shear), Rectangle (5 DOF, all 3 methods!)
    {
        const int W = 280, H = 220;
        const float cx = 140.0f, cy = 110.0f;

        // (6a) FreeQuad: all 4 sides have distinct angles (non-parallel in BOTH directions!)
        {
            const std::array<fia::Point2f, 4> true_c = {{
                {cx - 56.0f, cy - 34.0f}, // TL
                {cx + 50.0f, cy - 26.0f}, // TR (top tilted +4.3 deg)
                {cx - 48.0f, cy + 32.0f}, // BL (left tilted +6.9 deg from vertical)
                {cx + 60.0f, cy + 26.0f}  // BR (bottom tilted -3.2 deg, right tilted +10.8 deg from vertical)
            }};
            // Render smooth convex quad interior via signed half-plane distances
            auto halfPlane = [](fia::Point2f a, fia::Point2f b, float x, float y) -> float {
                const float dx = b.x - a.x, dy = b.y - a.y;
                const float len = std::hypot(dx, dy);
                return ((x - a.x) * (-dy) + (y - a.y) * dx) / len; // >0 on right-hand (+CW inside for screen coords)
            };
            fia::ImageF32 img(W, H, 80.0f);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    const float dT = halfPlane(true_c[0], true_c[1], static_cast<float>(x), static_cast<float>(y));
                    const float dR = halfPlane(true_c[1], true_c[3], static_cast<float>(x), static_cast<float>(y));
                    const float dB = halfPlane(true_c[3], true_c[2], static_cast<float>(x), static_cast<float>(y));
                    const float dL = halfPlane(true_c[2], true_c[0], static_cast<float>(x), static_cast<float>(y));
                    const float d_min = std::min({dT, dR, dB, dL});
                    img.at(x, y) = 80.0f + 135.0f * 0.5f * (1.0f + std::tanh(d_min / 1.1f));
                }
            }
            BoxGuess g;
            g.center = {cx - 5.0f, cy + 4.0f}; // Off-center interior seed!
            g.angle_deg = 0.0f;
            g.span_1 = 64.0f;
            g.span_2 = 34.0f;
            EdgeSnapConfig cfg1;
            cfg1.method = EdgeSnapMethod::ContinuousRadonNewton;
            cfg1.max_angle_deg = 14.0f;
            cfg1.angle_steps = 15;
            cfg1.min_offset = 6.0f;
            cfg1.max_offset = 50.0f;
            cfg1.step_v = 0.75f;
            cfg1.outer_step_lo = 1.5f;
            cfg1.outer_step_hi = 4.5f;
            cfg1.robust_delta = 1.2f;
            cfg1.longitudinal_samples = 15;
            EdgeSnapConfig cfg2 = cfg1;
            cfg2.max_offset = 75.0f;
            auto qres = snapQuadEdges(img, g, cfg1, &cfg2);
            EXPECT_TRUE(qres.valid);
            for (int ci = 0; ci < 4; ++ci) {
                EXPECT_NEAR(qres.corners_img[static_cast<size_t>(ci)].x, true_c[static_cast<size_t>(ci)].x, 0.85);
                EXPECT_NEAR(qres.corners_img[static_cast<size_t>(ci)].y, true_c[static_cast<size_t>(ci)].y, 0.85);
            }
        }

        // (6b) Parallelogram (6 DOF): Axis 1 at +3.0 deg, Axis 2 sheared +14.0 deg (107 deg total, NOT 90 deg!)
        {
            const float a1 = 3.0f * kD2R;
            const float a2 = (90.0f + 3.0f + 14.0f) * kD2R; // 107 deg!
            const fia::Point2f e1 = {50.0f * std::cos(a1), 50.0f * std::sin(a1)};
            const fia::Point2f e2 = {28.0f * std::cos(a2), 28.0f * std::sin(a2)};
            const std::array<fia::Point2f, 4> true_p = {{
                {cx - e1.x - e2.x, cy - e1.y - e2.y},
                {cx + e1.x - e2.x, cy + e1.y - e2.y},
                {cx - e1.x + e2.x, cy - e1.y + e2.y},
                {cx + e1.x + e2.x, cy + e1.y + e2.y}
            }};
            auto halfPlane = [](fia::Point2f a, fia::Point2f b, float x, float y) -> float {
                const float dx = b.x - a.x, dy = b.y - a.y;
                const float len = std::hypot(dx, dy);
                return ((x - a.x) * (-dy) + (y - a.y) * dx) / len;
            };
            fia::ImageF32 img(W, H, 85.0f);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    const float dT = halfPlane(true_p[0], true_p[1], static_cast<float>(x), static_cast<float>(y));
                    const float dR = halfPlane(true_p[1], true_p[3], static_cast<float>(x), static_cast<float>(y));
                    const float dB = halfPlane(true_p[3], true_p[2], static_cast<float>(x), static_cast<float>(y));
                    const float dL = halfPlane(true_p[2], true_p[0], static_cast<float>(x), static_cast<float>(y));
                    const float d_min = std::min({dT, dR, dB, dL});
                    img.at(x, y) = 85.0f + 130.0f * 0.5f * (1.0f + std::tanh(d_min / 1.1f));
                }
            }
            BoxGuess g;
            g.center = {cx + 6.0f, cy - 4.0f}; // Off-center interior seed!
            g.angle_deg = 0.0f;
            g.skew_deg = 10.0f; // Coarse initial skew guess (4 deg off true 14 deg!)
            g.span_1 = 64.0f;
            g.span_2 = 34.0f;
            EdgeSnapConfig cfg1;
            cfg1.method = EdgeSnapMethod::ContinuousRadonNewton;
            cfg1.max_angle_deg = 12.0f;
            cfg1.angle_steps = 13;
            cfg1.min_offset = 5.0f;
            cfg1.max_offset = 45.0f;
            cfg1.step_v = 0.75f;
            cfg1.outer_step_lo = 1.5f;
            cfg1.outer_step_hi = 4.5f;
            cfg1.robust_delta = 1.2f;
            cfg1.longitudinal_samples = 15;
            EdgeSnapConfig cfg2 = cfg1;
            cfg2.max_offset = 70.0f;
            auto pres = snapParallelogramEdges(img, g, cfg1, &cfg2);
            EXPECT_TRUE(pres.valid);
            EXPECT_NEAR(pres.top.slope, pres.bottom.slope, 1e-5);
            EXPECT_NEAR(pres.left.slope, pres.right.slope, 1e-5);
            EXPECT_NEAR(pres.angle_axis1_deg, 3.0, 0.35);
            EXPECT_NEAR(pres.angle_axis2_deg, 107.0, 0.35);
            for (int ci = 0; ci < 4; ++ci) {
                EXPECT_NEAR(pres.corners_img[static_cast<size_t>(ci)].x, true_p[static_cast<size_t>(ci)].x, 0.65);
                EXPECT_NEAR(pres.corners_img[static_cast<size_t>(ci)].y, true_p[static_cast<size_t>(ci)].y, 0.65);
            }
        }

        // (6c) Rectangle (5 DOF): 92x54 px rotated +5.2 deg, off-center seed (-7, +5) px, all 3 methods!
        {
            const float ang = 5.2f * kD2R;
            const float ca = std::cos(ang), sa = std::sin(ang);
            const float hl = 46.0f, hw = 27.0f;
            fia::ImageF32 img(W, H, 90.0f);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    const float dx = static_cast<float>(x) - cx;
                    const float dy = static_cast<float>(y) - cy;
                    const float lu =  dx * ca + dy * sa;
                    const float lv = -dx * sa + dy * ca;
                    const float d_min = std::min(hl - std::abs(lu), hw - std::abs(lv));
                    img.at(x, y) = 90.0f + 125.0f * 0.5f * (1.0f + std::tanh(d_min / 1.1f));
                }
            }
            BoxGuess g;
            g.center = {cx - 7.0f, cy + 5.0f}; // Off-center interior seed!
            g.angle_deg = 0.0f;
            g.span_1 = 56.0f;
            g.span_2 = 30.0f;
            for (auto meth : {EdgeSnapMethod::OutwardPoints, EdgeSnapMethod::ContinuousRadonNewton, EdgeSnapMethod::BalloonSnake}) {
                EdgeSnapConfig cfg1;
                cfg1.method = meth;
                cfg1.max_angle_deg = 10.0f;
                cfg1.angle_steps = 11;
                cfg1.min_offset = 5.0f;
                cfg1.max_offset = 45.0f;
                cfg1.step_v = 0.75f;
                cfg1.outer_step_lo = 1.5f;
                cfg1.outer_step_hi = 4.5f;
                cfg1.robust_delta = 1.2f;
                cfg1.msac_inlier_tol = 1.5f;
                cfg1.longitudinal_samples = 15;
                EdgeSnapConfig cfg2 = cfg1;
                cfg2.max_offset = 68.0f;
                auto rres = snapRectangleEdges(img, g, cfg1, &cfg2);
                EXPECT_TRUE(rres.valid);
                // Strictly parallel opposite pairs & strictly perpendicular adjacent pairs!
                EXPECT_NEAR(rres.top.slope, rres.bottom.slope, 1e-5);
                EXPECT_NEAR(rres.left.slope, rres.right.slope, 1e-5);
                EXPECT_NEAR(rres.top.slope, rres.left.slope, 1e-5);
                EXPECT_NEAR(rres.angle_axis2_deg - rres.angle_axis1_deg, 90.0, 0.05);
                EXPECT_NEAR(rres.angle_axis1_deg, 5.2, 0.30);
                EXPECT_NEAR(rres.length_axis1, 92.0, 0.60);
                EXPECT_NEAR(rres.width_axis2, 54.0, 0.60);
                EXPECT_NEAR(rres.center_img.x, cx, 0.45);
                EXPECT_NEAR(rres.center_img.y, cy, 0.45);
            }

            // (6d) Direct Rect bounding-box guess & 4-point polygon guess (fromQuad / fromPolygonCW)!
            {
                EdgeSnapConfig cfg1;
                cfg1.method = EdgeSnapMethod::ContinuousRadonNewton;
                cfg1.max_angle_deg = 10.0f;
                cfg1.angle_steps = 11;
                cfg1.min_offset = 5.0f;
                cfg1.max_offset = 45.0f;
                cfg1.step_v = 0.75f;
                cfg1.outer_step_lo = 1.5f;
                cfg1.outer_step_hi = 4.5f;
                cfg1.robust_delta = 1.2f;
                cfg1.longitudinal_samples = 15;
                EdgeSnapConfig cfg2 = cfg1;
                cfg2.max_offset = 68.0f;

                // Sloppy thresholded ROI bounding box shifted slightly off true center
                const fia::Rect sloppy_roi = {static_cast<int>(cx - 42), static_cast<int>(cy - 22), 80, 48};
                auto from_roi = snapRectangleEdges(img, sloppy_roi, cfg1, &cfg2);
                EXPECT_TRUE(from_roi.valid);
                EXPECT_NEAR(from_roi.angle_axis1_deg, 5.2, 0.30);
                EXPECT_NEAR(from_roi.length_axis1, 92.0, 0.60);
                EXPECT_NEAR(from_roi.width_axis2, 54.0, 0.60);

                // Sloppy 4-point polygon guess (CW perimeter order -> fromPolygonCW, and [TL,TR,BL,BR] overload)
                const std::array<fia::Point2f, 4> sloppy_poly_cw = {{
                    {cx - 40.0f, cy - 26.0f}, // TL
                    {cx + 42.0f, cy - 20.0f}, // TR
                    {cx + 38.0f, cy + 28.0f}, // BR
                    {cx - 44.0f, cy + 20.0f}  // BL
                }};
                auto g_cw = BoxGuess::fromPolygonCW(sloppy_poly_cw);
                auto from_cw = snapRectangleEdges(img, g_cw, cfg1, &cfg2);
                EXPECT_TRUE(from_cw.valid);
                EXPECT_NEAR(from_cw.angle_axis1_deg, 5.2, 0.30);
                EXPECT_NEAR(from_cw.length_axis1, 92.0, 0.60);

                const std::array<fia::Point2f, 4> sloppy_quad = {
                    sloppy_poly_cw[0], sloppy_poly_cw[1], sloppy_poly_cw[3], sloppy_poly_cw[2]
                };
                auto from_quad = snapRectangleEdges(img, sloppy_quad, cfg1, &cfg2);
                EXPECT_TRUE(from_quad.valid);
                EXPECT_NEAR(from_quad.angle_axis1_deg, 5.2, 0.30);
                EXPECT_NEAR(from_quad.width_axis2, 54.0, 0.60);
            }
        }
    }
}

void testBlobSnapClosedSplinesAndTargetShapes() {
    using namespace fia::tools;
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kD2R = kPi / 180.0f;

    // Helper: deterministic pseudo-noise for reproducible synthetic tests
    auto hashNoise = [](int x, int y, int seed_id) -> float {
        uint32_t h = static_cast<uint32_t>(x * 374761393 + y * 668265263 + seed_id * 1442695041);
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= (h >> 16);
        return (static_cast<float>(h & 0xFFFFu) / 32767.5f) - 1.0f; // [-1, 1]
    };

    // 1. Exact O(K) periodic cubic B-spline interpolation (zero shrinkage check)
    {
        const int K = 16;
        const float R = 35.0f;
        std::vector<fia::Point2f> Q(static_cast<size_t>(K));
        for (int k = 0; k < K; ++k) {
            const float th = 2.0f * kPi * static_cast<float>(k) / static_cast<float>(K);
            Q[static_cast<size_t>(k)] = {100.0f + R * std::cos(th), 100.0f + R * std::sin(th)};
        }
        auto P = interpolateClosedBSpline(Q);
        std::vector<fia::Point2f> eval_pts;
        std::vector<float> eval_k;
        evaluateClosedBSpline(P, 1, eval_pts, nullptr, &eval_k);
        EXPECT_TRUE(eval_pts.size() == Q.size());
        for (size_t k = 0; k < Q.size(); ++k) {
            EXPECT_NEAR(eval_pts[k].x, Q[k].x, 1e-4);
            EXPECT_NEAR(eval_pts[k].y, Q[k].y, 1e-4);
            // Positive curvature ~ +1/R on positive-area circle
            EXPECT_NEAR(eval_k[k], 1.0 / R, 0.004);
        }
    }

    // 2. Circular Droplet: off-center seed + illumination ramp + Gaussian noise + nearby neighbor decoy
    {
        const int W = 200, H = 200;
        const float cx = 92.0f, cy = 98.0f, R = 34.0f;
        const float nx = 162.0f, ny = 98.0f, nR = 26.0f; // 10 px gap to neighbor droplet!
        fia::ImageF32 img(W, H, 0.0f);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const float ramp = 0.12f * (static_cast<float>(x) - 100.0f) - 0.08f * (static_cast<float>(y) - 100.0f);
                const float d1 = R - std::hypot(static_cast<float>(x) - cx, static_cast<float>(y) - cy);
                const float d2 = nR - std::hypot(static_cast<float>(x) - nx, static_cast<float>(y) - ny);
                const float fg = std::max(0.5f * (1.0f + std::tanh(d1 / 1.1f)),
                                          0.5f * (1.0f + std::tanh(d2 / 1.1f)));
                img.at(x, y) = 75.0f + ramp + 135.0f * fg + 4.0f * hashNoise(x, y, 11);
            }
        }
        BlobSnapConfig cfg;
        cfg.handle_spacing = 12.0f;
        cfg.polarity = EdgePolarity::StartLight;
        auto res = snapBlobFromSeed(img, {cx - 10.0f, cy + 8.0f}, cfg);
        EXPECT_TRUE(res.valid);
        EXPECT_NEAR(res.centroid_rect.x, cx, 0.40);
        EXPECT_NEAR(res.centroid_rect.y, cy, 0.40);
        const float true_area = kPi * R * R;
        EXPECT_NEAR(res.area, true_area, 0.025 * true_area);
        EXPECT_TRUE(res.circularity > 0.98f);

        // Verify SeedCircle init converges to the same droplet!
        BlobSnapConfig cfg_sc = cfg;
        cfg_sc.init_mode = BlobInitMode::SeedCircle;
        auto res_sc = snapBlobFromSeed(img, {cx - 6.0f, cy + 5.0f}, cfg_sc);
        EXPECT_TRUE(res_sc.valid);
        EXPECT_NEAR(res_sc.centroid_rect.x, cx, 0.55);
        EXPECT_NEAR(res_sc.area, true_area, 0.03 * true_area);
    }

    // 3. Asymmetric Tube-Wall Bead Packet ("Asymmetric Football") with granular bead texture + outer tube rim
    {
        const int W = 240, H = 240;
        const float tcx = 120.0f, tcy = 120.0f, R_tube = 82.0f;
        // Outer arc: inside circle centered at (tcx, tcy) radius R_tube
        // Inner bulging boundary: inside shifted circle centered at (tcx + 56, tcy - 8) radius 58 -> asymmetric football!
        const float icx = tcx + 56.0f, icy = tcy - 8.0f, R_in = 58.0f;
        fia::ImageF32 img(W, H, 0.0f);
        double true_area = 0.0;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const float r_tube = std::hypot(static_cast<float>(x) - tcx, static_cast<float>(y) - tcy);
                const float r_in = std::hypot(static_cast<float>(x) - icx, static_cast<float>(y) - icy);
                const float d_pkt = std::min(R_tube - r_tube, R_in - r_in);
                if (d_pkt >= 0.0f) true_area += 1.0;
                const float inside = 0.5f * (1.0f + std::tanh(d_pkt / 1.15f));
                // Granular bead-pack texture inside the dark packet + outer tube-wall ring decoy at R_tube + 9
                const float beads = 12.0f * std::sin(0.95f * static_cast<float>(x)) *
                                    std::cos(0.95f * static_cast<float>(y)) +
                                    5.5f * hashNoise(x, y, 23);
                const float rim = 55.0f * std::exp(-0.5f * ((r_tube - (R_tube + 9.0f)) / 1.8f) *
                                                           ((r_tube - (R_tube + 9.0f)) / 1.8f));
                const float bg = 205.0f - rim + 3.0f * hashNoise(x, y, 29);
                const float pkt = 62.0f + beads;
                img.at(x, y) = bg * (1.0f - inside) + pkt * inside;
            }
        }
        const fia::Point2f seed = {tcx + 68.0f, tcy - 4.0f};
        for (auto mode : {SplineRedistributeMode::UniformPhaseLocked,
                          SplineRedistributeMode::CurvatureWeighted,
                          SplineRedistributeMode::MaxCurvatureAnchored}) {
            BlobSnapConfig cfg;
            cfg.handle_spacing = 12.0f;
            cfg.redistribute_mode = mode;
            cfg.curvature_weight = 0.85f;
            cfg.polarity = EdgePolarity::StartDark; // start on dark bead packet -> lighter tube lumen
            cfg.seed_sample_radius = 6.0f;
            auto res = snapBlobFromSeed(img, seed, cfg);
            EXPECT_TRUE(res.valid);
            EXPECT_NEAR(res.area, true_area, 0.08 * true_area);
        }
    }

    // 4. Annular "Sector" (Pie slice with inner & outer radius): moderate (65 deg) AND wide non-star-convex (135 deg)
    {
        auto renderAnnularSector = [&](int W, int H, float ocx, float ocy,
                                       float r_in, float r_out, float th0_deg, float th1_deg,
                                       double& out_area) -> fia::ImageF32 {
            fia::ImageF32 img(W, H, 0.0f);
            out_area = 0.0;
            const float th0 = th0_deg * kD2R;
            const float th1 = th1_deg * kD2R;
            const float th_mid = 0.5f * (th0 + th1);
            const float th_half = 0.5f * (th1 - th0);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    const float dx = static_cast<float>(x) - ocx;
                    const float dy = static_cast<float>(y) - ocy;
                    const float r = std::hypot(dx, dy);
                    float dth = std::atan2(dy, dx) - th_mid;
                    while (dth >  kPi) dth -= 2.0f * kPi;
                    while (dth < -kPi) dth += 2.0f * kPi;
                    // Signed distance inside annular sector (positive inside)
                    const float d_rad = std::min(r - r_in, r_out - r);
                    const float d_ang = (th_half - std::abs(dth)) * std::max(r, 1.0f);
                    const float sdf = std::min(d_rad, d_ang);
                    if (sdf >= 0.0f) out_area += 1.0;
                    const float fg = 0.5f * (1.0f + std::tanh(sdf / 1.05f));
                    img.at(x, y) = 65.0f + 145.0f * fg + 3.5f * hashNoise(x, y, 41);
                }
            }
            return img;
        };

        // 4a. Moderate 65-degree annular sector
        double area65 = 0.0;
        auto img65 = renderAnnularSector(220, 220, 110.0f, 135.0f, 34.0f, 82.0f, -122.5f, -57.5f, area65);
        BlobSnapConfig cfg;
        cfg.handle_spacing = 10.0f;
        cfg.polarity = EdgePolarity::StartLight;
        auto r65 = snapBlobFromSeed(img65, {110.0f, 135.0f - 58.0f}, cfg);
        EXPECT_TRUE(r65.valid);
        EXPECT_NEAR(r65.area, area65, 0.045 * area65);

        // 4b. Wide 135-degree NON-STAR-CONVEX annular sector seeded near the left arm (inner circle occludes right arm!)
        double area135 = 0.0;
        auto img135 = renderAnnularSector(240, 240, 120.0f, 145.0f, 38.0f, 84.0f, -157.5f, -22.5f, area135);
        const float seed_th = -132.0f * kD2R; // Far left arm!
        const fia::Point2f seed135 = {120.0f + 61.0f * std::cos(seed_th),
                                      145.0f + 61.0f * std::sin(seed_th)};
        BlobSnapConfig cfg135 = cfg;
        cfg135.handle_spacing = 11.0f;
        cfg135.max_outer_iters = 28;
        auto r135 = snapBlobFromSeed(img135, seed135, cfg135);
        EXPECT_TRUE(r135.valid);
        EXPECT_NEAR(r135.area, area135, 0.06 * area135);
    }

    // 5. Perspective-tilted droplet via fromOutputToQuad + warpImageHomography + dumb snapBlobFromSeed (and [0..1] scale check!)
    {
        const int W = 220, H = 220;
        const std::array<fia::Point2f, 4> quad = {{
            {42.0f,  35.0f}, {182.0f,  48.0f},
            {28.0f, 185.0f}, {194.0f, 172.0f}
        }};
        // Compute inverse via solveFrom4Points so we can render an exact circle R=24 at (54, 47) in 101x101 rectified coords
        const std::array<fia::Point2f, 4> out_corners = {{
            {0.0f, 0.0f}, {100.0f, 0.0f}, {0.0f, 100.0f}, {100.0f, 100.0f}
        }};
        Homography3x3 H_inv;
        EXPECT_TRUE(H_inv.solveFrom4Points(quad, out_corners));
        fia::ImageF32 img(W, H, 60.0f);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const fia::Point2f pr = H_inv.map({static_cast<float>(x), static_cast<float>(y)});
                const float d = 24.0f - std::hypot(pr.x - 54.0f, pr.y - 47.0f);
                img.at(x, y) = 60.0f + 150.0f * 0.5f * (1.0f + std::tanh(d / 1.0f));
            }
        }
        const Homography3x3 H_out = Homography3x3::fromOutputToQuad(quad, 101, 101);
        auto warped = warpImageHomography(img, H_out, 101, 101);
        BlobSnapConfig cfg;
        cfg.handle_spacing = 10.0f;
        cfg.polarity = EdgePolarity::StartLight;
        auto rq = snapBlobFromSeed(warped, {50.0f, 50.0f}, cfg);
        EXPECT_TRUE(rq.valid);
        EXPECT_NEAR(rq.centroid_img.x, 54.0, 0.55);
        EXPECT_NEAR(rq.centroid_img.y, 47.0, 0.55);
        EXPECT_NEAR(rq.area, kPi * 24.0 * 24.0, 0.035 * kPi * 24.0 * 24.0);
        EXPECT_TRUE(rq.circularity > 0.98f);

        // Verify [0..1] normalized float image produces identical snap accuracy!
        fia::ImageF32 warped01(warped.width, warped.height, 0.0f);
        for (size_t i = 0; i < warped.data.size(); ++i) warped01.data[i] = warped.data[i] / 255.0f;
        auto rq01 = snapBlobFromSeed(warped01, {50.0f, 50.0f}, cfg);
        EXPECT_TRUE(rq01.valid);
        EXPECT_NEAR(rq01.centroid_img.x, 54.0, 0.55);
        EXPECT_NEAR(rq01.area, kPi * 24.0 * 24.0, 0.04 * kPi * 24.0 * 24.0);
    }

    // 6. GradientField2D exact directional normal dot (G . N) & tangent cross (G x T)
    {
        const int W = 80, H = 80;
        const float ang = 33.0f * kD2R;
        const float nx = std::cos(ang), ny = std::sin(ang); // unit normal
        const float tx = -ny, ty = nx;                      // unit tangent (+y down: N = (+ty, -tx))
        fia::ImageF32 ramp(W, H, 0.0f);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                ramp.at(x, y) = 100.0f + 4.5f * (static_cast<float>(x) * nx + static_cast<float>(y) * ny);
            }
        }
        auto gf = computeGradientField2D(ramp, 1.1f, {15, 15, 50, 50});
        EXPECT_TRUE(!gf.empty() && gf.covers(40.0f, 40.0f, 10.0f));
        EXPECT_NEAR(gf.sampleNormalGrad(40.0f, 40.0f, {nx, ny}), 4.5, 0.02);
        EXPECT_NEAR(gf.sampleNormalGrad(40.0f, 40.0f, {tx, ty}), 0.0, 0.02);
        EXPECT_NEAR(gf.sampleCrossTangent(40.0f, 40.0f, {tx, ty}), 4.5, 0.02);
    }

    // 7. Circle Cincher (outward=false) & Outward Circle (outward=true)
    {
        const int W = 220, H = 220;
        const float cx = 104.0f, cy = 108.0f, R = 34.0f;
        const float nx = 178.0f, ny = 108.0f, nR = 26.0f; // external neighbor decoy!
        fia::ImageF32 img(W, H, 0.0f);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const float d1 = R - std::hypot(static_cast<float>(x) - cx, static_cast<float>(y) - cy);
                const float d2 = nR - std::hypot(static_cast<float>(x) - nx, static_cast<float>(y) - ny);
                const float fg = std::max(0.5f * (1.0f + std::tanh(d1 / 1.1f)),
                                          0.5f * (1.0f + std::tanh(d2 / 1.1f)));
                img.at(x, y) = 70.0f + 140.0f * fg + 4.0f * hashNoise(x, y, 61);
            }
        }

        // 7a. Moderately off-center enclosing circle ROI (completely encloses droplet, excludes neighbor)
        BlobSnapConfig ccfg;
        ccfg.polarity = EdgePolarity::StartDark; // start in dark exterior bg -> lighter droplet
        auto c_in = snapCircle(img, {cx - 12.0f, cy + 10.0f}, 54.0f, /*outward=*/false, ccfg);
        EXPECT_TRUE(c_in.valid);
        EXPECT_NEAR(c_in.circle_center_rect.x, cx, 0.30);
        EXPECT_NEAR(c_in.circle_center_rect.y, cy, 0.30);
        EXPECT_NEAR(c_in.circle_radius, R, 0.30);
        EXPECT_TRUE(c_in.inlier_fraction > 0.90f);

        // 7b. SEVERELY off-center enclosing circle whose center lies OUTSIDE the droplet!
        // Droplet is at (104, 108) R=34 (left edge x=70). Enclosing circle at (66, 108) R=76 encloses droplet (x=70..138 inside -10..142),
        // yet (66, 108) is 4 px OUTSIDE the droplet!
        auto c_off = snapCircle(img, {66.0f, 108.0f}, 76.0f, /*outward=*/false, ccfg);
        EXPECT_TRUE(c_off.valid);
        EXPECT_TRUE(c_off.recentered);
        EXPECT_NEAR(c_off.circle_center_rect.x, cx, 0.35);
        EXPECT_NEAR(c_off.circle_center_rect.y, cy, 0.35);
        EXPECT_NEAR(c_off.circle_radius, R, 0.35);

        // 7c. Brightfield meniscus droplet: outward=true -> INNER meniscus edge; outward=false -> OUTER meniscus edge!
        fia::ImageF32 men(W, H, 0.0f);
        const float mcx = 110.0f, mcy = 110.0f, mR = 36.0f;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const float r = std::hypot(static_cast<float>(x) - mcx, static_cast<float>(y) - mcy);
                const float ring = 125.0f * std::exp(-0.5f * ((r - (mR + 3.0f)) / 1.9f) *
                                                             ((r - (mR + 3.0f)) / 1.9f));
                const float inside = 0.5f * (1.0f + std::tanh((mR - r) / 1.0f));
                men.at(x, y) = 175.0f * (1.0f - inside) + 210.0f * inside - ring + 3.0f * hashNoise(x, y, 67);
            }
        }
        BlobSnapConfig m_out_cfg;
        m_out_cfg.polarity = EdgePolarity::StartLight; // start on bright droplet interior -> dark meniscus
        auto m_inner = snapCircle(men, {mcx + 5.0f, mcy - 4.0f}, 0.0f, /*outward=*/true, m_out_cfg);
        BlobSnapConfig m_in_cfg;
        m_in_cfg.polarity = EdgePolarity::StartLight; // start on bright exterior bg -> dark meniscus!
        auto m_outer = snapCircle(men, {mcx - 8.0f, mcy + 6.0f}, 60.0f, /*outward=*/false, m_in_cfg);
        EXPECT_TRUE(m_inner.valid && m_outer.valid);
        EXPECT_TRUE(m_outer.circle_radius > m_inner.circle_radius + 2.5f);
        EXPECT_NEAR(m_outer.circle_center_rect.x, mcx, 0.45);
        EXPECT_NEAR(m_outer.circle_center_rect.y, mcy, 0.45);

        // 7d. Partially occluded circular tube wall (dark bead packet pressed against 35% of wall)
        fia::ImageF32 tube(240, 240, 0.0f);
        const float tcx = 120.0f, tcy = 120.0f, tR = 72.0f;
        for (int y = 0; y < 240; ++y) {
            for (int x = 0; x < 240; ++x) {
                const float rt = std::hypot(static_cast<float>(x) - tcx, static_cast<float>(y) - tcy);
                const float inside_tube = 0.5f * (1.0f + std::tanh((tR - rt) / 1.1f));
                // Occluding dark blob breaking the right rim of the tube
                const float rb = std::hypot(static_cast<float>(x) - (tcx + 62.0f), static_cast<float>(y) - tcy);
                const float occ = 0.5f * (1.0f + std::tanh((36.0f - rb) / 1.2f));
                const float val = (80.0f * (1.0f - inside_tube) + 205.0f * inside_tube) * (1.0f - 0.65f * occ) +
                                  40.0f * (0.65f * occ);
                tube.at(x, y) = val + 3.5f * hashNoise(x, y, 71);
            }
        }
        BlobSnapConfig tcfg;
        tcfg.polarity = EdgePolarity::StartDark; // start in dark exterior -> bright tube lumen
        auto t_res = snapCircle(tube, {tcx - 9.0f, tcy + 7.0f}, 96.0f, /*outward=*/false, tcfg);
        EXPECT_TRUE(t_res.valid);
        EXPECT_NEAR(t_res.circle_center_rect.x, tcx, 0.60);
        EXPECT_NEAR(t_res.circle_center_rect.y, tcy, 0.60);
        EXPECT_NEAR(t_res.circle_radius, tR, 0.60);
    }

    // 8. Inward Spline Cincher (shape=FreeSpline, outward=false):
    //    8a. Droplet with huge dark internal bubble (immune to internal hole!)
    //    8b. 65-deg annular sector cinched inward into concave inner arc r_in!
    {
        const int W = 220, H = 220;
        const float cx = 110.0f, cy = 110.0f, R = 40.0f;
        fia::ImageF32 hole_img(W, H, 0.0f);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const float d_out = R - std::hypot(static_cast<float>(x) - cx, static_cast<float>(y) - cy);
                const float d_hole = 18.0f - std::hypot(static_cast<float>(x) - (cx + 6.0f), static_cast<float>(y) - (cy - 4.0f));
                const float fg = 0.5f * (1.0f + std::tanh(d_out / 1.1f));
                const float hole = 0.5f * (1.0f + std::tanh(d_hole / 1.0f));
                hole_img.at(x, y) = 65.0f + 145.0f * fg * (1.0f - 0.85f * hole) + 3.5f * hashNoise(x, y, 79);
            }
        }
        BlobSnapConfig scfg;
        scfg.outward = false;
        scfg.shape = BlobShapeConstraint::FreeSpline;
        scfg.handle_spacing = 12.0f;
        scfg.polarity = EdgePolarity::StartDark;
        auto h_res = snapBlobFromCircle(hole_img, {cx - 9.0f, cy + 7.0f}, 62.0f, scfg);
        EXPECT_TRUE(h_res.valid);
        EXPECT_NEAR(h_res.area, kPi * R * R, 0.03 * kPi * R * R);
        EXPECT_TRUE(h_res.circularity > 0.98f);

        // 8b. Annular sector cinched from an enclosing circle!
        fia::ImageF32 sec_img(240, 240, 0.0f);
        const float ocx = 120.0f, ocy = 148.0f, r_in = 34.0f, r_out = 82.0f;
        const float th_mid = -90.0f * kD2R, th_half = 32.5f * kD2R;
        double true_sec_area = 0.0;
        for (int y = 0; y < 240; ++y) {
            for (int x = 0; x < 240; ++x) {
                const float dx = static_cast<float>(x) - ocx;
                const float dy = static_cast<float>(y) - ocy;
                const float r = std::hypot(dx, dy);
                float dth = std::atan2(dy, dx) - th_mid;
                while (dth >  kPi) dth -= 2.0f * kPi;
                while (dth < -kPi) dth += 2.0f * kPi;
                const float sdf = std::min(std::min(r - r_in, r_out - r), (th_half - std::abs(dth)) * std::max(r, 1.0f));
                if (sdf >= 0.0f) true_sec_area += 1.0;
                sec_img.at(x, y) = 62.0f + 148.0f * 0.5f * (1.0f + std::tanh(sdf / 1.05f)) + 3.5f * hashNoise(x, y, 83);
            }
        }
        BlobSnapConfig s_in_cfg;
        s_in_cfg.outward = false;
        s_in_cfg.shape = BlobShapeConstraint::FreeSpline;
        s_in_cfg.redistribute_mode = SplineRedistributeMode::CurvatureWeighted;
        s_in_cfg.handle_spacing = 10.0f;
        s_in_cfg.polarity = EdgePolarity::StartDark;
        auto sec_res = snapBlobFromCircle(sec_img, {124.0f, 88.0f}, 64.0f, s_in_cfg);
        EXPECT_TRUE(sec_res.valid);
        EXPECT_NEAR(sec_res.area, true_sec_area, 0.05 * true_sec_area);
    }
}

void runBenchmarks() {
    using Clock = std::chrono::steady_clock;

    // Realistic Dino-Lite LFA ROI dimensions from Flow direct - LAM.ipynb: 1305 x 348
    fia::ImageU8 rgba(1305, 348, fia::PixelFormat::RGBA8, 200);
    for (int y = 0; y < 348; ++y) {
        uint8_t* r = rgba.row(y);
        for (int x = 0; x < 1305; ++x) {
            uint8_t v = static_cast<uint8_t>((x >= 830 && x <= 890) ? 110 : 210);
            r[x * 4 + 0] = v;
            r[x * 4 + 1] = v;
            r[x * 4 + 2] = v;
            r[x * 4 + 3] = 255;
        }
    }

    auto t0 = Clock::now();
    auto gray = fia::tools::extractChannel(rgba.view(), fia::tools::ChannelMode::Green);
    auto t1 = Clock::now();
    auto filt = fia::tools::stripeMatchedFilter(gray, 61, 61, true);
    auto t2 = Clock::now();
    auto blur = fia::tools::fastGaussianBlur2D(filt, 9.0f, 18.0f);
    auto t3 = Clock::now();
    auto peaks = fia::tools::findLocalMaxima2D(blur, 60, 5.0f, 12);
    auto t4 = Clock::now();
    auto prof = fia::tools::extractLineProfile(gray, {0.0f, 174.0f}, {1304.0f, 174.0f}, 170.0f, fia::tools::ProfileAgg::Mean);
    auto t5 = Clock::now();
    auto inv = fia::tools::adjustIntensity(prof.signal, 0.0f, 255.0f, 255.0f, 0.0f);
    auto als = fia::tools::baselineALS(inv, 480.0, 3.16e-6, 30, 10.0f);
    auto t6 = Clock::now();

    auto ms = [](auto a, auto b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };

    std::printf("\n=== fia::tools Micro-Benchmark (1305x348 LFA ROI, native -O3) ===\n");
    std::printf("  extractChannel (RGBA->F32) : %6.3f ms\n", ms(t0, t1));
    std::printf("  stripeMatchedFilter (61x61): %6.3f ms  [O(1)/px IntegralImage]\n", ms(t1, t2));
    std::printf("  fastGaussianBlur2D (3-box) : %6.3f ms  [O(1)/px IntegralImage]\n", ms(t2, t3));
    std::printf("  findLocalMaxima2D          : %6.3f ms  (found %zu peaks)\n", ms(t3, t4), peaks.size());
    std::printf("  extractLineProfile (w=170) : %6.3f ms  (len=%zu)\n", ms(t4, t5), prof.signal.size());
    std::printf("  baselineALS (len=1305)     : %6.3f ms  (%d iters, Pentadiagonal LDL^T)\n", ms(t5, t6), als.iterations);
    std::printf("  TOTAL END-TO-END           : %6.3f ms\n", ms(t0, t6));
}

void testMorphologyRoiAndParallelMeasure() {
    using namespace fia::tools;

    // 1. Thresholding, morphology, hole filling, border clearing
    fia::ImageF32 img(100, 80, 10.0f);
    // Draw a ring (circle radius 15 with interior hole radius 5) at (35, 35)
    for (int y = 0; y < 80; ++y) {
        for (int x = 0; x < 100; ++x) {
            const float dx = static_cast<float>(x - 35);
            const float dy = static_cast<float>(y - 35);
            const float d2 = dx * dx + dy * dy;
            if (d2 <= 15.0f * 15.0f && d2 >= 5.0f * 5.0f) img.at(x, y) = 200.0f;
            // Border-touching rectangle at top-right
            if (x >= 90 && y < 12) img.at(x, y) = 220.0f;
            // Small 2x2 speckle at (70, 60)
            if (x >= 70 && x <= 71 && y >= 60 && y <= 61) img.at(x, y) = 210.0f;
        }
    }

    auto m = thresholdOtsuMask(img);
    EXPECT_TRUE(m.at(35, 35) == 0);   // hole is 0
    EXPECT_TRUE(m.at(45, 35) == 1);   // ring is 1
    EXPECT_TRUE(m.at(95, 5) == 1);    // border object present

    auto filled = fillHolesMask(m);
    EXPECT_TRUE(filled.at(35, 35) == 1); // hole filled!

    auto no_border = clearBorderMask(filled);
    EXPECT_TRUE(no_border.at(95, 5) == 0);  // border object removed!
    EXPECT_TRUE(no_border.at(35, 35) == 1); // interior disk preserved!

    auto cleaned = removeSmallObjectsMask(no_border, 20);
    EXPECT_TRUE(cleaned.at(70, 60) == 0);   // 2x2 speckle removed!

    // Distance transform at disk center (35, 35) should be ~15-16 px
    auto dt = distanceTransformMask(cleaned);
    EXPECT_TRUE(dt.at(35, 35) >= 14.5f && dt.at(35, 35) <= 16.5f);

    // Erode + dilate open/close sanity
    auto er = erodeMask(cleaned, 3, StructElemShape::Disk);
    auto di = dilateMask(er, 3, StructElemShape::Disk);
    EXPECT_TRUE(er.at(35, 35) == 1);
    EXPECT_TRUE(er.at(49, 35) == 0);
    EXPECT_TRUE(di.at(48, 35) == 1);

    // 2. Watershed separating two touching disks of radius 12 at (30, 40) and (50, 40)
    fia::MaskU8 touch(100, 80, 0);
    for (int y = 0; y < 80; ++y) {
        for (int x = 0; x < 100; ++x) {
            const float d1 = std::hypot(static_cast<float>(x - 30), static_cast<float>(y - 40));
            const float d2 = std::hypot(static_cast<float>(x - 50), static_cast<float>(y - 40));
            if (d1 <= 12.0f || d2 <= 12.0f) touch.at(x, y) = 1;
        }
    }
    auto ws = watershedDistanceLabels(touch, 8, 5.0f);
    EXPECT_TRUE(ws.num_labels == 2);
    EXPECT_TRUE(ws.at(30, 40) > 0 && ws.at(50, 40) > 0 && ws.at(30, 40) != ws.at(50, 40));

    // 3. Vector ROI rasterization + contour extraction + multi-thread vs single-thread parity
    std::vector<Roi> rois;
    for (int i = 0; i < 80; ++i) {
        Roi r;
        r.id = i + 1;
        r.kind = RoiKind::Circle;
        r.x = static_cast<float>(10 + (i % 10) * 16);
        r.y = static_cast<float>(10 + (i / 10) * 16);
        r.rx = 5.0f;
        rois.push_back(r);
    }
    fia::ImageF32 grid_img(180, 150, 0.0f);
    for (int y = 0; y < grid_img.height; ++y) {
        for (int x = 0; x < grid_img.width; ++x) {
            grid_img.at(x, y) = static_cast<float>(x + 2 * y);
        }
    }
    auto grid_lbl = roisToLabels(rois, grid_img.width, grid_img.height);
    EXPECT_TRUE(grid_lbl.num_labels == 80);

    RegionMeasureConfig cfg1;
    cfg1.threads = 1;
    RegionMeasureConfig cfg4;
    cfg4.threads = 4;
    auto rows1 = measureRegions(grid_img, grid_lbl, cfg1);
    auto rows4 = measureRegions(grid_img, grid_lbl, cfg4);
    EXPECT_TRUE(rows1.size() == 80 && rows4.size() == 80);
    for (size_t i = 0; i < rows1.size(); ++i) {
        EXPECT_TRUE(rows1[i].label_id == rows4[i].label_id);
        EXPECT_TRUE(rows1[i].area == rows4[i].area);
        EXPECT_NEAR(rows1[i].mean, rows4[i].mean, 1e-5);
        EXPECT_NEAR(rows1[i].median, rows4[i].median, 1e-5);
        EXPECT_NEAR(rows1[i].circularity, rows4[i].circularity, 1e-5);
        EXPECT_NEAR(rows1[i].solidity, rows4[i].solidity, 1e-5);
    }

    auto traced = labelsToRois(ws, true);
    EXPECT_TRUE(traced.size() == 2);
    EXPECT_TRUE(traced[0].points.size() >= 8);
}

void testLabelMorphologyAndImageMath() {
    using namespace fia::tools;

    // 1. Multi-label morphology tests: two adjacent squares (label 1 & label 2) + small speck (label 3) + border obj (label 4)
    fia::LabelImageI32 lbl(40, 40, 0);
    for (int y = 8; y <= 18; ++y) {
        for (int x = 6; x <= 16; ++x) lbl.at(x, y) = 1;
        for (int x = 17; x <= 27; ++x) lbl.at(x, y) = 2; // touches label 1!
    }
    // Add interior 1x1 hole inside label 1 and 2x2 hole inside label 2
    lbl.at(11, 13) = 0;
    lbl.at(22, 12) = 0; lbl.at(23, 12) = 0; lbl.at(22, 13) = 0; lbl.at(23, 13) = 0;
    // Small object (label 3, area 4)
    lbl.at(30, 30) = 3; lbl.at(31, 30) = 3; lbl.at(30, 31) = 3; lbl.at(31, 31) = 3;
    // Border object (label 4)
    lbl.at(0, 2) = 4; lbl.at(1, 2) = 4;
    lbl.num_labels = 4;

    // fillHolesLabels fills both holes with their respective enclosing label IDs!
    auto filled = fillHolesLabels(lbl);
    EXPECT_TRUE(filled.at(11, 13) == 1);
    EXPECT_TRUE(filled.at(22, 12) == 2 && filled.at(23, 13) == 2);
    EXPECT_TRUE(filled.at(5, 5) == 0);

    // removeSmallHolesLabels(max=2) fills the 1px hole in label 1, leaves 4px hole in label 2
    auto rsh = removeSmallHolesLabels(lbl, 2);
    EXPECT_TRUE(rsh.at(11, 13) == 1);
    EXPECT_TRUE(rsh.at(22, 12) == 0);

    // clearBorderLabels removes label 4 only
    auto cb = clearBorderLabels(filled);
    EXPECT_TRUE(cb.at(0, 2) == 0 && cb.at(1, 2) == 0);
    EXPECT_TRUE(cb.at(11, 13) == 1 && cb.at(22, 12) == 2 && cb.at(30, 30) == 3);

    // removeSmallObjectsLabels(min=10) removes label 3 & 4
    auto rso = removeSmallObjectsLabels(filled, 10);
    EXPECT_TRUE(rso.at(30, 30) == 0 && rso.at(0, 2) == 0);
    EXPECT_TRUE(rso.at(11, 13) == 1 && rso.at(22, 12) == 2);

    // erodeLabels (both small r=1 and fast DT r=3 Disk) never leaks across label 1 / 2 seam
    auto er1 = erodeLabels(rso, 1, StructElemShape::Disk);
    EXPECT_TRUE(er1.at(16, 13) == 0); // seam pixel of label 1 eroded!
    EXPECT_TRUE(er1.at(17, 13) == 0); // seam pixel of label 2 eroded!
    EXPECT_TRUE(er1.at(11, 13) == 1 && er1.at(22, 13) == 2);

    auto er3 = erodeLabels(rso, 3, StructElemShape::Disk);
    EXPECT_TRUE(er3.at(11, 13) == 1 && er3.at(22, 13) == 2);
    EXPECT_TRUE(er3.at(14, 13) == 0 && er3.at(19, 13) == 0);

    // morphOpenLabels / morphCloseLabels / morphGradientLabels / topHatLabels / blackHatLabels
    auto op = morphOpenLabels(rso, 1, StructElemShape::Disk);
    EXPECT_TRUE(op.at(11, 13) == 1 && op.at(22, 13) == 2);
    auto cl = morphCloseLabels(lbl, 2, StructElemShape::Box);
    EXPECT_TRUE(cl.at(11, 13) == 1);
    auto gr = morphGradientLabels(rso, 1, StructElemShape::Disk);
    EXPECT_TRUE(gr.at(16, 13) == 1 && gr.at(17, 13) == 2 && gr.at(11, 13) == 0);
    auto th = topHatLabels(rso, 1, StructElemShape::Disk);
    EXPECT_TRUE(th.at(11, 13) == 0);
    auto bh = blackHatLabels(lbl, 2, StructElemShape::Box);
    EXPECT_TRUE(bh.at(11, 13) == 1);

    // distanceTransformLabels: center of 11x11 square (x=6..16, y=8..18 -> center (11,13)) has dist 6 to outside
    auto dt_lbl = distanceTransformLabels(rso);
    EXPECT_NEAR(dt_lbl.at(11, 13), 6.0, 1e-4);
    EXPECT_NEAR(dt_lbl.at(16, 13), 1.0, 1e-4);
    EXPECT_NEAR(dt_lbl.at(0, 0), 0.0, 1e-4);

    // dilateLabelsShape Box & Cross
    auto dbox = dilateLabelsShape(rso, 2, StructElemShape::Box);
    EXPECT_TRUE(dbox.at(4, 6) == 1 && dbox.at(29, 20) == 2);
    auto dcross = dilateLabelsShape(rso, 2, StructElemShape::Cross);
    EXPECT_TRUE(dcross.at(4, 8) == 1 && dcross.at(4, 6) == 0);

    // maskSubtract & label boolean helpers
    fia::MaskU8 half(40, 40, 0);
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 20; ++x) half.at(x, y) = 1;
    auto clipped = labelsAndMask(rso, half);
    EXPECT_TRUE(clipped.at(11, 13) == 1 && clipped.at(22, 13) == 0);
    auto subbed = labelsSubtractMask(rso, half);
    EXPECT_TRUE(subbed.at(11, 13) == 0 && subbed.at(22, 13) == 2);
    auto reunited = labelsOrLabels(clipped, subbed);
    EXPECT_TRUE(reunited.at(11, 13) == 1 && reunited.at(22, 13) == 2);
    auto xored = labelsXorLabels(rso, clipped);
    EXPECT_TRUE(xored.at(11, 13) == 0 && xored.at(22, 13) == 2);

    // 2. C++17 Image Math tests (math.hpp)
    fia::ImageF32 a(4, 3, 0.0f);
    fia::ImageF32 b(4, 3, 2.0f);
    a.at(0, 0) = -4.0f; a.at(1, 0) = 0.0f; a.at(2, 0) = 4.0f; a.at(3, 0) = 16.0f;
    b.at(1, 0) = 0.0f; // test divide-by-zero safety

    EXPECT_NEAR(mathAddScalar(a, 5.0f).at(0, 0), 1.0, 1e-5);
    EXPECT_NEAR(mathAddImage(a, b).at(2, 0), 6.0, 1e-5);
    EXPECT_NEAR(mathSubtractScalar(a, 2.0f).at(2, 0), 2.0, 1e-5);
    EXPECT_NEAR(mathSubtractImage(a, b).at(2, 0), 2.0, 1e-5);
    EXPECT_NEAR(mathMultiplyScalar(a, 3.0f).at(2, 0), 12.0, 1e-5);
    EXPECT_NEAR(mathMultiplyImage(a, b).at(2, 0), 8.0, 1e-5);
    EXPECT_NEAR(mathDivideScalar(a, 2.0f).at(3, 0), 8.0, 1e-5);
    EXPECT_NEAR(mathDivideScalar(a, 0.0f, -1.0f).at(3, 0), -1.0, 1e-5);
    EXPECT_NEAR(mathDivideImage(a, b, 99.0f).at(1, 0), 99.0, 1e-5);
    EXPECT_NEAR(mathDivideImage(a, b, 99.0f).at(3, 0), 8.0, 1e-5);
    EXPECT_NEAR(mathMinScalar(a, 1.0f).at(3, 0), 1.0, 1e-5);
    EXPECT_NEAR(mathMinImage(a, b).at(0, 0), -4.0, 1e-5);
    EXPECT_NEAR(mathMaxScalar(a, 1.0f).at(0, 0), 1.0, 1e-5);
    EXPECT_NEAR(mathMaxImage(a, b).at(0, 0), 2.0, 1e-5);
    EXPECT_NEAR(mathAverageScalar(a, 6.0f).at(2, 0), 5.0, 1e-5);
    EXPECT_NEAR(mathAverageImage(a, b).at(2, 0), 3.0, 1e-5);
    EXPECT_NEAR(mathDifferenceScalar(a, 1.0f).at(0, 0), 5.0, 1e-5);
    EXPECT_NEAR(mathDifferenceImage(a, b).at(0, 0), 6.0, 1e-5);
    EXPECT_NEAR(mathClamp(a, 0.0f, 10.0f).at(0, 0), 0.0, 1e-5);
    EXPECT_NEAR(mathClamp(a, 0.0f, 10.0f).at(3, 0), 10.0, 1e-5);
    EXPECT_NEAR(mathAbs(a).at(0, 0), 4.0, 1e-5);
    EXPECT_NEAR(mathSquare(a).at(0, 0), 16.0, 1e-5);
    EXPECT_NEAR(mathSqrt(a).at(3, 0), 4.0, 1e-5);
    EXPECT_NEAR(mathSqrt(a).at(0, 0), 0.0, 1e-5);
    EXPECT_NEAR(mathReciprocal(a, -9.0f).at(1, 0), -9.0, 1e-5);
    EXPECT_NEAR(mathReciprocal(a, -9.0f).at(2, 0), 0.25, 1e-5);
    EXPECT_NEAR(mathExp(a).at(1, 0), 1.0, 1e-5);
    EXPECT_NEAR(mathLog(a, 1.0f).at(1, 0), 0.0, 1e-5);
    EXPECT_NEAR(mathPow(b, 3.0f).at(0, 0), 8.0, 1e-5);

    // Gamma: explicit [0, 16] with gamma=0.5 -> 4 -> 0 + sqrt(4/16)*16 = 8
    EXPECT_NEAR(mathGamma(a, 0.5f, 0.0f, 16.0f).at(2, 0), 8.0, 1e-4);
    // Gamma: auto NaN bounds on [-4, 16] with gamma=1.0 -> identity
    EXPECT_NEAR(mathGamma(a, 1.0f).at(2, 0), 4.0, 1e-4);

    // mathSetScalar & mathSetImage with mask & invert
    fia::MaskU8 m(4, 3, 0);
    m.at(0, 0) = 1; m.at(2, 0) = 1;
    auto s1 = mathSetScalar(a, 42.0f, &m, false);
    EXPECT_NEAR(s1.at(0, 0), 42.0, 1e-5);
    EXPECT_NEAR(s1.at(1, 0), 0.0, 1e-5);
    EXPECT_NEAR(s1.at(2, 0), 42.0, 1e-5);
    auto s2 = mathSetScalar(a, 7.0f, &m, true);
    EXPECT_NEAR(s2.at(0, 0), -4.0, 1e-5);
    EXPECT_NEAR(s2.at(1, 0), 7.0, 1e-5);
    auto s3 = mathSetImage(a, b, &m, false);
    EXPECT_NEAR(s3.at(0, 0), 2.0, 1e-5);
    EXPECT_NEAR(s3.at(3, 0), 16.0, 1e-5);
}

void testJexPortedAlgorithms() {
    using namespace fia::tools;

    // 1. mathAdjust (linear, gamma, clipping, auto-bounds)
    fia::ImageF32 adj_in(4, 2, 0.0f);
    adj_in.at(0, 0) = 0.0f; adj_in.at(1, 0) = 25.0f; adj_in.at(2, 0) = 100.0f; adj_in.at(3, 0) = 150.0f;
    auto adj_lin = mathAdjust(adj_in, 0.0f, 100.0f, 0.0f, 200.0f, 1.0f, false);
    EXPECT_NEAR(adj_lin.at(1, 0), 50.0, 1e-4);
    EXPECT_NEAR(adj_lin.at(3, 0), 300.0, 1e-4); // unclipped
    auto adj_clip = mathAdjust(adj_in, 0.0f, 100.0f, 0.0f, 200.0f, 1.0f, true);
    EXPECT_NEAR(adj_clip.at(3, 0), 200.0, 1e-4); // clipped
    auto adj_gam = mathAdjust(adj_in, 0.0f, 100.0f, 0.0f, 200.0f, 0.5f, false);
    // 25 -> 50 -> t=0.25 -> sqrt(0.25)=0.5 -> 100
    EXPECT_NEAR(adj_gam.at(1, 0), 100.0, 1e-4);

    // 2. computeRegionQuantileMeans (exact sorted slice + 1-thread vs 4-thread parity)
    fia::ImageF32 qimg(10, 10, 0.0f);
    fia::LabelImageI32 qlbl(10, 10, 0);
    for (int i = 0; i < 10; ++i) {
        qimg.at(i, 0) = static_cast<float>(i + 1); // 1..10
        qlbl.at(i, 0) = 1;
        qimg.at(i, 1) = static_cast<float>((i + 1) * 10); // 10..100
        qlbl.at(i, 1) = 2;
    }
    qlbl.num_labels = 2;
    std::vector<QuantileRange> qrs = {{0.25f, 0.75f}, {0.5f, 0.5f}, {0.0f, 1.0f}};
    auto qm1 = computeRegionQuantileMeans(qimg, qlbl, qrs, 1);
    auto qm4 = computeRegionQuantileMeans(qimg, qlbl, qrs, 4);
    EXPECT_TRUE(qm1.size() == 2 && qm4.size() == 2);
    // For N=10 [1..10]: ceil(9*0.25)=3 (val 4) .. ceil(9*0.75)=7 (val 8) -> mean(4,5,6,7,8)=6
    EXPECT_NEAR(qm1[0][0], 6.0, 1e-4);
    EXPECT_NEAR(qm1[0][1], 6.0, 1e-4); // ceil(9*0.5)=5 -> val 6
    EXPECT_NEAR(qm1[0][2], 5.5, 1e-4); // full mean
    EXPECT_NEAR(qm1[1][0], 60.0, 1e-4);
    EXPECT_NEAR(qm1[0][0], qm4[0][0], 1e-5);
    EXPECT_NEAR(qm1[1][0], qm4[1][0], 1e-5);

    // 3. 2D FFT round-trip on power-of-2, composite, and prime sizes
    const int dims[3][2] = {{64, 64}, {60, 48}, {37, 29}};
    for (int d = 0; d < 3; ++d) {
        const int fw = dims[d][0], fh = dims[d][1];
        fia::ImageF32 src(fw, fh, 0.0f);
        for (int y = 0; y < fh; ++y) {
            for (int x = 0; x < fw; ++x) {
                src.at(x, y) = std::sin(0.2f * x) + 0.5f * std::cos(0.3f * y) + 0.1f * ((x + y) % 5);
            }
        }
        auto F = fft2DForward(src);
        auto rec = fft2DInverseReal(F);
        float max_err = 0.0f;
        for (size_t i = 0; i < src.size(); ++i) {
            max_err = std::max(max_err, std::abs(src.data[i] - rec.data[i]));
        }
        EXPECT_TRUE(max_err < 1e-4f);
    }

    // 4. Local SD, Variance Weights, Weighted Mean Filter (background recovery + SNR threshold)
    const int bw = 128, bh = 128;
    fia::ImageF32 syn(bw, bh, 0.0f);
    fia::ImageF32 true_bg(bw, bh, 0.0f);
    uint32_t rng = 12345u;
    auto randNorm = [&]() -> float {
        auto nextU = [&]() -> float {
            rng = rng * 1664525u + 1013904223u;
            return static_cast<float>(rng & 0xFFFFFFu) / static_cast<float>(0x1000000u);
        };
        return (nextU() + nextU() + nextU() - 1.5f) * 2.0f; // approx mean 0, sd ~ 1
    };
    for (int y = 0; y < bh; ++y) {
        for (int x = 0; x < bw; ++x) {
            const float bg = 100.0f + 0.3f * x + 0.2f * y;
            true_bg.at(x, y) = bg;
            float sig = bg + 1.5f * randNorm();
            // Add two bright circular cells
            const float d1 = std::hypot(x - 40.0f, y - 50.0f);
            const float d2 = std::hypot(x - 88.0f, y - 78.0f);
            if (d1 < 8.0f) sig += 80.0f * (1.0f - (d1 / 8.0f) * (d1 / 8.0f));
            if (d2 < 7.0f) sig += 70.0f * (1.0f - (d2 / 7.0f) * (d2 / 7.0f));
            syn.at(x, y) = sig;
        }
    }
    auto sd_img = localStdDev2D(syn, 2.0f);
    EXPECT_TRUE(sd_img.at(40, 50) > sd_img.at(10, 10)); // higher SD at cell edge/core than bg
    auto vw = computeVarianceWeights(syn, 2.0f, 2.0f);
    EXPECT_TRUE(vw.weights.at(10, 10) > 0.3f);
    EXPECT_TRUE(vw.weights.at(47, 50) < 0.2f); // cell edge has low bg weight!

    auto wres = weightedMeanFilter(syn,
                                   WeightedMeanOp::SubtractAndThreshold,
                                   25.0f, 2.0f, 2.0f, 0.75f, 0.0f, 5.0f);
    // Background recovered accurately even right under cell center!
    EXPECT_NEAR(wres.background.at(40, 50), true_bg.at(40, 50), 6.0);
    EXPECT_NEAR(wres.background.at(15, 15), true_bg.at(15, 15), 3.0);
    EXPECT_TRUE(wres.mask.at(40, 50) == 1 && wres.mask.at(88, 78) == 1);
    EXPECT_TRUE(wres.mask.at(10, 10) == 0 && wres.mask.at(115, 115) == 0);
    // Strict @param validation check for weightedMeanFilter
    EXPECT_TRUE(weightedMeanFilter(syn, WeightedMeanOp::Subtract, 0.0f).image.empty());
    EXPECT_TRUE(weightedMeanFilter(syn, WeightedMeanOp::Subtract, 25.0f, 0.5f).image.empty());

    // 5. Rolling Ball (paraboloid & classic) + Decay Kernel Convolution
    auto rb_sub = rollingBallBackground(syn, 25.0f, false, true, true, false);
    auto rb_bg  = rollingBallBackground(syn, 25.0f, false, true, true, true);
    auto rb_cls = rollingBallBackground(syn, 25.0f, false, false, true, false);
    EXPECT_TRUE(rb_sub.at(40, 50) > 50.0f);
    EXPECT_TRUE(std::abs(rb_sub.at(15, 15)) < 8.0f);
    EXPECT_NEAR(rb_bg.at(15, 15), true_bg.at(15, 15), 8.0);
    EXPECT_TRUE(rb_cls.at(40, 50) > 50.0f);

    fia::ImageF32 const_im(48, 36, 7.5f);
    auto dconv = decayKernelConvolve(const_im, 5.0f, 3.5f);
    EXPECT_NEAR(dconv.at(24, 18), 7.5, 1e-4);

    // 6. Exact Analytical TIE Phase Retrieval Physics Test (simple=true AND simple=false!)
    const int tw = 64, th = 64;
    const float pix_um = 6.45f, mag = 20.0f, dz_um = 1.0f, wl_nm = 600.0f;
    const double dx_m = (pix_um * 1e-6) / mag;
    const double dz_m = dz_um * 1e-6;
    const double k_rad = 2.0 * 3.14159265358979323846 / (wl_nm * 1e-9);
    const double sigma_px = 6.0;
    const double sigma_m = sigma_px * dx_m;
    const double A_rad = 2.0; // 2.0 radians peak phase

    fia::ImageF32 phi_true(tw, th, 0.0f);
    fia::ImageF32 lo_uni(tw, th, 0.0f), hi_uni(tw, th, 0.0f), mid_uni(tw, th, 100.0f);
    fia::ImageF32 lo_non(tw, th, 0.0f), hi_non(tw, th, 0.0f), mid_non(tw, th, 0.0f);
    for (int y = 0; y < th; ++y) {
        for (int x = 0; x < tw; ++x) {
            const double rx = (x - 31.5) * dx_m;
            const double ry = (y - 31.5) * dx_m;
            const double r2 = rx * rx + ry * ry;
            const double s2 = sigma_m * sigma_m;
            const double phi = A_rad * std::exp(-0.5 * r2 / s2);
            const double dphi_dx = -phi * rx / s2;
            const double dphi_dy = -phi * ry / s2;
            const double lap_phi = phi * (r2 / (s2 * s2) - 2.0 / s2);
            phi_true.at(x, y) = static_cast<float>(phi);

            // Exact physical TIE PDE: div(I0 * grad(phi)) = -k * dI/dz  =>  dI = -(dz/k) * div(I0 * grad(phi))
            // Uniform illumination I0 = 100
            const double dI_uni = -(dz_m / k_rad) * 100.0 * lap_phi;
            lo_uni.at(x, y) = static_cast<float>(100.0 - 0.5 * dI_uni);
            hi_uni.at(x, y) = static_cast<float>(100.0 + 0.5 * dI_uni);

            // Non-uniform Neumann-compatible illumination I0(x, y) = 100 + 35*cos(pi*x/W)*cos(pi*y/H)
            const double ax = 3.14159265358979323846 * (x + 0.5) / tw;
            const double ay = 3.14159265358979323846 * (y + 0.5) / th;
            const double I0 = 100.0 + 35.0 * std::cos(ax) * std::cos(ay);
            const double dI0_dx = -35.0 * std::sin(ax) * (3.14159265358979323846 / (tw * dx_m)) * std::cos(ay);
            const double dI0_dy = -35.0 * std::cos(ax) * std::sin(ay) * (3.14159265358979323846 / (th * dx_m));
            const double div_Igrad = dI0_dx * dphi_dx + dI0_dy * dphi_dy + I0 * lap_phi;
            const double dI_non = -(dz_m / k_rad) * div_Igrad;
            mid_non.at(x, y) = static_cast<float>(I0);
            lo_non.at(x, y) = static_cast<float>(I0 - 0.5 * dI_non);
            hi_non.at(x, y) = static_cast<float>(I0 + 0.5 * dI_non);
        }
    }

    TieConfig tcfg;
    EXPECT_TRUE(tcfg.bg_method == TieBgMethod::ComboWeighted); // matches JEX TIEPhaseCalculator default
    EXPECT_NEAR(tcfg.dz_um, 3.0f, 1e-6);                       // user-preferred 3.0 um default
    tcfg.dz_um = dz_um;
    tcfg.pixel_size_um = pix_um;
    tcfg.magnification = mag;
    tcfg.wavelength_nm = wl_nm;
    tcfg.cutoff_px = 0.0f; // pure unregularized TIE for exact analytical check
    tcfg.bg_method = TieBgMethod::None;

    tcfg.simple = true;
    auto res_uni = computeTiePhase(lo_uni, hi_uni, &mid_uni, tcfg);
    const float pv_uni = res_uni.phase.at(32, 32) - res_uni.phase.at(2, 2);
    EXPECT_NEAR(pv_uni, A_rad, 0.08); // exact positive peak-to-valley ~2.0 rad!

    tcfg.simple = false;
    auto res_non = computeTiePhase(lo_non, hi_non, &mid_non, tcfg);
    const float pv_non = res_non.phase.at(32, 32) - res_non.phase.at(2, 2);
    EXPECT_NEAR(pv_non, A_rad, 0.08); // full Teague solver recovers exact +2.0 rad under non-uniform illumination!

    // Exercise all 4 post-TIE background removal methods with regularization enabled
    tcfg.simple = true;
    tcfg.cutoff_px = 250.0f;
    for (auto m : {TieBgMethod::RollingBall, TieBgMethod::RbfWeighted, TieBgMethod::VarWeighted, TieBgMethod::ComboWeighted}) {
        tcfg.bg_method = m;
        auto rb_tie = computeTiePhase(lo_uni, hi_uni, &mid_uni, tcfg);
        EXPECT_TRUE(rb_tie.phase.width == tw && rb_tie.phase.height == th);
        EXPECT_TRUE(rb_tie.phase.at(32, 32) > rb_tie.phase.at(2, 2));
        if (m == TieBgMethod::VarWeighted || m == TieBgMethod::ComboWeighted) {
            EXPECT_TRUE(!rb_tie.var_weights.empty() && !rb_tie.var_mask.empty());
        }
        if (m == TieBgMethod::RbfWeighted || m == TieBgMethod::ComboWeighted) {
            EXPECT_TRUE(!rb_tie.rbf_mask.empty());
        }
    }

    // Verify filter_sd_zeros toggle & signed var_sigma monotonicity on zero-bordered image
    fia::ImageF32 zborder = syn;
    for (int y = 0; y < zborder.height; ++y) {
        for (int x = 0; x < 45; ++x) zborder.at(x, y) = 0.0f;
    }
    auto vw_keep0 = computeVarianceWeights(zborder, 2.0f, 2.0f, false);
    auto vw_skip0 = computeVarianceWeights(zborder, 2.0f, 2.0f, true);
    EXPECT_TRUE(vw_skip0.mode > vw_keep0.mode);
    tcfg.bg_method = TieBgMethod::VarWeighted;
    tcfg.filter_sd_zeros = true;
    tcfg.var_sigma = -0.8f;
    auto tie_lo_sig = computeTiePhase(lo_uni, hi_uni, &mid_uni, tcfg);
    tcfg.var_sigma = 4.0f;
    auto tie_hi_sig = computeTiePhase(lo_uni, hi_uni, &mid_uni, tcfg);
    int n_lo_sig = 0, n_hi_sig = 0;
    for (uint8_t v : tie_lo_sig.var_mask.data) n_lo_sig += (v != 0);
    for (uint8_t v : tie_hi_sig.var_mask.data) n_hi_sig += (v != 0);
    EXPECT_TRUE(n_hi_sig >= n_lo_sig);

    // Exercise auto-generated #2 C++17 param validators (param_checks_autogen.hpp)
    std::string verr;
    TieConfig bad_tie;
    EXPECT_TRUE(validate(bad_tie, &verr));
    bad_tie.dz_um = 0.0f;
    EXPECT_TRUE(!validate(bad_tie, &verr) && verr.find("dz_um") != std::string::npos);
    EXPECT_TRUE(computeTiePhase(lo_uni, hi_uni, &mid_uni, bad_tie).phase.empty());
    bad_tie = TieConfig{};
    bad_tie.rbf_percentile = 101.0f;
    EXPECT_TRUE(!validate(bad_tie, &verr) && verr.find("rbf_percentile") != std::string::npos);
    bad_tie = TieConfig{};
    bad_tie.var_radius = 0.5f;
    EXPECT_TRUE(!validate(bad_tie, &verr) && verr.find("var_radius") != std::string::npos);
    bad_tie = TieConfig{};
    bad_tie.intensity_floor_frac = 1.0f;
    EXPECT_TRUE(!validate(bad_tie, &verr) && verr.find("intensity_floor_frac") != std::string::npos);
    // Valid boundary edge cases: cutoff_px == 0, rbf_percentile == 0, large soft dz_um == 50
    TieConfig ok_edge;
    ok_edge.cutoff_px = 0.0f;
    ok_edge.rbf_percentile = 0.0f;
    ok_edge.dz_um = 50.0f;
    EXPECT_TRUE(validate(ok_edge, &verr));
    EXPECT_TRUE(!validate_localStdDev2D(0.5f, &verr));
    EXPECT_TRUE(validate_localStdDev2D(1.0f, &verr));
    EXPECT_TRUE(!validate_decayKernelConvolve(5.0f, 0.0f, &verr));
    EXPECT_TRUE(validate_rollingBallBackground(0.15f, &verr));
}

void testSymmetryAndRadonAlignment() {
    using namespace fia;
    using namespace fia::tools;
    // 1. Angular harmonics + strict affine exposure invariance I' = a*I + b
    const int S = 129;
    const Point2f ctr{64.0f, 64.0f};
    const double true_ang_deg = 12.5;
    const double true_rad = true_ang_deg * 3.14159265358979323846 / 180.0;
    ImageF32 cos6(S, S, 0.0f);
    ImageF32 cos6_scaled(S, S, 0.0f);
    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            const double dx = static_cast<double>(x) - ctr.x;
            const double dy = static_cast<double>(y) - ctr.y;
            const double th = std::atan2(dy, dx);
            const float v = static_cast<float>(10.0 + 8.0 * std::cos(6.0 * (th - true_rad)));
            cos6.at(x, y) = v;
            cos6_scaled.at(x, y) = 7.3f * v + 42.0f;
        }
    }
    auto h1 = computeAngularHarmonics(&cos6, nullptr, ctr, true, 6, 15.0f, 55.0f, HarmonicBaselineMode::Min);
    auto h2 = computeAngularHarmonics(&cos6_scaled, nullptr, ctr, true, 6, 15.0f, 55.0f, HarmonicBaselineMode::Min);
    EXPECT_TRUE(h1.valid && h2.valid && h1.folds.size() == 6);
    EXPECT_NEAR(h1.folds[5].angle_deg, true_ang_deg, 0.25);
    EXPECT_TRUE(h1.folds[5].amplitude > 0.45f);
    EXPECT_NEAR(h1.folds[5].angle_deg, h2.folds[5].angle_deg, 1e-3);
    EXPECT_NEAR(h1.folds[5].amplitude, h2.folds[5].amplitude, 1e-4);

    // 2. Reflection & rotational symmetry + exposure invariance across all 3 metrics
    std::vector<float> test_axes{static_cast<float>(true_ang_deg), static_cast<float>(true_ang_deg + 30.0)};
    for (SymmetryMetric met : {SymmetryMetric::Spearman, SymmetryMetric::Pearson, SymmetryMetric::L1Centered}) {
        auto r1 = computeReflectionSymmetry(cos6, test_axes, ctr, true, nullptr, 15.0f, 55.0f, met, true);
        auto r2 = computeReflectionSymmetry(cos6_scaled, test_axes, ctr, true, nullptr, 15.0f, 55.0f, met, true);
        EXPECT_TRUE(r1.valid && r2.valid);
        EXPECT_TRUE(r1.mean_score > 0.98f);
        EXPECT_NEAR(r1.mean_score, r2.mean_score, 1e-3);
    }
    // Off-axis line at +15 deg should be anti-symmetric for cos(6*(th - true_rad))
    auto r_anti = computeReflectionSymmetry(cos6, {static_cast<float>(true_ang_deg + 15.0)}, ctr, true, nullptr, 15.0f, 55.0f, SymmetryMetric::Pearson, true);
    EXPECT_TRUE(r_anti.valid && r_anti.mean_score < -0.95f);

    auto symf = computeSymmetryFeatures(cos6, nullptr, ctr, true, 6, 15.0f, 55.0f, SymmetryMetric::Spearman);
    EXPECT_TRUE(symf.valid && symf.rotational_by_fold.size() == 6);
    EXPECT_TRUE(symf.rotational_by_fold[5] > 0.98f);
    EXPECT_TRUE(symf.mean_reflection_by_fold[5] > 0.98f);

    // 3. Radial localization (uniform vs outer ring vs central dot + exposure invariance)
    LabelImageI32 disk_lbl(S, S, 0);
    ImageF32 ring_sig(S, S, 0.0f), ring_sig_scaled(S, S, 0.0f), core_sig(S, S, 0.0f);
    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            const float r = std::hypot(static_cast<float>(x) - ctr.x, static_cast<float>(y) - ctr.y);
            if (r <= 45.0f) {
                disk_lbl.at(x, y) = 1;
                const float rv = (r >= 35.0f) ? 100.0f : 10.0f;
                ring_sig.at(x, y) = rv;
                ring_sig_scaled.at(x, y) = 4.2f * rv + 30.0f;
                core_sig.at(x, y) = (r <= 12.0f) ? 100.0f : 10.0f;
            }
        }
    }
    auto rl_ring1 = computeRadialLocalization(ring_sig, disk_lbl, ctr, true, true);
    auto rl_ring2 = computeRadialLocalization(ring_sig_scaled, disk_lbl, ctr, true, true);
    auto rl_core = computeRadialLocalization(core_sig, disk_lbl, ctr, true, true);
    EXPECT_TRUE(rl_ring1.size() == 1 && rl_ring1[0].radial_localization > 1.4f);
    EXPECT_NEAR(rl_ring1[0].radial_localization, rl_ring2[0].radial_localization, 1e-4);
    EXPECT_TRUE(rl_core.size() == 1 && rl_core[0].radial_localization < 0.25f);

    // 4. Synthetic 6-well tube phantom with offset center, rotation, exposure scaling, & adversarial blanking/glint
    const int TW = 320, TH = 320;
    const Point2f hole_c{160.0f, 160.0f};
    const float R_hole = 120.0f;
    const float true_dx = 3.5f, true_dy = -2.5f;
    const Point2f div_c{hole_c.x + true_dx, hole_c.y + true_dy};
    const float true_theta = -4.2f;
    const float true_w = 24.0f;

    auto makeTubePhantom = [&](bool blank_3_wells, bool add_glint, float scale, float offset) {
        ImageF32 raw(TW, TH, 0.0f);
        ImageF32 wall_ev(TW, TH, 0.0f);
        const float half_w = 0.5f * true_w;
        for (int y = 0; y < TH; ++y) {
            for (int x = 0; x < TW; ++x) {
                const float r_o = std::hypot(static_cast<float>(x) - hole_c.x, static_cast<float>(y) - hole_c.y);
                const float dx_d = static_cast<float>(x) - div_c.x;
                const float dy_d = static_cast<float>(y) - div_c.y;
                const float r_d = std::hypot(dx_d, dy_d);

                float I = 20.0f; // exterior dark background
                float we = 0.0f;
                if (r_o <= R_hole && r_d >= 64.0f) {
                    bool on_wall = false;
                    for (int k = 0; k < 3; ++k) {
                        const double a = (static_cast<double>(true_theta) + 60.0 * k) * 3.14159265358979323846 / 180.0;
                        const float perp = std::abs(-dx_d * static_cast<float>(std::sin(a)) + dy_d * static_cast<float>(std::cos(a)));
                        if (perp <= half_w) {
                            on_wall = true;
                            break;
                        }
                    }
                    if (on_wall) {
                        I = 60.0f;
                        we = 0.85f;
                    } else {
                        // Sector index 0..5 for variable well intensities
                        double ang = std::atan2(dy_d, dx_d) * 180.0 / 3.14159265358979323846 - true_theta;
                        while (ang < 0.0) ang += 360.0;
                        const int sec = static_cast<int>(ang / 60.0) % 6;
                        if (blank_3_wells && (sec % 2 == 0)) {
                            I = 22.0f; // empty/dark well
                        } else {
                            I = 110.0f + 15.0f * static_cast<float>(sec);
                        }
                        we = 0.05f;
                    }
                } else if (r_d < 64.0f) {
                    I = 14.0f; // dark central cavity
                }
                if (add_glint && std::hypot(static_cast<float>(x) - (div_c.x - 66.0f), static_cast<float>(y) - (div_c.y + 4.0f)) <= 4.0f) {
                    I = 255.0f;
                }
                raw.at(x, y) = scale * I + offset;
                wall_ev.at(x, y) = we;
            }
        }
        return std::pair<ImageF32, ImageF32>(std::move(raw), std::move(wall_ev));
    };

    RadialDividerConfig rcfg;
    rcfg.n_lines = 3;
    rcfg.divider_width = true_w;
    rcfg.r_in = 68.0f;
    rcfg.r_out = 114.0f;
    rcfg.max_shift_px = 10.0f;
    rcfg.shift_penalty = 0.02f;
    rcfg.sym_weight = 0.25f;

    auto ph1 = makeTubePhantom(false, false, 1.0f, 0.0f);
    auto al1 = alignRadialDividers(ph1.second, &ph1.first, hole_c, rcfg);
    EXPECT_TRUE(al1.valid);
    EXPECT_NEAR(al1.angle_deg, true_theta, 0.35);
    EXPECT_NEAR(al1.shift_dx, true_dx, 0.6);
    EXPECT_NEAR(al1.shift_dy, true_dy, 0.6);
    EXPECT_TRUE(al1.peak_to_median_snr > 1.5f);

    // Exposure scaling invariance (0.25x + 15 and 12x + 80)
    auto ph_lo = makeTubePhantom(false, false, 0.25f, 15.0f);
    auto ph_hi = makeTubePhantom(false, false, 12.0f, 80.0f);
    auto al_lo = alignRadialDividers(ph_lo.second, &ph_lo.first, hole_c, rcfg);
    auto al_hi = alignRadialDividers(ph_hi.second, &ph_hi.first, hole_c, rcfg);
    EXPECT_NEAR(al_lo.angle_deg, al1.angle_deg, 0.05);
    EXPECT_NEAR(al_hi.angle_deg, al1.angle_deg, 0.05);
    EXPECT_NEAR(al_lo.shift_dx, al1.shift_dx, 0.1);
    EXPECT_NEAR(al_hi.shift_dy, al1.shift_dy, 0.1);

    // Adversarial test: 3 blanked wells + bright specular glint on cavity rim
    auto ph_adv = makeTubePhantom(true, true, 1.0f, 0.0f);
    auto al_adv = alignRadialDividers(ph_adv.second, &ph_adv.first, hole_c, rcfg);
    EXPECT_TRUE(al_adv.valid);
    EXPECT_NEAR(al_adv.angle_deg, true_theta, 0.5);
    EXPECT_NEAR(al_adv.shift_dx, true_dx, 1.0);
    EXPECT_NEAR(al_adv.shift_dy, true_dy, 1.0);

    // 5. Sector well builder: Well 1 at top (-90 deg), increasing clockwise
    SectorWellsConfig scfg;
    scfg.n_lines = 3;
    scfg.divider_width = true_w;
    scfg.inner_radius = 68.0f;
    scfg.outer_inset_px = 4.0f;
    scfg.well_margin_px = 2.0f;
    scfg.numbering_start_deg = -90.0f;
    scfg.clockwise = true;
    auto sw = buildSectorWells(TW, TH, hole_c, R_hole, al1.center_img, al1.angle_deg, scfg);
    EXPECT_TRUE(sw.valid && sw.n_wells == 6 && sw.well_rois.size() == 6 && sw.divider_rois.size() == 6);
    auto wstats = measureRegions(ph1.first, sw.well_labels);
    EXPECT_TRUE(wstats.size() == 6);
    // Well 1 must be at TOP (y < cy, x near cx); Well 2 upper-right (x > cx, y < cy); Well 4 bottom (y > cy)
    EXPECT_TRUE(wstats[0].centroid_y < hole_c.y - 50.0f);
    EXPECT_TRUE(wstats[1].centroid_x > hole_c.x + 40.0f && wstats[1].centroid_y < hole_c.y);
    EXPECT_TRUE(wstats[3].centroid_y > hole_c.y + 50.0f);

    // Rounded corners (fillet radius = 0.06 * R_hole) must strictly trim corners AND match analytical well_rois!
    scfg.corner_radius = 0.06f * R_hole;
    auto sw_round = buildSectorWells(TW, TH, hole_c, R_hole, al1.center_img, al1.angle_deg, scfg);
    EXPECT_TRUE(sw_round.valid && sw_round.n_wells == 6 && sw_round.well_rois.size() == 6);
    auto wstats_r = measureRegions(ph1.first, sw_round.well_labels);
    EXPECT_TRUE(wstats_r.size() == 6);
    auto poly_lbl = roisToLabels(sw_round.well_rois, TW, TH);
    int inter_px = 0, union_px = 0;
    for (size_t i = 0; i < sw_round.well_labels.size(); ++i) {
        const bool a = sw_round.well_labels.data[i] > 0;
        const bool b = poly_lbl.data[i] > 0;
        if (a && b) ++inter_px;
        if (a || b) ++union_px;
    }
    const double round_iou = (union_px > 0) ? (static_cast<double>(inter_px) / static_cast<double>(union_px)) : 0.0;
    EXPECT_TRUE(wstats_r[0].area < wstats[0].area && wstats_r[0].area > 0.75 * wstats[0].area);
    EXPECT_TRUE(round_iou > 0.97);

    // 6. Generic Grayscale Morphology: bright thin-line erasure, affine exposure invariance & Box exactness
    {
        const int GW = 64, GH = 64;
        fia::ImageF32 gimg(GW, GH, 100.0f);
        // Dark bead rectangle [12..52] x [20..44] at intensity 15
        for (int y = 20; y <= 44; ++y) {
            for (int x = 12; x <= 52; ++x) {
                gimg.at(x, y) = 15.0f;
            }
        }
        // 3-px wide bright dust line (x = 30..32) slicing right through the dark bead!
        for (int y = 18; y <= 46; ++y) {
            for (int x = 30; x <= 32; ++x) {
                gimg.at(x, y) = 95.0f;
            }
        }
        // Disk opening (radius = 3) must erase the 3-px bright line while preserving dark interior & bright exterior!
        auto opened = grayOpen(gimg, 3, StructElemShape::Disk);
        EXPECT_NEAR(opened.at(31, 32), 15.0f, 1e-4f);  // Bright line completely erased!
        EXPECT_NEAR(opened.at(20, 32), 15.0f, 1e-4f);  // Dark interior untouched!
        EXPECT_NEAR(opened.at(5, 5), 100.0f, 1e-4f);   // Bright fluid untouched!
        EXPECT_NEAR(opened.at(12, 32), 15.0f, 1e-4f);  // Boundary edge unshifted!
        EXPECT_NEAR(opened.at(11, 32), 100.0f, 1e-4f); // Just outside boundary unshifted!

        // White top-hat isolates the bright dust line cleanly!
        auto th = grayTopHat(gimg, 3, StructElemShape::Disk);
        EXPECT_NEAR(th.at(31, 32), 80.0f, 1e-4f);
        EXPECT_NEAR(th.at(5, 5), 0.0f, 1e-4f);

        // Strict affine exposure invariance: grayOpen(a*I + b) == a*grayOpen(I) + b
        fia::ImageF32 g_scaled(GW, GH, 0.0f);
        const float a = 3.25f, b = 18.5f;
        for (size_t i = 0; i < gimg.size(); ++i) g_scaled.data[i] = a * gimg.data[i] + b;
        auto opened_sc = grayOpen(g_scaled, 3, StructElemShape::Disk);
        for (size_t i = 0; i < opened.size(); ++i) {
            EXPECT_NEAR(opened_sc.data[i], a * opened.data[i] + b, 1e-3f);
        }

        // Exactness of O(1) Box van Herk vs naive reference + grayClose / grayBlackHat
        auto b_er = grayErode(gimg, 2, StructElemShape::Box);
        auto b_di = grayDilate(gimg, 2, StructElemShape::Box);
        for (int y = 0; y < GH; ++y) {
            for (int x = 0; x < GW; ++x) {
                float mn = 1e30f, mx = -1e30f;
                for (int dy = -2; dy <= 2; ++dy) {
                    const int ny = std::min(std::max(y + dy, 0), GH - 1);
                    for (int dx = -2; dx <= 2; ++dx) {
                        const int nx = std::min(std::max(x + dx, 0), GW - 1);
                        mn = std::min(mn, gimg.at(nx, ny));
                        mx = std::max(mx, gimg.at(nx, ny));
                    }
                }
                EXPECT_NEAR(b_er.at(x, y), mn, 1e-5f);
                EXPECT_NEAR(b_di.at(x, y), mx, 1e-5f);
            }
        }
        auto bh = grayBlackHat(gimg, 2, StructElemShape::Cross);
        EXPECT_TRUE(bh.width == GW && bh.height == GH);
    }
}

void testBackgroundNoiseAndMeasureFocus() {
    using namespace fia::tools;
    const int W = 128, H = 128;

    // 1. Bright-on-dark fluorescent-like circle & bright internal beads on quantized dark background
    fia::ImageF32 fluor(W, H, 5.0f);
    fia::MaskU8 reg_mask(W, H, 0);
    fia::MaskU8 noise_mask(W, H, 0);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const float dx = static_cast<float>(x) - 64.0f;
            const float dy = static_cast<float>(y) - 64.0f;
            const float r = std::hypot(dx, dy);
            // Non-zero quantized background variation outside tube + bright outer outlier speck
            const float bg = 5.0f + static_cast<float>((x * 7 + y * 13) % 5) * 0.4f;
            float val = bg;
            if (r <= 40.0f) {
                reg_mask.at(x, y) = 1;
                // Crisp well + bead features inside tube
                const float spot1 = 90.0f * std::exp(-0.5f * ((dx - 12.0f)*(dx - 12.0f) + dy*dy) / 16.0f);
                const float spot2 = 70.0f * (std::abs(dx + 12.0f) < 6.0f && std::abs(dy) < 10.0f ? 1.0f : 0.0f);
                val = 15.0f + spot1 + spot2 + (((x * 3 + y) % 3 == 0) ? 1.0f : 0.0f);
            } else if (r >= 46.0f && r <= 56.0f) {
                noise_mask.at(x, y) = 1;
            }
            if (x == 110 && y == 110) val = 250.0f; // hot dust outlier in exterior
            fluor.at(x, y) = val;
        }
    }

    // Explicit noise mask & RBF auto-noise should both locate finite non-zero noise cleanly
    auto gf0 = computeGradientField2D(fluor, 0.6f);
    fia::ImageF32 gmag(W, H, 0.0f);
    for (int y = 1; y < H - 1; ++y) {
        for (int x = 1; x < W - 1; ++x) {
            gmag.at(x, y) = std::hypot(gf0.gx.at(x, y), gf0.gy.at(x, y));
        }
    }
    auto bn_mask = estimateBackgroundNoise(gmag, &noise_mask, &fluor);
    auto bn_rbf = estimateBackgroundNoise(gmag, nullptr, &fluor);
    EXPECT_TRUE(bn_mask.source == "mask_weighted" && bn_mask.count >= 16);
    EXPECT_TRUE(bn_rbf.source == "rbf_weighted" && bn_rbf.count >= 16 && !bn_rbf.bg_mask.empty());
    EXPECT_NEAR(bn_mask.mode, bn_rbf.mode, 0.5);

    // Measure focus: masked & auto modes
    auto f_sharp_m = measureFocus(fluor, &reg_mask, &noise_mask, 1.5f);
    auto f_sharp_a = measureFocus(fluor, nullptr, nullptr, 1.5f);
    auto f_nosmooth = measureFocus(fluor, &reg_mask, &noise_mask, 0.0f);
    EXPECT_TRUE(!f_sharp_m.low_signal && f_sharp_m.focus > 0.01f && f_sharp_m.snr >= 2.5f);
    EXPECT_TRUE(!f_sharp_a.low_signal && f_sharp_a.focus > 0.005f);
    EXPECT_TRUE(f_nosmooth.focus > 0.01f);

    // Strict positive-affine exposure invariance (I' = 5*I + 10)
    fia::ImageF32 fluor_scaled(W, H, 0.0f);
    for (size_t i = 0; i < fluor.size(); ++i) fluor_scaled.data[i] = 5.0f * fluor.data[i] + 10.0f;
    auto f_sc_m = measureFocus(fluor_scaled, &reg_mask, &noise_mask, 1.5f);
    auto f_sc_a = measureFocus(fluor_scaled, nullptr, nullptr, 1.5f);
    EXPECT_NEAR(f_sc_m.focus, f_sharp_m.focus, 5e-4);
    EXPECT_NEAR(f_sc_a.focus, f_sharp_a.focus, 5e-4);

    // Strict monotonic decrease under optical Gaussian blur (0 -> 1.2 -> 2.8 px) in BOTH modes
    auto f_blur1 = gaussianBlur2D(fluor, 1.2f, 1.2f);
    auto f_blur2 = gaussianBlur2D(fluor, 2.8f, 2.8f);
    auto q_b1_m = measureFocus(f_blur1, &reg_mask, &noise_mask, 1.5f);
    auto q_b2_m = measureFocus(f_blur2, &reg_mask, &noise_mask, 1.5f);
    auto q_b1_a = measureFocus(f_blur1, nullptr, nullptr, 1.5f);
    auto q_b2_a = measureFocus(f_blur2, nullptr, nullptr, 1.5f);
    EXPECT_TRUE(f_sharp_m.focus > q_b1_m.focus && q_b1_m.focus > q_b2_m.focus);
    EXPECT_TRUE(f_sharp_a.focus > q_b1_a.focus && q_b1_a.focus > q_b2_a.focus);

    // Brightfield (dark-on-bright) monotonic blur test in auto mode
    fia::ImageF32 bf(W, H, 220.0f);
    for (size_t i = 0; i < bf.size(); ++i) bf.data[i] = 240.0f - fluor.data[i];
    auto bf_b1 = gaussianBlur2D(bf, 1.2f, 1.2f);
    auto bf_b2 = gaussianBlur2D(bf, 2.8f, 2.8f);
    auto bf_0 = measureFocus(bf, nullptr, nullptr, 1.5f);
    auto bf_1 = measureFocus(bf_b1, nullptr, nullptr, 1.5f);
    auto bf_2 = measureFocus(bf_b2, nullptr, nullptr, 1.5f);
    EXPECT_TRUE(!bf_0.low_signal && bf_0.focus > bf_1.focus && bf_1.focus > bf_2.focus);

    // Custom min_snr toggles low_signal cleanly without altering snr/focus
    auto f_strict = measureFocus(fluor, &reg_mask, &noise_mask, 1.5f, f_sharp_m.snr + 1.0f);
    EXPECT_TRUE(f_strict.low_signal && std::abs(f_strict.focus - f_sharp_m.focus) < 1e-6f);

    // Flat image triggers low_signal == true
    fia::ImageF32 flat(W, H, 42.0f);
    auto f_flat = measureFocus(flat);
    EXPECT_TRUE(f_flat.low_signal && f_flat.focus == 0.0f);
}

} // namespace

int main() {
    testColorAndCropRotate();
    testOrientedPatchAndGeometryRoundTrip();
    testIntegralImageAndStripeFilterExactness();
    testConnectedRegionsOrientationAndOtsu();
    testPentadiagonalALSAndSignalPrimitives();
    testExtendedVectorAndBackgroundTools();
    testResultPacketJsonSerialization();
    testColorCalibPrimitives();
    testEdgeSnapAllThreeMethodsAndQuadRect();
    testBlobSnapClosedSplinesAndTargetShapes();
    testMorphologyRoiAndParallelMeasure();
    testLabelMorphologyAndImageMath();
    testJexPortedAlgorithms();
    testSymmetryAndRadonAlignment();
    testBackgroundNoiseAndMeasureFocus();

    if (g_failures == 0) {
        std::cout << "[PASS] All fia::tools unit tests passed!\n";
        runBenchmarks();
        return 0;
    }
    std::cerr << "[FAIL] " << g_failures << " assertion(s) failed.\n";
    return 1;
}
