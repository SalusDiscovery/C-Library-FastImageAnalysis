#include "fia/tools/blob_snap.hpp"
#include "fia/tools/param_checks_autogen.hpp"
#include "fia/tools/snap_engine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace fia {
namespace tools {

namespace {

constexpr float kPi = 3.14159265358979323846f;

inline float clampf(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int clampi(int v, int lo, int hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int wrapIdx(int i, int n) {
    int r = i % n;
    return (r < 0) ? (r + n) : r;
}

inline Point2f mapToImg(Point2f p, const Homography3x3* H) {
    return (H && H->valid) ? H->map(p) : p;
}

SnapEngineParams toEngineParams(const BlobSnapConfig& cfg) {
    SnapEngineParams ep;
    ep.input_mode = cfg.input_mode;
    ep.polarity = cfg.polarity;
    ep.adaptive_noise = cfg.adaptive_noise;
    ep.noise_mult = cfg.noise_mult;
    ep.intensity_edge_frac = cfg.intensity_edge_frac;
    ep.min_edge_strength = cfg.min_edge_strength;
    ep.min_step_contrast = cfg.min_step_contrast;
    ep.intensity_step_frac = cfg.intensity_step_frac;
    ep.outer_step_lo = cfg.outer_step_lo;
    ep.outer_step_hi = cfg.outer_step_hi;
    ep.edge_saturation = cfg.edge_saturation;
    ep.min_uniformity = cfg.min_uniformity;
    ep.region_sigma_mult = cfg.interior_sigma_mult;
    ep.robust_mode = cfg.robust_mode;
    ep.robust_delta = cfg.robust_delta;
    ep.robust_power_p = cfg.robust_power_p;
    ep.consistency_weighting = cfg.consistency_weighting;
    return ep;
}

// Acquire either the caller's precomputed GradientField2D (if it covers the ROI) or build a tight padded ROI field.
const GradientField2D& acquireGradientField(const ImageF32& img,
                                            const Rect& roi,
                                            const BlobSnapConfig& cfg,
                                            const GradientField2D* precomputed,
                                            GradientField2D& owned_storage) {
    if (precomputed && !precomputed->empty() &&
        precomputed->roi_x <= roi.x &&
        precomputed->roi_y <= roi.y &&
        precomputed->roi_x + precomputed->width >= roi.x + roi.width &&
        precomputed->roi_y + precomputed->height >= roi.y + roi.height) {
        return *precomputed;
    }
    const float sigma = (cfg.input_mode == EdgeInputMode::PreFilteredEdge)
                            ? 0.0f
                            : std::max(0.0f, cfg.grad_sigma);
    owned_storage = computeGradientField2D(img, sigma, roi);
    return owned_storage;
}

// ============================================================================
// Closed Periodic Uniform Cubic B-Spline Geometry & Fast O(K) Linear Solvers
// ============================================================================

struct BSplineEval {
    Point2f pos = {};
    Point2f d1 = {};
    Point2f d2 = {};
    Point2f normal = {}; // Outward unit normal when winding has positive shoelace area
    float speed = 0.0f;
    float kappa = 0.0f;  // Signed curvature (+ convex, - concave)
};

inline void cubicBSplineBasis(float tau, float b[4], float db[4], float d2b[4]) {
    const float t = tau;
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float omt = 1.0f - t;
    b[0] = (omt * omt * omt) / 6.0f;
    b[1] = (3.0f * t3 - 6.0f * t2 + 4.0f) / 6.0f;
    b[2] = (-3.0f * t3 + 3.0f * t2 + 3.0f * t + 1.0f) / 6.0f;
    b[3] = t3 / 6.0f;

    db[0] = -0.5f * omt * omt;
    db[1] =  1.5f * t2 - 2.0f * t;
    db[2] = -1.5f * t2 + t + 0.5f;
    db[3] =  0.5f * t2;

    d2b[0] =  omt;
    d2b[1] =  3.0f * t - 2.0f;
    d2b[2] = -3.0f * t + 1.0f;
    d2b[3] =  t;
}

BSplineEval evalBSplineSpan(const std::vector<Point2f>& P, int span_i, float tau) {
    const int K = static_cast<int>(P.size());
    float b[4], db[4], d2b[4];
    cubicBSplineBasis(tau, b, db, d2b);

    BSplineEval ev;
    for (int m = 0; m < 4; ++m) {
        const Point2f& pt = P[static_cast<size_t>(wrapIdx(span_i + m - 1, K))];
        ev.pos.x += b[m] * pt.x;
        ev.pos.y += b[m] * pt.y;
        ev.d1.x  += db[m] * pt.x;
        ev.d1.y  += db[m] * pt.y;
        ev.d2.x  += d2b[m] * pt.x;
        ev.d2.y  += d2b[m] * pt.y;
    }
    ev.speed = std::hypot(ev.d1.x, ev.d1.y);
    if (ev.speed > 1e-6f) {
        ev.normal = {ev.d1.y / ev.speed, -ev.d1.x / ev.speed};
        ev.kappa = (ev.d1.x * ev.d2.y - ev.d1.y * ev.d2.x) /
                   (ev.speed * ev.speed * ev.speed);
    } else {
        ev.normal = {1.0f, 0.0f};
        ev.kappa = 0.0f;
    }
    return ev;
}

float signedAreaPoly(const std::vector<Point2f>& pts) {
    const int n = static_cast<int>(pts.size());
    if (n < 3) return 0.0f;
    double sum = 0.0;
    for (int i = 0; i < n; ++i) {
        const Point2f& a = pts[static_cast<size_t>(i)];
        const Point2f& b = pts[static_cast<size_t>((i + 1) % n)];
        sum += static_cast<double>(a.x) * static_cast<double>(b.y) -
               static_cast<double>(b.x) * static_cast<double>(a.y);
    }
    return static_cast<float>(0.5 * sum);
}

void ensurePositiveArea(std::vector<Point2f>& pts) {
    if (signedAreaPoly(pts) < 0.0f) {
        std::reverse(pts.begin(), pts.end());
    }
}

void computePolygonMetrics(const std::vector<Point2f>& pts,
                           float& out_area,
                           float& out_perimeter,
                           Point2f& out_centroid) {
    const int n = static_cast<int>(pts.size());
    if (n < 3) {
        out_area = 0.0f;
        out_perimeter = 0.0f;
        out_centroid = {};
        return;
    }
    double a2 = 0.0, cx = 0.0, cy = 0.0, perim = 0.0;
    for (int i = 0; i < n; ++i) {
        const Point2f& p0 = pts[static_cast<size_t>(i)];
        const Point2f& p1 = pts[static_cast<size_t>((i + 1) % n)];
        const double cross = static_cast<double>(p0.x) * static_cast<double>(p1.y) -
                             static_cast<double>(p1.x) * static_cast<double>(p0.y);
        a2 += cross;
        cx += (static_cast<double>(p0.x) + static_cast<double>(p1.x)) * cross;
        cy += (static_cast<double>(p0.y) + static_cast<double>(p1.y)) * cross;
        perim += std::hypot(static_cast<double>(p1.x - p0.x), static_cast<double>(p1.y - p0.y));
    }
    out_area = static_cast<float>(0.5 * std::abs(a2));
    out_perimeter = static_cast<float>(perim);
    if (std::abs(a2) > 1e-8) {
        out_centroid = {static_cast<float>(cx / (3.0 * a2)), static_cast<float>(cy / (3.0 * a2))};
    } else {
        double sx = 0.0, sy = 0.0;
        for (const auto& p : pts) { sx += p.x; sy += p.y; }
        out_centroid = {static_cast<float>(sx / n), static_cast<float>(sy / n)};
    }
}

std::vector<double> solveTridiagUnitOff(const std::vector<double>& diag, const std::vector<double>& rhs) {
    const int n = static_cast<int>(diag.size());
    std::vector<double> c(static_cast<size_t>(n), 0.0);
    std::vector<double> x(static_cast<size_t>(n), 0.0);
    double inv_b = 1.0 / diag[0];
    c[0] = inv_b;
    x[0] = rhs[0] * inv_b;
    for (int i = 1; i < n; ++i) {
        const double denom = diag[static_cast<size_t>(i)] - c[static_cast<size_t>(i - 1)];
        inv_b = 1.0 / denom;
        c[static_cast<size_t>(i)] = (i + 1 < n) ? inv_b : 0.0;
        x[static_cast<size_t>(i)] = (rhs[static_cast<size_t>(i)] - x[static_cast<size_t>(i - 1)]) * inv_b;
    }
    for (int i = n - 2; i >= 0; --i) {
        x[static_cast<size_t>(i)] -= c[static_cast<size_t>(i)] * x[static_cast<size_t>(i + 1)];
    }
    return x;
}

bool solveDenseSPD(int n, std::vector<double> A, const std::vector<double>& b, std::vector<double>& x) {
    x.assign(static_cast<size_t>(n), 0.0);
    std::vector<double> L(static_cast<size_t>(n * n), 0.0);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j <= i; ++j) {
            double s = A[static_cast<size_t>(i * n + j)];
            for (int k = 0; k < j; ++k) {
                s -= L[static_cast<size_t>(i * n + k)] * L[static_cast<size_t>(j * n + k)];
            }
            if (i == j) {
                if (s <= 1e-12) s = 1e-12;
                L[static_cast<size_t>(i * n + j)] = std::sqrt(s);
            } else {
                L[static_cast<size_t>(i * n + j)] = s / L[static_cast<size_t>(j * n + j)];
            }
        }
    }
    std::vector<double> y(static_cast<size_t>(n), 0.0);
    for (int i = 0; i < n; ++i) {
        double s = b[static_cast<size_t>(i)];
        for (int k = 0; k < i; ++k) s -= L[static_cast<size_t>(i * n + k)] * y[static_cast<size_t>(k)];
        y[static_cast<size_t>(i)] = s / L[static_cast<size_t>(i * n + i)];
    }
    for (int i = n - 1; i >= 0; --i) {
        double s = y[static_cast<size_t>(i)];
        for (int k = i + 1; k < n; ++k) s -= L[static_cast<size_t>(k * n + i)] * x[static_cast<size_t>(k)];
        x[static_cast<size_t>(i)] = s / L[static_cast<size_t>(i * n + i)];
    }
    return true;
}

// Exact O(K) cyclic heptadiagonal symmetric SPD solver (half-bandwidth 3).
std::vector<double> solveCyclicHeptadiagonalSPD(int K,
                                                const std::vector<std::array<double, 4>>& bands,
                                                const std::vector<double>& rhs) {
    if (K <= 0) return {};
    if (K <= 7) {
        std::vector<double> A(static_cast<size_t>(K * K), 0.0);
        for (int i = 0; i < K; ++i) {
            A[static_cast<size_t>(i * K + i)] += bands[static_cast<size_t>(i)][0];
            for (int d = 1; d <= 3; ++d) {
                const int j = (i + d) % K;
                const double v = bands[static_cast<size_t>(i)][static_cast<size_t>(d)];
                A[static_cast<size_t>(i * K + j)] += v;
                A[static_cast<size_t>(j * K + i)] += v;
            }
        }
        std::vector<double> x;
        solveDenseSPD(K, A, rhs, x);
        return x;
    }

    const int n = K - 3;
    std::vector<std::array<double, 4>> L(static_cast<size_t>(n), {0.0, 0.0, 0.0, 0.0});
    auto getHAA = [&](int r, int c) -> double {
        if (r > c) std::swap(r, c);
        const int d = c - r;
        if (d > 3) return 0.0;
        return bands[static_cast<size_t>(r)][static_cast<size_t>(d)];
    };

    for (int i = 0; i < n; ++i) {
        const int j_lo = std::max(0, i - 3);
        for (int j = j_lo; j <= i; ++j) {
            double s = getHAA(i, j);
            const int k_lo = std::max(0, i - 3);
            for (int k = k_lo; k < j; ++k) {
                s -= L[static_cast<size_t>(i)][static_cast<size_t>(i - k)] *
                     L[static_cast<size_t>(j)][static_cast<size_t>(j - k)];
            }
            if (i == j) {
                if (s <= 1e-12) s = 1e-12;
                L[static_cast<size_t>(i)][0] = std::sqrt(s);
            } else {
                L[static_cast<size_t>(i)][static_cast<size_t>(i - j)] = s / L[static_cast<size_t>(j)][0];
            }
        }
    }

    auto solveHAA = [&](const std::vector<double>& b_in) -> std::vector<double> {
        std::vector<double> y(static_cast<size_t>(n), 0.0);
        for (int i = 0; i < n; ++i) {
            double s = b_in[static_cast<size_t>(i)];
            const int k_lo = std::max(0, i - 3);
            for (int k = k_lo; k < i; ++k) {
                s -= L[static_cast<size_t>(i)][static_cast<size_t>(i - k)] * y[static_cast<size_t>(k)];
            }
            y[static_cast<size_t>(i)] = s / L[static_cast<size_t>(i)][0];
        }
        std::vector<double> x(static_cast<size_t>(n), 0.0);
        for (int i = n - 1; i >= 0; --i) {
            double s = y[static_cast<size_t>(i)];
            const int k_hi = std::min(n - 1, i + 3);
            for (int k = i + 1; k <= k_hi; ++k) {
                s -= L[static_cast<size_t>(k)][static_cast<size_t>(k - i)] * x[static_cast<size_t>(k)];
            }
            x[static_cast<size_t>(i)] = s / L[static_cast<size_t>(i)][0];
        }
        return x;
    };

    std::array<std::vector<double>, 3> H_AB;
    for (int c = 0; c < 3; ++c) {
        H_AB[static_cast<size_t>(c)].assign(static_cast<size_t>(n), 0.0);
        for (int r = 0; r < 3; ++r) {
            const int d = r + 3 - c;
            if (d >= 1 && d <= 3) {
                H_AB[static_cast<size_t>(c)][static_cast<size_t>(r)] +=
                    bands[static_cast<size_t>(n + c)][static_cast<size_t>(d)];
            }
        }
        for (int r = std::max(0, n - 3); r < n; ++r) {
            const int d = (n + c) - r;
            if (d >= 1 && d <= 3) {
                H_AB[static_cast<size_t>(c)][static_cast<size_t>(r)] +=
                    bands[static_cast<size_t>(r)][static_cast<size_t>(d)];
            }
        }
    }

    std::vector<double> gA(rhs.begin(), rhs.begin() + n);
    std::vector<double> y = solveHAA(gA);
    std::array<std::vector<double>, 3> Z;
    for (int c = 0; c < 3; ++c) Z[static_cast<size_t>(c)] = solveHAA(H_AB[static_cast<size_t>(c)]);

    std::vector<double> S(9, 0.0);
    std::vector<double> rB(3, 0.0);
    for (int a = 0; a < 3; ++a) {
        double dot_y = 0.0;
        for (int i = 0; i < n; ++i) dot_y += H_AB[static_cast<size_t>(a)][static_cast<size_t>(i)] * y[static_cast<size_t>(i)];
        rB[static_cast<size_t>(a)] = rhs[static_cast<size_t>(n + a)] - dot_y;

        for (int c = a; c < 3; ++c) {
            double hbb = bands[static_cast<size_t>(n + a)][static_cast<size_t>(c - a)];
            double dot_z = 0.0;
            for (int i = 0; i < n; ++i) {
                dot_z += H_AB[static_cast<size_t>(a)][static_cast<size_t>(i)] * Z[static_cast<size_t>(c)][static_cast<size_t>(i)];
            }
            S[static_cast<size_t>(a * 3 + c)] = hbb - dot_z;
            S[static_cast<size_t>(c * 3 + a)] = hbb - dot_z;
        }
    }

    std::vector<double> alphaB;
    solveDenseSPD(3, S, rB, alphaB);

    std::vector<double> alpha(static_cast<size_t>(K), 0.0);
    for (int i = 0; i < n; ++i) {
        alpha[static_cast<size_t>(i)] = y[static_cast<size_t>(i)] -
            (Z[0][static_cast<size_t>(i)] * alphaB[0] +
             Z[1][static_cast<size_t>(i)] * alphaB[1] +
             Z[2][static_cast<size_t>(i)] * alphaB[2]);
    }
    for (int c = 0; c < 3; ++c) alpha[static_cast<size_t>(n + c)] = alphaB[static_cast<size_t>(c)];
    return alpha;
}

inline void addCyclicBand(std::vector<std::array<double, 4>>& bands, int K, int i, int j, double val) {
    const int ii = wrapIdx(i, K);
    const int jj = wrapIdx(j, K);
    if (ii == jj) {
        bands[static_cast<size_t>(ii)][0] += val;
        return;
    }
    const int fwd = wrapIdx(jj - ii, K);
    const int bwd = wrapIdx(ii - jj, K);
    if (fwd <= 3 && fwd <= bwd) {
        bands[static_cast<size_t>(ii)][static_cast<size_t>(fwd)] += val;
    } else if (bwd <= 3) {
        bands[static_cast<size_t>(jj)][static_cast<size_t>(bwd)] += val;
    }
}

void addBendingPenalty(std::vector<std::array<double, 4>>& bands, int K, double lambda) {
    if (lambda <= 0.0 || K < 4) return;
    const int off[3] = {-1, 0, 1};
    const double w[3] = {1.0, -2.0, 1.0};
    for (int k = 0; k < K; ++k) {
        for (int a = 0; a < 3; ++a) {
            const int ia = wrapIdx(k + off[a], K);
            bands[static_cast<size_t>(ia)][0] += lambda * w[a] * w[a];
            for (int b = a + 1; b < 3; ++b) {
                const int ib = wrapIdx(k + off[b], K);
                addCyclicBand(bands, K, ia, ib, lambda * w[a] * w[b]);
            }
        }
    }
}

inline float cross2D(Point2f a, Point2f b, Point2f c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool segmentsIntersect(Point2f a, Point2f b, Point2f c, Point2f d) {
    if (std::max(a.x, b.x) < std::min(c.x, d.x) || std::max(c.x, d.x) < std::min(a.x, b.x) ||
        std::max(a.y, b.y) < std::min(c.y, d.y) || std::max(c.y, d.y) < std::min(a.y, b.y)) {
        return false;
    }
    const float d1 = cross2D(a, b, c);
    const float d2 = cross2D(a, b, d);
    const float d3 = cross2D(c, d, a);
    const float d4 = cross2D(c, d, b);
    return ((d1 > 0.0f && d2 < 0.0f) || (d1 < 0.0f && d2 > 0.0f)) &&
           ((d3 > 0.0f && d4 < 0.0f) || (d3 < 0.0f && d4 > 0.0f));
}

bool hasSelfIntersection(const std::vector<Point2f>& poly) {
    const int n = static_cast<int>(poly.size());
    if (n < 4) return false;
    for (int i = 0; i < n; ++i) {
        const Point2f a = poly[static_cast<size_t>(i)];
        const Point2f b = poly[static_cast<size_t>((i + 1) % n)];
        for (int j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1) continue;
            const Point2f c = poly[static_cast<size_t>(j)];
            const Point2f d = poly[static_cast<size_t>((j + 1) % n)];
            if (segmentsIntersect(a, b, c, d)) return true;
        }
    }
    return false;
}

// ============================================================================
// Redistribution & Initial B-Spline Fitting
// ============================================================================

struct DenseCurveSample {
    Point2f pos = {};
    float s = 0.0f;
    float kappa = 0.0f;
};

std::vector<DenseCurveSample> sampleDenseClosedBSpline(const std::vector<Point2f>& P, int sub = 12) {
    const int K = static_cast<int>(P.size());
    const int N = K * sub;
    std::vector<DenseCurveSample> out(static_cast<size_t>(N));
    float s_acc = 0.0f;
    for (int i = 0; i < K; ++i) {
        for (int m = 0; m < sub; ++m) {
            const int idx = i * sub + m;
            const float tau = static_cast<float>(m) / static_cast<float>(sub);
            const BSplineEval ev = evalBSplineSpan(P, i, tau);
            if (idx > 0) {
                s_acc += std::hypot(ev.pos.x - out[static_cast<size_t>(idx - 1)].pos.x,
                                    ev.pos.y - out[static_cast<size_t>(idx - 1)].pos.y);
            }
            out[static_cast<size_t>(idx)] = {ev.pos, s_acc, ev.kappa};
        }
    }
    return out;
}

std::vector<Point2f> redistributeBSpline(const std::vector<Point2f>& P,
                                         const BlobSnapConfig& cfg,
                                         Point2f& io_anchor,
                                         bool has_anchor) {
    const int K_old = static_cast<int>(P.size());
    if (K_old < 4) return P;

    constexpr int kSub = 12;
    auto dense = sampleDenseClosedBSpline(P, kSub);
    const int N = static_cast<int>(dense.size());
    const float close_seg = std::hypot(dense[0].pos.x - dense[static_cast<size_t>(N - 1)].pos.x,
                                       dense[0].pos.y - dense[static_cast<size_t>(N - 1)].pos.y);
    const float total_len = dense[static_cast<size_t>(N - 1)].s + close_seg;
    if (total_len < 1e-3f) return P;

    const float h_max = std::max(2.0f, cfg.handle_spacing);
    const int K_min = std::max(4, cfg.min_control_points);
    const int K_max = std::max(K_min, cfg.max_control_points);
    const int K_new = clampi(static_cast<int>(std::ceil(total_len / h_max)), K_min, K_max);

    int start_idx = 0;
    bool use_max_curv_anchor = false;
    if (cfg.redistribute_mode == SplineRedistributeMode::MaxCurvatureAnchored) {
        std::vector<float> abs_k(static_cast<size_t>(N));
        int best_k_idx = 0;
        float max_k = -1.0f;
        for (int i = 0; i < N; ++i) {
            const float ak = std::abs(dense[static_cast<size_t>(i)].kappa);
            abs_k[static_cast<size_t>(i)] = ak;
            if (ak > max_k) {
                max_k = ak;
                best_k_idx = i;
            }
        }
        const float med_k = snapMedianOf(abs_k);
        if (max_k > 1.85f * std::max(med_k, 0.25f / h_max)) {
            start_idx = best_k_idx;
            use_max_curv_anchor = true;
        }
    }
    if (!use_max_curv_anchor && has_anchor) {
        float best_d2 = std::numeric_limits<float>::max();
        for (int i = 0; i < N; ++i) {
            const float dx = dense[static_cast<size_t>(i)].pos.x - io_anchor.x;
            const float dy = dense[static_cast<size_t>(i)].pos.y - io_anchor.y;
            const float d2 = dx * dx + dy * dy;
            if (d2 < best_d2) {
                best_d2 = d2;
                start_idx = i;
            }
        }
    }

    const float w_k = (cfg.redistribute_mode == SplineRedistributeMode::UniformPhaseLocked)
                          ? 0.0f
                          : std::max(0.0f, cfg.curvature_weight);
    std::vector<float> cum_m(static_cast<size_t>(N + 1), 0.0f);
    for (int step = 0; step < N; ++step) {
        const int i0 = (start_idx + step) % N;
        const int i1 = (start_idx + step + 1) % N;
        const float ds = std::hypot(dense[static_cast<size_t>(i1)].pos.x - dense[static_cast<size_t>(i0)].pos.x,
                                    dense[static_cast<size_t>(i1)].pos.y - dense[static_cast<size_t>(i0)].pos.y);
        const float k_mid = 0.5f * (std::abs(dense[static_cast<size_t>(i0)].kappa) +
                                    std::abs(dense[static_cast<size_t>(i1)].kappa));
        const float boost = (w_k > 0.0f) ? std::min(2.0f, w_k * h_max * k_mid) : 0.0f;
        cum_m[static_cast<size_t>(step + 1)] = cum_m[static_cast<size_t>(step)] + ds * (1.0f + boost);
    }
    const float total_m = cum_m[static_cast<size_t>(N)];
    if (total_m < 1e-4f) return P;

    const float phase_offset = use_max_curv_anchor ? (0.5f * total_m / static_cast<float>(K_new)) : 0.0f;

    std::vector<Point2f> Q(static_cast<size_t>(K_new));
    int cursor = 0;
    for (int k = 0; k < K_new; ++k) {
        float target = phase_offset + (static_cast<float>(k) / static_cast<float>(K_new)) * total_m;
        if (target >= total_m) target -= total_m;
        if (k == 0 || target < cum_m[static_cast<size_t>(cursor)]) cursor = 0;
        while (cursor + 1 < N && cum_m[static_cast<size_t>(cursor + 1)] < target) ++cursor;
        const float m0 = cum_m[static_cast<size_t>(cursor)];
        const float m1 = cum_m[static_cast<size_t>(cursor + 1)];
        const float frac = (m1 > m0 + 1e-6f) ? clampf((target - m0) / (m1 - m0), 0.0f, 1.0f) : 0.0f;
        const int i0 = (start_idx + cursor) % N;
        const int i1 = (start_idx + cursor + 1) % N;
        Q[static_cast<size_t>(k)] = {
            dense[static_cast<size_t>(i0)].pos.x * (1.0f - frac) + dense[static_cast<size_t>(i1)].pos.x * frac,
            dense[static_cast<size_t>(i0)].pos.y * (1.0f - frac) + dense[static_cast<size_t>(i1)].pos.y * frac
        };
    }

    ensurePositiveArea(Q);
    io_anchor = Q[0];
    return interpolateClosedBSpline(Q);
}

std::vector<Point2f> fitInitialBSplineFromPolygon(std::vector<Point2f> poly,
                                                  const BlobSnapConfig& cfg,
                                                  Point2f& out_anchor) {
    if (poly.size() < 3) return {};
    ensurePositiveArea(poly);
    const int N = static_cast<int>(poly.size());
    std::vector<float> cum(static_cast<size_t>(N + 1), 0.0f);
    for (int i = 0; i < N; ++i) {
        const Point2f& a = poly[static_cast<size_t>(i)];
        const Point2f& b = poly[static_cast<size_t>((i + 1) % N)];
        cum[static_cast<size_t>(i + 1)] = cum[static_cast<size_t>(i)] + std::hypot(b.x - a.x, b.y - a.y);
    }
    const float total_len = cum[static_cast<size_t>(N)];
    if (total_len < 1e-3f) return {};

    const float h_max = std::max(2.0f, cfg.handle_spacing);
    const int K_min = std::max(4, cfg.min_control_points);
    const int K_max = std::max(K_min, cfg.max_control_points);
    const int K = clampi(static_cast<int>(std::ceil(total_len / h_max)), K_min, K_max);

    std::vector<Point2f> Q(static_cast<size_t>(K));
    int cur = 0;
    for (int k = 0; k < K; ++k) {
        const float target = (static_cast<float>(k) / static_cast<float>(K)) * total_len;
        while (cur + 1 < N && cum[static_cast<size_t>(cur + 1)] < target) ++cur;
        const float s0 = cum[static_cast<size_t>(cur)];
        const float s1 = cum[static_cast<size_t>(cur + 1)];
        const float f = (s1 > s0 + 1e-6f) ? clampf((target - s0) / (s1 - s0), 0.0f, 1.0f) : 0.0f;
        const Point2f& a = poly[static_cast<size_t>(cur)];
        const Point2f& b = poly[static_cast<size_t>((cur + 1) % N)];
        Q[static_cast<size_t>(k)] = {a.x * (1.0f - f) + b.x * f, a.y * (1.0f - f) + b.y * f};
    }
    ensurePositiveArea(Q);
    out_anchor = Q[0];
    return interpolateClosedBSpline(Q);
}

// ============================================================================
// Shared Stage 1: Unified Outward/Inward Polar Local Saturated Radon on GradientField2D
// ============================================================================

struct PolarSweepResult {
    std::vector<Point2f> poly;     // Full M-point contour (valid hits + fallback)
    std::vector<Point2f> hits;     // Only rays where a true edge ridge was detected
    std::vector<uint8_t> ray_hit;  // Per-ray flag
    Point2f sweep_center = {};
    bool recentered = false;
    bool hit_max_radius = false;
};

// Exact distance from `origin` along unit ray `(ct, st)` to the boundary of enclosing circle `(roi_c, roi_r)`.
float rayDistanceToEnclosingCircle(Point2f origin, Point2f roi_c, float roi_r, float ct, float st) {
    const float dx = origin.x - roi_c.x;
    const float dy = origin.y - roi_c.y;
    const float b = dx * ct + dy * st;
    const float c = dx * dx + dy * dy - roi_r * roi_r;
    const float disc = b * b - c;
    if (disc <= 0.0f) return std::max(0.0f, roi_r - std::hypot(dx, dy));
    return std::max(0.0f, -b + std::sqrt(disc));
}

// Polarity-aware oblique-boosted edge magnitude from 2D gradient vector (Gx, Gy) along migration direction.
// Preserves full ||G|| for oblique edges up to ~70 deg while rejecting perpendicular & wrong-polarity edges.
inline float evalRayEdgeFromGrad2D(const GradientField2D& field,
                                   Point2f p_rect,
                                   Point2f u_r,
                                   bool outward,
                                   const BlobSnapConfig& cfg,
                                   const Homography3x3* H) {
    if (cfg.input_mode == EdgeInputMode::PreFilteredEdge) {
        return std::max(0.0f, sampleFieldSmoothRect(field, p_rect, H));
    }
    const Point2f g = sampleFieldGradRect(field, p_rect, H);
    const float g_rad = g.x * u_r.x + g.y * u_r.y;
    const float g_mig = outward ? g_rad : -g_rad;
    const float proj = snapProjectPolarity(g_mig, cfg.polarity);
    if (proj <= 1e-5f) return 0.0f;
    const float g_mag = std::hypot(g.x, g.y);
    if (g_mag <= 1e-5f) return 0.0f;
    const float cos_a = proj / g_mag;
    // Smoothly boost oblique aligned edges (cos_a in [0.25, 0.55]) up to full ||G||; reject perpendicular (cos_a < 0.25)
    const float boost = clampf((cos_a - 0.25f) / 0.30f, 0.0f, 1.0f);
    return proj + boost * (g_mag - proj);
}

// Estimate a point strictly inside the enclosed object when an inward ROI center lies outside the object!
bool estimateEnclosedObjectCenter(const GradientField2D& field,
                                  Point2f roi_c,
                                  float roi_r,
                                  const BlobSnapConfig& cfg,
                                  const SnapRegionModel& bg_model,
                                  const Homography3x3* H,
                                  Point2f& out_center) {
    if (cfg.input_mode == EdgeInputMode::PreFilteredEdge) return false;
    const float r_scan = std::max(3.0f, roi_r - 3.0f);
    const float step = std::max(1.5f, r_scan / 14.0f);
    const int ng = std::max(4, static_cast<int>(std::ceil(r_scan / step)));
    const float dev_thresh = std::max(0.85f * bg_model.eff_step_thresh, 2.5f * bg_model.sigma_val);

    double sum_w = 0.0, sum_x = 0.0, sum_y = 0.0;
    int cnt = 0;
    for (int dy = -ng; dy <= ng; ++dy) {
        for (int dx = -ng; dx <= ng; ++dx) {
            const float ox = static_cast<float>(dx) * step;
            const float oy = static_cast<float>(dy) * step;
            if (ox * ox + oy * oy > r_scan * r_scan) continue;
            const Point2f p = {roi_c.x + ox, roi_c.y + oy};
            const float v = sampleFieldSmoothRect(field, p, H);
            const float diff = v - bg_model.median_val;
            float fg = 0.0f;
            switch (cfg.polarity) {
                case EdgePolarity::StartAny:   fg = std::abs(diff); break;
                case EdgePolarity::StartDark:  fg = diff; break;  // Started dark (bg)  -> target object is lighter (v > bg)
                case EdgePolarity::StartLight: fg = -diff; break; // Started light (bg) -> target object is darker  (v < bg)
            }
            if (fg >= dev_thresh) {
                const double w = static_cast<double>(fg - dev_thresh + 1.0f);
                sum_w += w;
                sum_x += w * static_cast<double>(p.x);
                sum_y += w * static_cast<double>(p.y);
                ++cnt;
            }
        }
    }
    if (cnt < 4 || sum_w <= 1e-6) return false;
    const Point2f cand = {static_cast<float>(sum_x / sum_w), static_cast<float>(sum_y / sum_w)};
    if (std::hypot(cand.x - roi_c.x, cand.y - roi_c.y) >= roi_r - 2.0f) return false;
    out_center = cand;
    return true;
}

PolarSweepResult runPolarRadonSweepOnce(const GradientField2D& field,
                                        Point2f origin,
                                        Point2f roi_center,
                                        float roi_radius,
                                        bool clip_to_roi_circle,
                                        bool outward,
                                        const BlobSnapConfig& cfg,
                                        const SnapEngineParams& ep,
                                        const SnapRegionModel& model,
                                        const Homography3x3* H) {
    PolarSweepResult out;
    out.sweep_center = origin;

    const int M = std::max(24, cfg.polar_rays);
    const float dr = std::max(0.45f, cfg.step_v);
    const float max_span = clip_to_roi_circle
                               ? (roi_radius + std::hypot(origin.x - roi_center.x, origin.y - roi_center.y) + 2.0f)
                               : std::max(cfg.min_radius + 4.0f, cfg.max_radius);
    const int n_r = static_cast<int>(std::ceil(max_span / dr)) + 1;
    const int idx_min_global = clampi(static_cast<int>(std::ceil(cfg.min_radius / dr)), 2, std::max(2, n_r - 3));

    std::vector<std::vector<float>> smooth(static_cast<size_t>(M));
    std::vector<std::vector<float>> e_raw(static_cast<size_t>(M));
    std::vector<std::vector<float>> e_sat(static_cast<size_t>(M));
    std::vector<std::vector<uint8_t>> step_ok(static_cast<size_t>(M));
    std::vector<int> ray_idx_max(static_cast<size_t>(M), n_r - 2);

    for (int m = 0; m < M; ++m) {
        const float th = (2.0f * kPi * static_cast<float>(m)) / static_cast<float>(M);
        const float ct = std::cos(th), st = std::sin(th);
        const float r_lim = clip_to_roi_circle
                                ? rayDistanceToEnclosingCircle(origin, roi_center, roi_radius, ct, st)
                                : max_span;
        ray_idx_max[static_cast<size_t>(m)] = clampi(static_cast<int>(std::floor(r_lim / dr)),
                                                     idx_min_global, n_r - 2);

        smooth[static_cast<size_t>(m)].resize(static_cast<size_t>(n_r), 0.0f);
        e_raw[static_cast<size_t>(m)].resize(static_cast<size_t>(n_r), 0.0f);
        e_sat[static_cast<size_t>(m)].resize(static_cast<size_t>(n_r), 0.0f);
        for (int n = 0; n < n_r; ++n) {
            const float r = static_cast<float>(n) * dr;
            const Point2f p = {origin.x + r * ct, origin.y + r * st};
            smooth[static_cast<size_t>(m)][static_cast<size_t>(n)] = sampleFieldSmoothRect(field, p, H);
            const float er = evalRayEdgeFromGrad2D(field, p, {ct, st}, outward, cfg, H);
            e_raw[static_cast<size_t>(m)][static_cast<size_t>(n)] = er;
            e_sat[static_cast<size_t>(m)][static_cast<size_t>(n)] = snapSoftSaturate(er, cfg.edge_saturation);
        }
        step_ok[static_cast<size_t>(m)] = precomputeSustainedStepMask1D(smooth[static_cast<size_t>(m)], dr, ep, model, outward);
    }

    constexpr float kSlopes[5] = {-2.2f, -1.1f, 0.0f, 1.1f, 2.2f};
    const float sat_thresh = snapSoftSaturate(model.eff_edge_thresh, cfg.edge_saturation) * 0.72f;
    const int sweep_dir = outward ? 1 : -1;

    std::vector<float> radii(static_cast<size_t>(M), 0.0f);
    out.ray_hit.assign(static_cast<size_t>(M), 0u);
    int miss_cnt = 0;

    for (int m = 0; m < M; ++m) {
        const int r_hi = ray_idx_max[static_cast<size_t>(m)];
        const int iv_start = outward ? idx_min_global : std::max(idx_min_global, r_hi - 1);
        const int iv_end   = outward ? r_hi : idx_min_global;

        RadonRidgeHit hit = scanCyclicLocalRadonRidge(
            e_raw, e_sat, step_ok, m, 2, kSlopes, 5,
            iv_start, iv_end, sweep_dir, dr, sat_thresh, ep, model);

        // Region-homogeneity leak guard for soft/blurry edges if Radon threshold wasn't crossed
        if (!hit.found && cfg.input_mode == EdgeInputMode::RawIntensity && cfg.use_interior_guard) {
            const int look2 = std::max(1, static_cast<int>(std::round(1.5f / dr)));
            const int back4 = std::max(4, static_cast<int>(std::ceil(4.0f / dr)));
            for (int n = iv_start; (sweep_dir > 0) ? (n <= iv_end) : (n >= iv_end); n += sweep_dir) {
                const float dev = std::abs(smooth[static_cast<size_t>(m)][static_cast<size_t>(n)] - model.median_val);
                if (dev > model.region_tol) {
                    const int n2 = clampi(n + sweep_dir * look2, 0, n_r - 1);
                    if (std::abs(smooth[static_cast<size_t>(m)][static_cast<size_t>(n2)] - model.median_val) > model.region_tol) {
                        int peak = n;
                        for (int k = 0; k <= back4; ++k) {
                            const int idx = clampi(n - sweep_dir * k, 1, n_r - 2);
                            if (e_raw[static_cast<size_t>(m)][static_cast<size_t>(idx)] >
                                e_raw[static_cast<size_t>(m)][static_cast<size_t>(peak)]) {
                                peak = idx;
                            }
                        }
                        hit.found = true;
                        hit.sub_idx = static_cast<float>(peak);
                        break;
                    }
                }
            }
        }

        if (hit.found) {
            radii[static_cast<size_t>(m)] = hit.sub_idx * dr;
            out.ray_hit[static_cast<size_t>(m)] = 1u;
        } else {
            radii[static_cast<size_t>(m)] = static_cast<float>(outward ? r_hi : idx_min_global) * dr;
            ++miss_cnt;
        }
    }

    out.hit_max_radius = (outward && miss_cnt > M / 6);

    // 3-ray circular outlier clamp (suppresses isolated single-ray spikes while preserving visibility portals!)
    std::vector<float> clean_r = radii;
    for (int m = 0; m < M; ++m) {
        const int mp = wrapIdx(m - 1, M);
        const int mn = wrapIdx(m + 1, M);
        if (!out.ray_hit[static_cast<size_t>(m)] && out.ray_hit[static_cast<size_t>(mp)] && out.ray_hit[static_cast<size_t>(mn)]) {
            clean_r[static_cast<size_t>(m)] = 0.5f * (radii[static_cast<size_t>(mp)] + radii[static_cast<size_t>(mn)]);
            continue;
        }
        const float r_prev = radii[static_cast<size_t>(mp)];
        const float r_curr = radii[static_cast<size_t>(m)];
        const float r_next = radii[static_cast<size_t>(mn)];
        const float nbr_max = std::max(r_prev, r_next);
        const float nbr_min = std::min(r_prev, r_next);
        if (r_curr > 1.35f * nbr_max + 3.0f || r_curr < 0.65f * nbr_min - 3.0f) {
            clean_r[static_cast<size_t>(m)] = 0.5f * (r_prev + r_next);
        }
    }

    out.poly.resize(static_cast<size_t>(M));
    out.hits.reserve(static_cast<size_t>(M));
    for (int m = 0; m < M; ++m) {
        const float th = (2.0f * kPi * static_cast<float>(m)) / static_cast<float>(M);
        const Point2f p = {origin.x + clean_r[static_cast<size_t>(m)] * std::cos(th),
                           origin.y + clean_r[static_cast<size_t>(m)] * std::sin(th)};
        out.poly[static_cast<size_t>(m)] = p;
        if (out.ray_hit[static_cast<size_t>(m)]) {
            out.hits.push_back({origin.x + radii[static_cast<size_t>(m)] * std::cos(th),
                                origin.y + radii[static_cast<size_t>(m)] * std::sin(th)});
        }
    }
    return out;
}

PolarSweepResult runPolarRadonWithRescue(const GradientField2D& field,
                                         Point2f center,
                                         float radius,
                                         bool clip_to_roi_circle,
                                         bool outward,
                                         const BlobSnapConfig& cfg,
                                         const SnapEngineParams& ep,
                                         const SnapRegionModel& model,
                                         const Homography3x3* H) {
    PolarSweepResult sw = runPolarRadonSweepOnce(field, center, center, radius,
                                                 clip_to_roi_circle, outward, cfg, ep, model, H);
    if (!outward && cfg.allow_offcenter_rescue && clip_to_roi_circle) {
        const int M = static_cast<int>(sw.ray_hit.size());
        const float hit_frac = (M > 0) ? (static_cast<float>(sw.hits.size()) / static_cast<float>(M)) : 0.0f;

        // Also check whether the center itself still sits in exterior background!
        bool center_looks_bg = false;
        if (cfg.input_mode == EdgeInputMode::RawIntensity) {
            const float c_val = sampleFieldSmoothRect(field, center, H);
            center_looks_bg = (std::abs(c_val - model.median_val) < 0.75f * model.eff_step_thresh);
        }

        if (hit_frac < 0.78f || center_looks_bg) {
            Point2f rescued = center;
            if (estimateEnclosedObjectCenter(field, center, radius, cfg, model, H, rescued)) {
                if (std::hypot(rescued.x - center.x, rescued.y - center.y) > 2.0f) {
                    PolarSweepResult sw2 = runPolarRadonSweepOnce(field, rescued, center, radius,
                                                                  true, false, cfg, ep, model, H);
                    if (sw2.hits.size() >= sw.hits.size()) {
                        sw2.recentered = true;
                        return sw2;
                    }
                }
            }
        }
    }
    return sw;
}

// ============================================================================
// Circular Constraint Solver: MSAC + Taubin Circle Fit + 3-DOF Circle Newton
// ============================================================================

struct CircleModel {
    bool valid = false;
    float cx = 0.0f;
    float cy = 0.0f;
    float r = 0.0f;
};

bool circumcircle3Pts(Point2f a, Point2f b, Point2f c, CircleModel& out) {
    const double ax = a.x, ay = a.y, bx = b.x, by = b.y, cx = c.x, cy = c.y;
    const double d = 2.0 * (ax * (by - cy) + bx * (cy - ay) + cx * (ay - by));
    if (std::abs(d) < 1e-4) return false;
    const double a2 = ax * ax + ay * ay;
    const double b2 = bx * bx + by * by;
    const double c2 = cx * cx + cy * cy;
    const double ux = (a2 * (by - cy) + b2 * (cy - ay) + c2 * (ay - by)) / d;
    const double uy = (a2 * (cx - bx) + b2 * (ax - cx) + c2 * (bx - ax)) / d;
    const double r = std::hypot(ax - ux, ay - uy);
    if (!std::isfinite(ux) || !std::isfinite(uy) || !std::isfinite(r) || r <= 1e-2) return false;
    out = {true, static_cast<float>(ux), static_cast<float>(uy), static_cast<float>(r)};
    return true;
}

// Geometric Gauss-Newton circle refinement on a set of 2D points (unbiased even on partial arcs!).
CircleModel refineCircleGeometric(const std::vector<Point2f>& pts, CircleModel init, int iters = 6) {
    if (!init.valid || pts.size() < 3) return init;
    double cx = init.cx, cy = init.cy, r = init.r;
    for (int it = 0; it < iters; ++it) {
        std::vector<double> H(9, 0.0);
        std::vector<double> g(3, 0.0);
        for (const auto& p : pts) {
            const double dx = static_cast<double>(p.x) - cx;
            const double dy = static_cast<double>(p.y) - cy;
            const double dist = std::hypot(dx, dy);
            if (dist < 1e-5) continue;
            const double ux = dx / dist;
            const double uy = dy / dist;
            const double res = dist - r; // want dist == r -> J_res = [-ux, -uy, -1], move along +J^T * (-res)
            const double J[3] = {ux, uy, 1.0};
            for (int a = 0; a < 3; ++a) {
                g[static_cast<size_t>(a)] += J[a] * res;
                for (int b = 0; b < 3; ++b) H[static_cast<size_t>(a * 3 + b)] += J[a] * J[b];
            }
        }
        H[0] += 1e-6; H[4] += 1e-6; H[8] += 1e-6;
        std::vector<double> step;
        solveDenseSPD(3, H, g, step);
        cx += step[0];
        cy += step[1];
        r  += step[2];
        if (std::hypot(step[0], step[1]) + std::abs(step[2]) < 1e-4) break;
    }
    if (r <= 1.0 || !std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(r)) return init;
    return {true, static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(r)};
}

CircleModel fitCircleMSAC(const std::vector<Point2f>& pts, float min_r, float max_r, float inlier_tol) {
    const int n = static_cast<int>(pts.size());
    if (n < 3) return {};

    // Deterministic well-spread triplets around the contour
    const int stride = std::max(1, n / 18);
    const double tol2 = static_cast<double>(inlier_tol) * static_cast<double>(inlier_tol);
    double best_loss = std::numeric_limits<double>::max();
    CircleModel best;

    for (int i = 0; i < n; i += stride) {
        const int j1 = (i + n / 3) % n;
        const int j2 = (i + (2 * n) / 3) % n;
        const int offsets[3][2] = {{j1, j2}, {(i + n / 4) % n, (i + n / 2) % n}, {(i + n / 2) % n, (i + 3 * n / 4) % n}};
        for (const auto& pair : offsets) {
            CircleModel cand;
            if (!circumcircle3Pts(pts[static_cast<size_t>(i)],
                                  pts[static_cast<size_t>(pair[0])],
                                  pts[static_cast<size_t>(pair[1])], cand)) {
                continue;
            }
            if (cand.r < min_r || cand.r > max_r) continue;
            double loss = 0.0;
            for (const auto& p : pts) {
                const double e = std::hypot(static_cast<double>(p.x - cand.cx),
                                            static_cast<double>(p.y - cand.cy)) - static_cast<double>(cand.r);
                loss += std::min(e * e, tol2);
            }
            if (loss < best_loss) {
                best_loss = loss;
                best = cand;
            }
        }
    }
    if (!best.valid) return {};

    // Collect MSAC inliers and run unbiased geometric Gauss-Newton refinement
    std::vector<Point2f> inliers;
    inliers.reserve(pts.size());
    for (const auto& p : pts) {
        const float e = std::abs(std::hypot(p.x - best.cx, p.y - best.cy) - best.r);
        if (e <= 1.5f * inlier_tol) inliers.push_back(p);
    }
    if (inliers.size() >= 3) {
        best = refineCircleGeometric(inliers, best, 6);
    }
    return best;
}

BlobSnapResult runCircularSnapCore(const GradientField2D& field,
                                   const PolarSweepResult& sw,
                                   float max_r_bound,
                                   bool outward,
                                   const BlobSnapConfig& cfg,
                                   const SnapEngineParams& ep,
                                   const SnapRegionModel& model,
                                   const Homography3x3* H) {
    BlobSnapResult res;
    res.shape = BlobShapeConstraint::Circular;
    res.outward = outward;
    res.init_contour_rect = sw.hits.empty() ? sw.poly : sw.hits;
    res.estimated_noise = model.grad_noise;
    res.recentered = sw.recentered;
    res.hit_max_radius = sw.hit_max_radius;

    const std::vector<Point2f>& fit_pts = (sw.hits.size() >= 6) ? sw.hits : sw.poly;
    CircleModel cm = fitCircleMSAC(fit_pts, std::max(2.0f, cfg.min_radius),
                                   std::max(cfg.min_radius + 4.0f, max_r_bound * 1.15f),
                                   std::max(0.75f, cfg.msac_inlier_tol));
    if (!cm.valid) return res;

    // Stage 3: 3-DOF Slice-Reweighted Continuous Circle Newton Polish (cx, cy, R)
    const int M = std::max(36, cfg.polar_rays);
    const float step_v = std::min(0.25f, std::max(0.15f, cfg.step_v));
    const float half_band = clampf(0.12f * cm.r, 3.0f, 5.5f);
    const int n_v = static_cast<int>(std::ceil(2.0f * half_band / step_v)) + 1;
    const float v_min = -half_band;
    const float idx_zero_f = -v_min / step_v;
    const float sat_thresh = snapSoftSaturate(model.eff_edge_thresh, cfg.edge_saturation) * 0.70f;
    const float ridge_sigma = std::max(0.9f, cfg.grad_sigma);

    std::vector<std::vector<float>> e_sat(static_cast<size_t>(M), std::vector<float>(static_cast<size_t>(n_v), 0.0f));
    std::vector<std::vector<float>> e_raw(static_cast<size_t>(M), std::vector<float>(static_cast<size_t>(n_v), 0.0f));

    const int polish_iters = std::max(1, cfg.polish_iters);
    bool converged = false;
    int iters_used = 0;

    for (int pit = 0; pit < polish_iters; ++pit) {
        iters_used = pit + 1;
        for (int m = 0; m < M; ++m) {
            const float th = (2.0f * kPi * static_cast<float>(m)) / static_cast<float>(M);
            const float ct = std::cos(th), st = std::sin(th);
            for (int iv = 0; iv < n_v; ++iv) {
                const float r = cm.r + v_min + static_cast<float>(iv) * step_v;
                const Point2f p = {cm.cx + r * ct, cm.cy + r * st};
                float er = 0.0f;
                if (cfg.input_mode == EdgeInputMode::PreFilteredEdge) {
                    er = std::max(0.0f, sampleFieldSmoothRect(field, p, H));
                } else {
                    const float gn = sampleFieldNormalGradRect(field, p, {ct, st}, H);
                    er = snapProjectPolarity(outward ? gn : -gn, cfg.polarity);
                }
                e_raw[static_cast<size_t>(m)][static_cast<size_t>(iv)] = er;
                e_sat[static_cast<size_t>(m)][static_cast<size_t>(iv)] = snapSoftSaturate(er, cfg.edge_saturation);
            }
        }

        float med_e = 1.0f;
        const auto terms = buildStationNewtonTerms(e_sat, v_min, step_v, idx_zero_f,
                                                   std::min(2.8f, half_band - 0.4f),
                                                   ridge_sigma, sat_thresh, ep, &med_e);

        std::vector<double> H3(9, 0.0);
        std::vector<double> g3(3, 0.0);
        for (int m = 0; m < M; ++m) {
            const float th = (2.0f * kPi * static_cast<float>(m)) / static_cast<float>(M);
            const double J[3] = {static_cast<double>(std::cos(th)), static_cast<double>(std::sin(th)), 1.0};
            const double cj = terms[static_cast<size_t>(m)].weight_c;
            const double gj = terms[static_cast<size_t>(m)].grad_g;
            for (int a = 0; a < 3; ++a) {
                g3[static_cast<size_t>(a)] += J[a] * gj;
                for (int b = 0; b < 3; ++b) H3[static_cast<size_t>(a * 3 + b)] += J[a] * J[b] * cj;
            }
        }
        const double damp = 1e-3 * static_cast<double>(std::max(1.0f, med_e));
        H3[0] += damp; H3[4] += damp; H3[8] += damp;

        std::vector<double> step;
        solveDenseSPD(3, H3, g3, step);
        const float dcx = clampf(static_cast<float>(step[0]), -2.0f, 2.0f);
        const float dcy = clampf(static_cast<float>(step[1]), -2.0f, 2.0f);
        const float dr  = clampf(static_cast<float>(step[2]), -2.0f, 2.0f);
        cm.cx += dcx;
        cm.cy += dcy;
        cm.r = std::max(cfg.min_radius, cm.r + dr);

        if (std::hypot(dcx, dcy) + std::abs(dr) < 0.015f) {
            converged = true;
            break;
        }
    }

    // Final quality & inlier readout around converged circle
    const int idx0 = clampi(static_cast<int>(std::round(idx_zero_f)), 1, n_v - 2);
    double sum_e = 0.0, sum_r2 = 0.0;
    int inlier_cnt = 0;
    const auto final_terms = buildStationNewtonTerms(e_sat, v_min, step_v, idx_zero_f,
                                                     std::min(2.5f, half_band - 0.4f),
                                                     ridge_sigma, sat_thresh, ep);
    for (int m = 0; m < M; ++m) {
        float best_er = 0.0f;
        for (int d = -2; d <= 2; ++d) {
            const int iv = clampi(idx0 + d, 0, n_v - 1);
            best_er = std::max(best_er, e_raw[static_cast<size_t>(m)][static_cast<size_t>(iv)]);
        }
        sum_e += static_cast<double>(best_er);
        if (best_er >= model.eff_edge_thresh && std::abs(final_terms[static_cast<size_t>(m)].peak_v) <= cfg.msac_inlier_tol) {
            ++inlier_cnt;
            const double pv = static_cast<double>(final_terms[static_cast<size_t>(m)].peak_v);
            sum_r2 += pv * pv;
        }
    }

    // Populate unified BlobSnapResult (both exact circle params AND exact interpolated circular B-spline!)
    res.circle_center_rect = {cm.cx, cm.cy};
    res.circle_center_img = mapToImg(res.circle_center_rect, H);
    res.circle_radius = cm.r;
    res.inlier_fraction = static_cast<float>(inlier_cnt) / static_cast<float>(M);
    res.circle_rmse = (inlier_cnt > 0) ? static_cast<float>(std::sqrt(sum_r2 / static_cast<double>(inlier_cnt))) : 0.0f;

    const float perim = 2.0f * kPi * cm.r;
    const int K = clampi(static_cast<int>(std::ceil(perim / std::max(2.0f, cfg.handle_spacing))),
                         std::max(6, cfg.min_control_points), std::max(8, cfg.max_control_points));
    std::vector<Point2f> Q(static_cast<size_t>(K));
    for (int k = 0; k < K; ++k) {
        const float th = (2.0f * kPi * static_cast<float>(k)) / static_cast<float>(K);
        Q[static_cast<size_t>(k)] = {cm.cx + cm.r * std::cos(th), cm.cy + cm.r * std::sin(th)};
    }
    res.control_points_rect = interpolateClosedBSpline(Q);
    res.control_points_img.resize(res.control_points_rect.size());
    for (size_t i = 0; i < res.control_points_rect.size(); ++i) {
        res.control_points_img[i] = mapToImg(res.control_points_rect[i], H);
    }

    evaluateClosedBSpline(res.control_points_rect, std::max(8, cfg.samples_per_span),
                          res.contour_rect, nullptr, &res.curvature);
    res.contour_img.resize(res.contour_rect.size());
    for (size_t i = 0; i < res.contour_rect.size(); ++i) {
        res.contour_img[i] = mapToImg(res.contour_rect[i], H);
    }
    res.handle_confidence.assign(res.control_points_rect.size(), res.inlier_fraction);

    res.centroid_rect = res.circle_center_rect;
    res.centroid_img = res.circle_center_img;
    res.area = kPi * cm.r * cm.r;
    res.perimeter = perim;
    res.circularity = 1.0f;
    res.mean_edge_strength = static_cast<float>(sum_e / static_cast<double>(M));
    res.mean_uniformity = res.inlier_fraction;
    res.init_control_points = K;
    res.outer_iters_used = iters_used;
    res.converged = converged;
    res.valid = (cm.r >= cfg.min_radius && res.inlier_fraction >= 0.30f);
    return res;
}

// ============================================================================
// FreeSpline Stage 2 & Stage 3 on GradientField2D + SnapEngine
// ============================================================================

struct RibbonData {
    int K = 0;
    int sub = 4;
    int M = 0;
    int n_v = 0;
    float v_min = 0.0f;
    float step_v = 0.35f;

