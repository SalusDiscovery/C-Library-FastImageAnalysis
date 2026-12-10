#include "fia/tools/color.hpp"
#include "fia/tools/color_calib.hpp"
#include "fia/tools/computer.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/geometry.hpp"
#include "fia/tools/result.hpp"
#include "fia/tools/signal.hpp"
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

    if (g_failures == 0) {
        std::cout << "[PASS] All fia::tools unit tests passed!\n";
        runBenchmarks();
        return 0;
    }
    std::cerr << "[FAIL] " << g_failures << " assertion(s) failed.\n";
    return 1;
}