    std::vector<BSplineEval> stations;
    std::vector<Point2f> handle_normals;
    std::vector<float> v_out_limit; // Outward limit (clamped when kappa < 0)
    std::vector<float> v_in_limit;  // Inward limit  (clamped when kappa > 0)
    std::vector<std::vector<float>> smooth;
    std::vector<std::vector<float>> e_raw;
    std::vector<std::vector<float>> e_sat;
    std::vector<std::vector<uint8_t>> step_ok;
};

RibbonData buildCurvilinearRibbonFromField(const GradientField2D& field,
                                           const std::vector<Point2f>& P,
                                           int sub,
                                           float v_in,
                                           float v_out,
                                           float step_v,
                                           bool outward,
                                           const BlobSnapConfig& cfg,
                                           const SnapEngineParams& ep,
                                           const SnapRegionModel* model,
                                           const Homography3x3* H) {
    RibbonData rb;
    rb.K = static_cast<int>(P.size());
    rb.sub = std::max(2, sub);
    rb.M = rb.K * rb.sub;
    rb.step_v = std::max(0.15f, step_v);
    rb.v_min = -std::abs(v_in);
    rb.n_v = static_cast<int>(std::ceil((std::abs(v_in) + std::abs(v_out)) / rb.step_v)) + 1;

    rb.stations.resize(static_cast<size_t>(rb.M));
    rb.handle_normals.resize(static_cast<size_t>(rb.K));
    rb.v_out_limit.resize(static_cast<size_t>(rb.M), v_out);
    rb.v_in_limit.resize(static_cast<size_t>(rb.M), v_in);
    rb.smooth.resize(static_cast<size_t>(rb.M));
    rb.e_raw.resize(static_cast<size_t>(rb.M));
    rb.e_sat.resize(static_cast<size_t>(rb.M));
    if (model) rb.step_ok.resize(static_cast<size_t>(rb.M));

    for (int k = 0; k < rb.K; ++k) {
        for (int s = 0; s < rb.sub; ++s) {
            const int j = k * rb.sub + s;
            const float tau = static_cast<float>(s) / static_cast<float>(rb.sub);
            const BSplineEval ev = evalBSplineSpan(P, k, tau);
            rb.stations[static_cast<size_t>(j)] = ev;
            if (s == 0) rb.handle_normals[static_cast<size_t>(k)] = ev.normal;

            // Dual curvature normal-convergence guards:
            // Outward normals converge in concave bends (kappa < 0); inward normals converge in convex bends (kappa > 0)!
            float vmax_out = v_out;
            if (ev.kappa < -1e-4f) vmax_out = std::min(vmax_out, std::max(1.5f, 0.72f / (-ev.kappa)));
            float vmax_in = v_in;
            if (ev.kappa > 1e-4f) vmax_in = std::min(vmax_in, std::max(1.5f, 0.72f / ev.kappa));
            rb.v_out_limit[static_cast<size_t>(j)] = vmax_out;
            rb.v_in_limit[static_cast<size_t>(j)] = vmax_in;

            auto& sm = rb.smooth[static_cast<size_t>(j)];
            auto& er = rb.e_raw[static_cast<size_t>(j)];
            auto& es = rb.e_sat[static_cast<size_t>(j)];
            sm.resize(static_cast<size_t>(rb.n_v), 0.0f);
            er.resize(static_cast<size_t>(rb.n_v), 0.0f);
            es.resize(static_cast<size_t>(rb.n_v), 0.0f);

            for (int iv = 0; iv < rb.n_v; ++iv) {
                const float v = rb.v_min + static_cast<float>(iv) * rb.step_v;
                const Point2f p = {ev.pos.x + v * ev.normal.x, ev.pos.y + v * ev.normal.y};
                sm[static_cast<size_t>(iv)] = sampleFieldSmoothRect(field, p, H);
                float e_val = 0.0f;
                if (cfg.input_mode == EdgeInputMode::PreFilteredEdge) {
                    e_val = std::max(0.0f, sm[static_cast<size_t>(iv)]);
                } else {
                    const float gn = sampleFieldNormalGradRect(field, p, ev.normal, H);
                    e_val = snapProjectPolarity(outward ? gn : -gn, cfg.polarity);
                }
                er[static_cast<size_t>(iv)] = e_val;
                es[static_cast<size_t>(iv)] = snapSoftSaturate(e_val, cfg.edge_saturation);
            }
            if (model) {
                rb.step_ok[static_cast<size_t>(j)] = precomputeSustainedStepMask1D(sm, rb.step_v, ep, *model, outward);
            }
        }
    }
    return rb;
}

bool applySafeNormalUpdate(std::vector<Point2f>& P,
                           const std::vector<Point2f>& normals,
                           const std::vector<float>& alpha,
                           Point2f bound_center,
                           float max_radius,
                           bool has_radius_bound) {
    const int K = static_cast<int>(P.size());
    std::vector<Point2f> cand(static_cast<size_t>(K));
    float scale = 1.0f;
    for (int attempt = 0; attempt < 5; ++attempt) {
        for (int k = 0; k < K; ++k) {
            Point2f np = {
                P[static_cast<size_t>(k)].x + scale * alpha[static_cast<size_t>(k)] * normals[static_cast<size_t>(k)].x,
                P[static_cast<size_t>(k)].y + scale * alpha[static_cast<size_t>(k)] * normals[static_cast<size_t>(k)].y
            };
            if (has_radius_bound && max_radius > 0.0f) {
                const float dx = np.x - bound_center.x;
                const float dy = np.y - bound_center.y;
                const float r = std::hypot(dx, dy);
                if (r > max_radius) {
                    const float f = max_radius / r;
                    np = {bound_center.x + dx * f, bound_center.y + dy * f};
                }
            }
            cand[static_cast<size_t>(k)] = np;
        }
        if (signedAreaPoly(cand) > 4.0f && !hasSelfIntersection(cand)) {
            P = std::move(cand);
            return true;
        }
        scale *= 0.5f;
    }
    return false;
}

BlobSnapResult runFreeSplineSnapCore(const GradientField2D& field,
                                     std::vector<Point2f> P,
                                     const std::vector<Point2f>& init_contour_rect,
                                     Point2f bound_center,
                                     float bound_radius,
                                     bool has_radius_bound,
                                     bool outward,
                                     bool recentered,
                                     bool stage1_hit_max_radius,
                                     const BlobSnapConfig& cfg,
                                     const SnapEngineParams& ep,
                                     const SnapRegionModel& model,
                                     const Homography3x3* H) {
    BlobSnapResult res;
    res.shape = BlobShapeConstraint::FreeSpline;
    res.outward = outward;
    res.recentered = recentered;
    if (P.size() < 4) return res;
    ensurePositiveArea(P);

    res.init_contour_rect = init_contour_rect;
    res.init_control_points = static_cast<int>(P.size());
    res.estimated_noise = model.grad_noise;
    res.hit_max_radius = stage1_hit_max_radius;

    Point2f anchor = evalBSplineSpan(P, 0, 0.0f).pos;
    const float h_max = std::max(2.0f, cfg.handle_spacing);
    const int sub = std::max(2, cfg.samples_per_span);

    // ========================================================================
    // Stage 2: Unified Outward/Inward Curvilinear-Ribbon Local Saturated Radon
    // ========================================================================
    const float v_back = clampf(0.45f * h_max, 3.0f, 8.0f);
    const float v_fwd_base = clampf(1.20f * h_max, 7.0f, 18.0f);
    const float v_in_band  = outward ? v_back : v_fwd_base;
    const float v_out_band = outward ? v_fwd_base : v_back;
    const float sat_thresh = snapSoftSaturate(model.eff_edge_thresh, cfg.edge_saturation) * 0.70f;
    constexpr float kLocalSlopes[5] = {-0.65f, -0.32f, 0.0f, 0.32f, 0.65f};
    const int sweep_dir = outward ? 1 : -1;

    bool converged = false;
    int outer_iters = 0;

    for (int iter = 0; iter < cfg.max_outer_iters; ++iter) {
        outer_iters = iter + 1;
        const int K = static_cast<int>(P.size());
        RibbonData rb = buildCurvilinearRibbonFromField(field, P, sub, v_in_band, v_out_band,
                                                        cfg.step_v, outward, cfg, ep, &model, H);
        const int idx_zero = clampi(static_cast<int>(std::round(-rb.v_min / rb.step_v)), 1, rb.n_v - 2);

        std::vector<float> target_v(static_cast<size_t>(K), 0.0f);
        std::vector<float> target_w(static_cast<size_t>(K), 0.25f);
        int n_migrating = 0;
        int n_pullback = 0;

        for (int k = 0; k < K; ++k) {
            const int j_center = k * sub;
            const float v_out_k = rb.v_out_limit[static_cast<size_t>(j_center)];
            const float v_in_k  = rb.v_in_limit[static_cast<size_t>(j_center)];
            const int idx_lo = clampi(static_cast<int>(std::ceil((-v_in_k - rb.v_min) / rb.step_v)), 1, idx_zero - 1);
            const int idx_hi = clampi(static_cast<int>(std::floor((v_out_k - rb.v_min) / rb.step_v)), idx_zero + 1, rb.n_v - 2);

            const float bend_kappa = outward
                                         ? std::max(0.0f, rb.stations[static_cast<size_t>(j_center)].kappa)
                                         : std::max(0.0f, -rb.stations[static_cast<size_t>(j_center)].kappa);
            const int win_half = clampi(
                static_cast<int>(std::round(static_cast<float>(sub) / (1.0f + 1.4f * h_max * bend_kappa))),
                1, sub);

            const int iv_start = outward ? idx_lo : idx_hi;
            const int iv_end   = outward ? idx_hi : idx_lo;
            RadonRidgeHit hit = scanCyclicLocalRadonRidge(
                rb.e_raw, rb.e_sat, rb.step_ok, j_center, win_half, kLocalSlopes, 5,
                iv_start, iv_end, sweep_dir, rb.step_v, sat_thresh, ep, model);

            if (hit.found) {
                target_v[static_cast<size_t>(k)] = rb.v_min + hit.sub_idx * rb.step_v;
                target_w[static_cast<size_t>(k)] = clampf(0.45f + 0.55f * hit.uniformity, 0.35f, 1.0f);
            } else if (cfg.input_mode == EdgeInputMode::RawIntensity && cfg.use_interior_guard) {
                const float v_fwd_k = outward ? v_out_k : v_in_k;
                const float ahead_dist = (bend_kappa > 0.06f)
                                             ? std::min(0.40f * v_fwd_k, 3.0f)
                                             : (0.45f * v_fwd_k);
                const int idx_ahead = clampi(
                    idx_zero + sweep_dir * static_cast<int>(std::round(ahead_dist / rb.step_v)),
                    idx_lo, idx_hi);
                const int avg_rad = (bend_kappa > 0.06f) ? 0 : 1;
                float val_zero = 0.0f, val_ahead = 0.0f;
                int cnt_m = 0;
                for (int o = -avg_rad; o <= avg_rad; ++o) {
                    const int jm = wrapIdx(j_center + o, rb.M);
                    val_zero  += rb.smooth[static_cast<size_t>(jm)][static_cast<size_t>(idx_zero)];
                    val_ahead += rb.smooth[static_cast<size_t>(jm)][static_cast<size_t>(idx_ahead)];
                    ++cnt_m;
                }
                val_zero /= static_cast<float>(cnt_m);
                val_ahead /= static_cast<float>(cnt_m);

                const float dev_zero  = std::abs(val_zero  - model.median_val);
                const float dev_ahead = std::abs(val_ahead - model.median_val);
                if (dev_ahead <= model.region_tol && dev_zero <= model.region_tol) {
                    // Outward: interior portal expands (+); Inward: concavity bridge cinches inward (-)
                    const float step_frac = (bend_kappa > 0.06f) ? 0.55f : 0.70f;
                    target_v[static_cast<size_t>(k)] = static_cast<float>(sweep_dir) * step_frac * v_fwd_k;
                    target_w[static_cast<size_t>(k)] = 0.45f;
                    ++n_migrating;
                } else if (dev_zero > model.region_tol) {
                    // Overshot into opposite region: pull back
                    target_v[static_cast<size_t>(k)] = -static_cast<float>(sweep_dir) * 0.50f * v_back;
                    target_w[static_cast<size_t>(k)] = 0.35f;
                    ++n_pullback;
                } else {
                    // Soft gradient transition between v=0 and ahead: snap to local max gradient without leaking
                    int best_iv = idx_zero;
                    float best_er = -1.0f;
                    const int lo_s = std::min(idx_zero, idx_ahead);
                    const int hi_s = std::max(idx_zero, idx_ahead);
                    for (int iv = lo_s; iv <= hi_s; ++iv) {
                        const float er = rb.e_raw[static_cast<size_t>(j_center)][static_cast<size_t>(iv)];
                        if (er > best_er) { best_er = er; best_iv = iv; }
                    }
                    target_v[static_cast<size_t>(k)] = rb.v_min + static_cast<float>(best_iv) * rb.step_v;
                    target_w[static_cast<size_t>(k)] = 0.30f;
                }
            } else {
                const float v_fwd_k = outward ? v_out_k : v_in_k;
                if (hit.max_env_seen < 0.35f * sat_thresh) {
                    target_v[static_cast<size_t>(k)] = static_cast<float>(sweep_dir) * 0.55f * v_fwd_k;
                    target_w[static_cast<size_t>(k)] = 0.35f;
                    ++n_migrating;
                } else {
                    target_v[static_cast<size_t>(k)] = rb.v_min + static_cast<float>(hit.best_iv_seen) * rb.step_v;
                    target_w[static_cast<size_t>(k)] = 0.35f;
                }
            }
        }

        // Solve global O(K) cyclic heptadiagonal system: (B^T W B + lambda * D2^T D2) alpha = B^T W target_v
        std::vector<std::array<double, 4>> bands(static_cast<size_t>(K), {0.0, 0.0, 0.0, 0.0});
        std::vector<double> rhs(static_cast<size_t>(K), 0.0);
        const double bw[3] = {1.0 / 6.0, 4.0 / 6.0, 1.0 / 6.0};
        const int boff[3] = {-1, 0, 1};
        for (int k = 0; k < K; ++k) {
            const double wk = static_cast<double>(target_w[static_cast<size_t>(k)]);
            const double vk = static_cast<double>(target_v[static_cast<size_t>(k)]);
            for (int a = 0; a < 3; ++a) {
                const int ia = wrapIdx(k + boff[a], K);
                rhs[static_cast<size_t>(ia)] += wk * bw[a] * vk;
                bands[static_cast<size_t>(ia)][0] += wk * bw[a] * bw[a];
                for (int b = a + 1; b < 3; ++b) {
                    const int ib = wrapIdx(k + boff[b], K);
                    addCyclicBand(bands, K, ia, ib, wk * bw[a] * bw[b]);
                }
            }
        }
        const double bend_lambda = std::max(0.01, static_cast<double>(cfg.migration_bend_stiffness) *
                                                      (n_migrating > 0 ? 1.0 : 0.45));
        addBendingPenalty(bands, K, bend_lambda);
        for (int k = 0; k < K; ++k) bands[static_cast<size_t>(k)][0] += 1e-4;

        std::vector<double> alpha_d = solveCyclicHeptadiagonalSPD(K, bands, rhs);
        std::vector<float> alpha(static_cast<size_t>(K), 0.0f);
        float max_abs_alpha = 0.0f;
        float sum_abs_alpha = 0.0f;
        for (int k = 0; k < K; ++k) {
            const float vmax_out = rb.v_out_limit[static_cast<size_t>(k * sub)];
            const float vmax_in  = rb.v_in_limit[static_cast<size_t>(k * sub)];
            alpha[static_cast<size_t>(k)] = clampf(static_cast<float>(alpha_d[static_cast<size_t>(k)]),
                                                   -vmax_in, vmax_out);
            const float aa = std::abs(alpha[static_cast<size_t>(k)]);
            max_abs_alpha = std::max(max_abs_alpha, aa);
            sum_abs_alpha += aa;
        }
        const float mean_abs_alpha = (K > 0) ? (sum_abs_alpha / static_cast<float>(K)) : 0.0f;

        const bool moved = applySafeNormalUpdate(P, rb.handle_normals, alpha, bound_center, bound_radius, has_radius_bound);

        float min_seg = std::numeric_limits<float>::max();
        float max_seg = 0.0f;
        for (int k = 0; k < K; ++k) {
            const Point2f a = evalBSplineSpan(P, k, 0.0f).pos;
            const Point2f b = evalBSplineSpan(P, (k + 1) % K, 0.0f).pos;
            const float d = std::hypot(b.x - a.x, b.y - a.y);
            min_seg = std::min(min_seg, d);
            max_seg = std::max(max_seg, d);
        }

        const float min_seg_floor = (cfg.redistribute_mode == SplineRedistributeMode::UniformPhaseLocked)
                                        ? (0.45f * h_max)
                                        : (0.20f * h_max);
        const float max_seg_ceil = (cfg.redistribute_mode == SplineRedistributeMode::UniformPhaseLocked)
                                       ? (1.15f * h_max)
                                       : (1.65f * h_max);
        const bool need_redist =
            (iter == 0 && cfg.redistribute_mode != SplineRedistributeMode::UniformPhaseLocked) ||
            (max_seg > max_seg_ceil) ||
            (min_seg < min_seg_floor && K > cfg.min_control_points) ||
            (cfg.redistribute_mode == SplineRedistributeMode::UniformPhaseLocked &&
             max_seg > 1.85f * std::max(min_seg, 0.5f));

        if (need_redist) {
            P = redistributeBSpline(P, cfg, anchor, true);
        }

        // Stage 2 is coarse migration; hand off to Stage 3 Continuous Spline Newton once settled within ~0.5 px!
        const bool settled = (n_migrating == 0 && n_pullback == 0 &&
                              mean_abs_alpha < 0.65f * cfg.step_v &&
                              max_abs_alpha < 1.65f * cfg.step_v &&
                              (!need_redist || iter >= 2));
        if (!moved || settled) {
            converged = true;
            break;
        }
    }

    // Final optimal redistribution before freezing K for Stage 3 sub-pixel Continuous Spline Newton polish
    P = redistributeBSpline(P, cfg, anchor, true);

    // ========================================================================
    // Stage 3: Global Sub-Pixel Continuous Spline Newton Polish (Fixed K!)
    // ========================================================================
    const int K_final = static_cast<int>(P.size());
    const float step_v_fine = std::min(0.25f, std::max(0.12f, cfg.step_v));
    const float band_fine = clampf(0.35f * h_max, 2.8f, 5.5f);
    const int polish_iters = std::max(0, cfg.polish_iters);
    const float ridge_sigma = std::max(0.9f, cfg.grad_sigma);

    for (int pit = 0; pit < polish_iters; ++pit) {
        RibbonData rb = buildCurvilinearRibbonFromField(field, P, sub, band_fine, band_fine,
                                                        step_v_fine, outward, cfg, ep, nullptr, H);
        const float idx_zero_f = -rb.v_min / rb.step_v;
        float med_e = 1.0f;
        const auto terms = buildStationNewtonTerms(rb.e_sat, rb.v_min, rb.step_v, idx_zero_f,
                                                   std::min(2.5f, band_fine - 0.5f),
                                                   ridge_sigma, sat_thresh, ep, &med_e);

        std::vector<std::array<double, 4>> bands(static_cast<size_t>(K_final), {0.0, 0.0, 0.0, 0.0});
        std::vector<double> rhs(static_cast<size_t>(K_final), 0.0);

        for (int k = 0; k < K_final; ++k) {
            for (int s = 0; s < sub; ++s) {
                const int j = k * sub + s;
                const float tau = static_cast<float>(s) / static_cast<float>(sub);
                float b[4], db[4], d2b[4];
                cubicBSplineBasis(tau, b, db, d2b);

                const double cj = terms[static_cast<size_t>(j)].weight_c;
                const double gj = terms[static_cast<size_t>(j)].grad_g;

                int idx4[4];
                double J4[4];
                const Point2f& nj = rb.stations[static_cast<size_t>(j)].normal;
                for (int m = 0; m < 4; ++m) {
                    idx4[m] = wrapIdx(k + m - 1, K_final);
                    const Point2f& nm = rb.handle_normals[static_cast<size_t>(idx4[m])];
                    const float ndot = std::max(0.15f, nm.x * nj.x + nm.y * nj.y);
                    J4[m] = static_cast<double>(b[m] * ndot);
                }
                for (int a = 0; a < 4; ++a) {
                    rhs[static_cast<size_t>(idx4[a])] += J4[a] * gj;
                    bands[static_cast<size_t>(idx4[a])][0] += J4[a] * J4[a] * cj;
                    for (int bb = a + 1; bb < 4; ++bb) {
                        addCyclicBand(bands, K_final, idx4[a], idx4[bb], J4[a] * J4[bb] * cj);
                    }
                }
            }
        }

        const float frac = (polish_iters > 1)
                               ? (static_cast<float>(pit) / static_cast<float>(polish_iters - 1))
                               : 1.0f;
        const float lam_rel = (1.0f - frac) * (0.35f * cfg.migration_bend_stiffness) +
                              frac * cfg.final_bend_stiffness;
        const float inv_sigma2 = 1.0f / (ridge_sigma * ridge_sigma);
        const double bend_scale = static_cast<double>(std::max(1.0f, med_e) * inv_sigma2) *
                                  static_cast<double>(sub) * static_cast<double>(lam_rel);
        addBendingPenalty(bands, K_final, bend_scale);
        const double diag_damp = 1e-3 * static_cast<double>(std::max(1.0f, med_e) * inv_sigma2);
        for (int k = 0; k < K_final; ++k) bands[static_cast<size_t>(k)][0] += diag_damp;

        std::vector<double> alpha_d = solveCyclicHeptadiagonalSPD(K_final, bands, rhs);
        std::vector<float> alpha(static_cast<size_t>(K_final), 0.0f);
        float max_abs = 0.0f;
        for (int k = 0; k < K_final; ++k) {
            alpha[static_cast<size_t>(k)] = clampf(static_cast<float>(alpha_d[static_cast<size_t>(k)]), -1.5f, 1.5f);
            max_abs = std::max(max_abs, std::abs(alpha[static_cast<size_t>(k)]));
        }
        applySafeNormalUpdate(P, rb.handle_normals, alpha, bound_center, bound_radius, has_radius_bound);
        if (max_abs < 0.015f) break;
    }

    // Final Readout
    ensurePositiveArea(P);
    res.control_points_rect = P;
    res.control_points_img.resize(P.size());
    for (size_t i = 0; i < P.size(); ++i) res.control_points_img[i] = mapToImg(P[i], H);

    const int out_sub = std::max(8, sub);
    std::vector<Point2f> normals_dense;
    evaluateClosedBSpline(P, out_sub, res.contour_rect, &normals_dense, &res.curvature);
    res.contour_img.resize(res.contour_rect.size());
    for (size_t i = 0; i < res.contour_rect.size(); ++i) res.contour_img[i] = mapToImg(res.contour_rect[i], H);

    computePolygonMetrics(res.contour_rect, res.area, res.perimeter, res.centroid_rect);
    res.centroid_img = mapToImg(res.centroid_rect, H);
    res.circularity = (res.perimeter > 1e-4f)
                          ? clampf(4.0f * kPi * res.area / (res.perimeter * res.perimeter), 0.0f, 1.0f)
                          : 0.0f;

    RibbonData rb_final = buildCurvilinearRibbonFromField(field, P, sub, 2.0f, 2.0f, step_v_fine, outward, cfg, ep, nullptr, H);
    const int idx0 = clampi(static_cast<int>(std::round(-rb_final.v_min / rb_final.step_v)), 1, rb_final.n_v - 2);
    res.handle_confidence.assign(P.size(), 0.0f);
    double sum_e = 0.0;
    int sum_sup = 0;
    for (int k = 0; k < K_final; ++k) {
        int k_sup = 0;
        for (int s = 0; s < sub; ++s) {
            const int j = k * sub + s;
            float best_er = 0.0f;
            for (int d = -2; d <= 2; ++d) {
                const int iv = clampi(idx0 + d, 0, rb_final.n_v - 1);
                best_er = std::max(best_er, rb_final.e_raw[static_cast<size_t>(j)][static_cast<size_t>(iv)]);
            }
            sum_e += static_cast<double>(best_er);
            if (best_er >= model.eff_edge_thresh) {
                ++k_sup;
                ++sum_sup;
            }
        }
        res.handle_confidence[static_cast<size_t>(k)] = static_cast<float>(k_sup) / static_cast<float>(sub);
    }

    res.mean_edge_strength = (rb_final.M > 0) ? static_cast<float>(sum_e / static_cast<double>(rb_final.M)) : 0.0f;
    res.mean_uniformity = (rb_final.M > 0) ? (static_cast<float>(sum_sup) / static_cast<float>(rb_final.M)) : 0.0f;
    res.outer_iters_used = outer_iters;
    res.converged = converged;
    res.valid = (res.area > 4.0f && res.mean_uniformity >= 0.25f);
    return res;
}

} // namespace

// ============================================================================
// Public API Implementations
// ============================================================================

std::vector<Point2f> interpolateClosedBSpline(const std::vector<Point2f>& curve_points) {
    const int K = static_cast<int>(curve_points.size());
    if (K < 3) return curve_points;

    std::vector<double> diag(static_cast<size_t>(K), 4.0);
    diag[0] = 3.0;
    diag[static_cast<size_t>(K - 1)] = 3.0;

    std::vector<double> u(static_cast<size_t>(K), 0.0);
    u[0] = 1.0;
    u[static_cast<size_t>(K - 1)] = 1.0;
    const std::vector<double> z = solveTridiagUnitOff(diag, u);
    const double denom = 1.0 + z[0] + z[static_cast<size_t>(K - 1)];

    std::vector<double> rhs_x(static_cast<size_t>(K));
    std::vector<double> rhs_y(static_cast<size_t>(K));
    for (int k = 0; k < K; ++k) {
        rhs_x[static_cast<size_t>(k)] = 6.0 * static_cast<double>(curve_points[static_cast<size_t>(k)].x);
        rhs_y[static_cast<size_t>(k)] = 6.0 * static_cast<double>(curve_points[static_cast<size_t>(k)].y);
    }
    const std::vector<double> yx = solveTridiagUnitOff(diag, rhs_x);
    const std::vector<double> yy = solveTridiagUnitOff(diag, rhs_y);

    const double fx = (yx[0] + yx[static_cast<size_t>(K - 1)]) / denom;
    const double fy = (yy[0] + yy[static_cast<size_t>(K - 1)]) / denom;

    std::vector<Point2f> P(static_cast<size_t>(K));
    for (int k = 0; k < K; ++k) {
        P[static_cast<size_t>(k)] = {
            static_cast<float>(yx[static_cast<size_t>(k)] - fx * z[static_cast<size_t>(k)]),
            static_cast<float>(yy[static_cast<size_t>(k)] - fy * z[static_cast<size_t>(k)])
        };
    }
    return P;
}

void evaluateClosedBSpline(const std::vector<Point2f>& control_points,
                           int samples_per_span,
                           std::vector<Point2f>& out_points,
                           std::vector<Point2f>* out_normals,
                           std::vector<float>* out_curvature) {
    out_points.clear();
    if (out_normals) out_normals->clear();
    if (out_curvature) out_curvature->clear();
    const int K = static_cast<int>(control_points.size());
    if (K < 3) return;
    const int sub = std::max(1, samples_per_span);
    const int N = K * sub;
    out_points.resize(static_cast<size_t>(N));
    if (out_normals) out_normals->resize(static_cast<size_t>(N));
    if (out_curvature) out_curvature->resize(static_cast<size_t>(N));

    for (int i = 0; i < K; ++i) {
        for (int s = 0; s < sub; ++s) {
            const int idx = i * sub + s;
            const float tau = static_cast<float>(s) / static_cast<float>(sub);
            const BSplineEval ev = evalBSplineSpan(control_points, i, tau);
            out_points[static_cast<size_t>(idx)] = ev.pos;
            if (out_normals) (*out_normals)[static_cast<size_t>(idx)] = ev.normal;
            if (out_curvature) (*out_curvature)[static_cast<size_t>(idx)] = ev.kappa;
        }
    }
}

namespace {

// Make blob snapping invariant to image intensity scale ([0..1] float, [0..255] 8-bit, [0..65535] 16-bit).
// Zero-copy pass-through for standard [0..255]-scale images.
const ImageF32& normalizeBlobImgForSnap(const ImageF32& img, ImageF32& owned_scaled) {
    if (img.empty()) return img;
    const size_t n = img.data.size();
    const size_t step = std::max<size_t>(1, n / 20000);
    float mn = img.data[0];
    float mx = img.data[0];
    for (size_t i = 0; i < n; i += step) {
        const float v = img.data[i];
        if (std::isfinite(v)) {
            if (v < mn) mn = v;
            if (v > mx) mx = v;
        }
    }
    const float dyn = mx - mn;
    if (dyn > 1e-6f && (dyn < 128.0f || dyn > 512.0f)) {
        owned_scaled = ImageF32(img.width, img.height, 0.0f);
        const float inv = 255.0f / dyn;
        for (size_t i = 0; i < n; ++i) {
            owned_scaled.data[i] = (img.data[i] - mn) * inv;
        }
        return owned_scaled;
    }
    return img;
}

} // namespace

BlobSnapResult snapBlobFromSeed(const ImageF32& img_in,
                                Point2f seed,
                                const BlobSnapConfig& cfg) {
    if (img_in.empty() || !validate(cfg)) return {};
    ImageF32 scaled_buf;
    const ImageF32& img = normalizeBlobImgForSnap(img_in, scaled_buf);
    const Homography3x3* H = nullptr;
    const GradientField2D* precomputed_grad = nullptr;
    const float roi_rad = std::max(cfg.min_radius + 4.0f, cfg.max_radius);
    const Rect roi = computePaddedCircleROI(img, seed, roi_rad, 8.0f, H);
    GradientField2D owned_field;
    const GradientField2D& field = acquireGradientField(img, roi, cfg, precomputed_grad, owned_field);

    const SnapEngineParams ep = toEngineParams(cfg);
    const SnapRegionModel model = estimateDiskRegionModel(field, seed, cfg.seed_sample_radius, ep, H);

    if (cfg.shape == BlobShapeConstraint::Circular) {
        PolarSweepResult sw = runPolarRadonWithRescue(field, seed, roi_rad, false, true, cfg, ep, model, H);
        return runCircularSnapCore(field, sw, roi_rad, true, cfg, ep, model, H);
    }

    PolarSweepResult sw;
    if (cfg.init_mode == BlobInitMode::SeedCircle) {
        const int K0 = std::max(8, cfg.min_control_points);
        const float r0 = std::max(cfg.min_radius + 1.5f, 0.5f * cfg.handle_spacing);
        sw.poly.resize(static_cast<size_t>(K0));
        for (int k = 0; k < K0; ++k) {
            const float th = (2.0f * kPi * static_cast<float>(k)) / static_cast<float>(K0);
            sw.poly[static_cast<size_t>(k)] = {seed.x + r0 * std::cos(th), seed.y + r0 * std::sin(th)};
        }
    } else {
        sw = runPolarRadonWithRescue(field, seed, roi_rad, false, true, cfg, ep, model, H);
    }

    Point2f anchor = {};
    std::vector<Point2f> P0 = fitInitialBSplineFromPolygon(sw.poly, cfg, anchor);
    return runFreeSplineSnapCore(field, std::move(P0), sw.poly, seed, cfg.max_radius, true,
                                 true, false, sw.hit_max_radius, cfg, ep, model, H);
}

BlobSnapResult snapBlobFromCircle(const ImageF32& img_in,
                                  Point2f center,
                                  float radius,
                                  const BlobSnapConfig& cfg) {
    if (img_in.empty() || radius <= 1.0f || !validate(cfg)) return {};
    ImageF32 scaled_buf;
    const ImageF32& img = normalizeBlobImgForSnap(img_in, scaled_buf);
    const Homography3x3* H = nullptr;
    const GradientField2D* precomputed_grad = nullptr;
    const bool outward = cfg.outward;
    const float roi_rad = outward ? std::max(radius + 8.0f, cfg.max_radius) : (radius + 4.0f);
    const Rect roi = computePaddedCircleROI(img, center, roi_rad, 8.0f, H);
    GradientField2D owned_field;
    const GradientField2D& field = acquireGradientField(img, roi, cfg, precomputed_grad, owned_field);

    const SnapEngineParams ep = toEngineParams(cfg);
    const SnapRegionModel model = outward
                                      ? estimateDiskRegionModel(field, center, std::min(radius * 0.6f, cfg.seed_sample_radius), ep, H)
                                      : estimateRingRegionModel(field, center, radius, std::max(2.5f, cfg.seed_sample_radius), ep, H);

    if (cfg.shape == BlobShapeConstraint::Circular) {
        BlobSnapConfig sw_cfg = cfg;
        if (outward) sw_cfg.min_radius = std::max(cfg.min_radius, 0.5f * radius);
        PolarSweepResult sw = runPolarRadonWithRescue(field, center, radius, !outward, outward, sw_cfg, ep, model, H);
        return runCircularSnapCore(field, sw, outward ? roi_rad : radius, outward, cfg, ep, model, H);
    }

    if (outward) {
        const int K0 = clampi(static_cast<int>(std::ceil(2.0f * kPi * radius / std::max(2.0f, cfg.handle_spacing))),
                              std::max(8, cfg.min_control_points), std::max(8, cfg.max_control_points));
        std::vector<Point2f> init_poly(static_cast<size_t>(K0));
        for (int k = 0; k < K0; ++k) {
            const float th = (2.0f * kPi * static_cast<float>(k)) / static_cast<float>(K0);
            init_poly[static_cast<size_t>(k)] = {center.x + radius * std::cos(th), center.y + radius * std::sin(th)};
        }
        Point2f anchor = {};
        std::vector<Point2f> P0 = fitInitialBSplineFromPolygon(init_poly, cfg, anchor);
        return runFreeSplineSnapCore(field, std::move(P0), init_poly, center, roi_rad, true,
                                     true, false, false, cfg, ep, model, H);
    }

    // Inward FreeSpline cinching from enclosing circle ROI:
    // Stage 1: Inward Polar Radon (with off-center rescue!) produces outer visibility hull W >= Omega
    // Stage 2: Inward Curvilinear-Ribbon Radon cinches concavity bridges along -N_out into concave bays!
    PolarSweepResult sw = runPolarRadonWithRescue(field, center, radius, true, false, cfg, ep, model, H);
    Point2f anchor = {};
    std::vector<Point2f> P0 = fitInitialBSplineFromPolygon(sw.poly, cfg, anchor);
    return runFreeSplineSnapCore(field, std::move(P0), sw.poly, center, radius, true,
                                 false, sw.recentered, false, cfg, ep, model, H);
}

BlobSnapResult snapBlobFromContour(const ImageF32& img_in,
                                   const std::vector<Point2f>& init_contour,
                                   const BlobSnapConfig& cfg) {
    if (img_in.empty() || init_contour.size() < 3 || !validate(cfg)) return {};
    ImageF32 scaled_buf;
    const ImageF32& img = normalizeBlobImgForSnap(img_in, scaled_buf);
    const Homography3x3* H = nullptr;
    const GradientField2D* precomputed_grad = nullptr;
    float area = 0.0f, perim = 0.0f;
    Point2f centroid = {};
    computePolygonMetrics(init_contour, area, perim, centroid);

    float max_dist = 0.0f;
    for (const auto& p : init_contour) {
        max_dist = std::max(max_dist, std::hypot(p.x - centroid.x, p.y - centroid.y));
    }

    const float margin_rect = cfg.outward ? std::max(24.0f, 0.5f * max_dist) : 12.0f;
    const Rect roi = computePaddedPolygonROI(img, init_contour, margin_rect, 8.0f, H);
    GradientField2D owned_field;
    const GradientField2D& field = acquireGradientField(img, roi, cfg, precomputed_grad, owned_field);

    const SnapEngineParams ep = toEngineParams(cfg);
    const SnapRegionModel model = cfg.outward
                                      ? estimateDiskRegionModel(field, centroid, cfg.seed_sample_radius, ep, H)
                                      : estimatePerimeterRegionModel(field, init_contour, ep, H);

    if (cfg.shape == BlobShapeConstraint::Circular) {
        PolarSweepResult sw = runPolarRadonWithRescue(field, centroid, max_dist, !cfg.outward, cfg.outward,
                                                      cfg, ep, model, H);
        return runCircularSnapCore(field, sw, cfg.outward ? cfg.max_radius : max_dist,
                                   cfg.outward, cfg, ep, model, H);
    }

    Point2f anchor = {};
    std::vector<Point2f> P0 = fitInitialBSplineFromPolygon(init_contour, cfg, anchor);
    return runFreeSplineSnapCore(field, std::move(P0), init_contour, centroid,
                                 cfg.outward ? cfg.max_radius : (max_dist + 2.0f), !cfg.outward,
                                 cfg.outward, false, false, cfg, ep, model, H);
}

BlobSnapResult snapBlobFromBox(const ImageF32& img,
                               const Rect& roi,
                               const BlobSnapConfig& cfg) {
    if (img.empty() || roi.empty()) return {};
    const float x0 = static_cast<float>(roi.x);
    const float y0 = static_cast<float>(roi.y);
    const float x1 = static_cast<float>(roi.x + roi.width);
    const float y1 = static_cast<float>(roi.y + roi.height);
    const std::vector<Point2f> box = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    return snapBlobFromContour(img, box, cfg);
}

BlobSnapResult snapCircle(const ImageF32& img,
                          Point2f center,
                          float radius,
                          bool outward,
                          BlobSnapConfig cfg) {
    cfg.shape = BlobShapeConstraint::Circular;
    cfg.outward = outward;
    if (outward && radius <= 1.0f) {
        return snapBlobFromSeed(img, center, cfg);
    }
    return snapBlobFromCircle(img, center, radius, cfg);
}

} // namespace tools
} // namespace fia
