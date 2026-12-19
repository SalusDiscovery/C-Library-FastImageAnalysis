#include "fia/tools/tie.hpp"

#include "fia/tools/background.hpp"
#include "fia/tools/fft.hpp"
#include "fia/tools/morphology.hpp"
#include "fia/tools/param_checks_autogen.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <vector>

namespace fia {
namespace tools {

namespace {

constexpr double kPi = 3.141592653589793238462643383279502884;

std::vector<float> buildFreqAxis(int m, double L) {
    std::vector<float> f(static_cast<size_t>(m), 0.0f);
    const int half = m / 2;
    const double inv_L = 1.0 / L;
    for (int i = 0; i < m; ++i) {
        const int k = (i < half) ? i : (i - m);
        f[static_cast<size_t>(i)] = static_cast<float>(static_cast<double>(k) * inv_L);
    }
    return f;
}

float percentileValue(const ImageF32& img, float pct_0_100) {
    if (img.empty()) return 0.0f;
    std::vector<float> vals;
    vals.reserve(img.size());
    for (float v : img.data) {
        if (std::isfinite(v)) vals.push_back(v);
    }
    if (vals.empty()) return 0.0f;
    const double q = std::clamp(static_cast<double>(pct_0_100) / 100.0, 0.0, 1.0);
    const size_t idx = std::min(vals.size() - 1,
                                static_cast<size_t>(std::lround(q * static_cast<double>(vals.size() - 1))));
    std::nth_element(vals.begin(), vals.begin() + static_cast<ptrdiff_t>(idx), vals.end());
    return vals[idx];
}

} // namespace

TieResult computeTiePhase(const ImageF32& lo,
                          const ImageF32& hi,
                          const ImageF32* mid,
                          const TieConfig& cfg) {
    TieResult res;
    if (lo.empty() || hi.empty() || lo.width != hi.width || lo.height != hi.height) {
        return res;
    }
    if (!validate(cfg)) {
        return res;
    }
    const bool has_mid = (mid != nullptr && !mid->empty() &&
                          mid->width == lo.width && mid->height == lo.height);

    const int w = lo.width;
    const int h = lo.height;
    const int M = 2 * w;
    const int N = 2 * h;
    const size_t npix = lo.size();

    const double dx_m = (static_cast<double>(cfg.pixel_size_um) * 1e-6) /
                        std::max(1e-6, static_cast<double>(cfg.magnification));
    const double dz_m = std::max(1e-12, static_cast<double>(cfg.dz_um) * 1e-6);
    const double wl_m = std::max(1e-12, static_cast<double>(cfg.wavelength_nm) * 1e-9);
    const double neg_k_over_dz = -(2.0 * kPi / wl_m) / dz_m;

    // 1. Build frequency axes u, v and exact Tikhonov inverse Laplacian H_TIE(u, v)
    const double L0X = dx_m * static_cast<double>(M);
    const double L0Y = dx_m * static_cast<double>(N);
    const std::vector<float> u = buildFreqAxis(M, L0X);
    const std::vector<float> v = buildFreqAxis(N, L0Y);

    double alpha = 1e-24; // tiny floor to keep DC = 0 when unregularized
    if (cfg.cutoff_px > 0.0f) {
        const double fc = 1.0 / (static_cast<double>(cfg.cutoff_px) * dx_m);
        const double lam_c = -4.0 * kPi * kPi * fc * fc;
        alpha = lam_c * lam_c;
    }

    ImageF32 neg_inv_lam(M, N, 0.0f);
    for (int y = 0; y < N; ++y) {
        const double vy2 = static_cast<double>(v[static_cast<size_t>(y)]) *
                           static_cast<double>(v[static_cast<size_t>(y)]);
        float* row = neg_inv_lam.row(y);
        for (int x = 0; x < M; ++x) {
            const double ux2 = static_cast<double>(u[static_cast<size_t>(x)]) *
                               static_cast<double>(u[static_cast<size_t>(x)]);
            const double lam = -4.0 * kPi * kPi * (ux2 + vy2);
            const double denom = lam * lam + alpha;
            row[x] = (denom > 0.0) ? static_cast<float>(lam / denom) : 0.0f;
        }
    }

    // 2. Compute -k * dI/dz (Teague/Zuo TIE: div(I grad phi) = -k dI/dz)
    ImageF32 kdIdz(w, h, 0.0f);
    double inv_mean_i = 1.0;
    if (cfg.simple) {
        double sum_i = 0.0;
        if (has_mid) {
            for (size_t i = 0; i < npix; ++i) sum_i += static_cast<double>(mid->data[i]);
        } else {
            for (size_t i = 0; i < npix; ++i) {
                sum_i += 0.5 * (static_cast<double>(lo.data[i]) + static_cast<double>(hi.data[i]));
            }
        }
        const double mean_i = sum_i / static_cast<double>(npix);
        if (std::abs(mean_i) > 1e-12) inv_mean_i = 1.0 / mean_i;
    }
    const double scale_factor = neg_k_over_dz * inv_mean_i;
    for (size_t i = 0; i < npix; ++i) {
        kdIdz.data[i] = static_cast<float>((static_cast<double>(hi.data[i]) - static_cast<double>(lo.data[i])) * scale_factor);
    }

    // 3. Mirror-replicate to 2W x 2H (Neumann zero-flux BCs) and solve first Poisson equation
    ImageF32 kdIdz_2x = mirrorReplicate2x(kdIdz);
    ComplexImageF32 F_psi = fft2DForward(kdIdz_2x);
    for (size_t i = 0; i < F_psi.size(); ++i) {
        F_psi.data[i] *= neg_inv_lam.data[i];
    }

    ImageF32 phase(w, h, 0.0f);
    if (cfg.simple) {
        ImageF32 phi_2x = fft2DInverseReal(F_psi);
        for (int y = 0; y < h; ++y) {
            std::copy_n(phi_2x.row(y), w, phase.row(y));
        }
    } else {
        // Full Teague 2-Poisson non-uniform intensity TIE solver:
        //   dx_psi = Re(IFFT(2*pi*i*u * F_psi)), dy_psi = Re(IFFT(2*pi*i*v * F_psi))
        const float two_pi = static_cast<float>(2.0 * kPi);
        ComplexImageF32 F_dx(M, N);
        ComplexImageF32 F_dy(M, N);
        for (int y = 0; y < N; ++y) {
            const float wy = two_pi * v[static_cast<size_t>(y)];
            const std::complex<float>* frow = F_psi.row(y);
            std::complex<float>* dxrow = F_dx.row(y);
            std::complex<float>* dyrow = F_dy.row(y);
            for (int x = 0; x < M; ++x) {
                const float wx = two_pi * u[static_cast<size_t>(x)];
                // Multiply by i * w: (a + bi) * (i*w) = (-b*w) + (a*w)i
                const float re = frow[x].real();
                const float im = frow[x].imag();
                dxrow[x] = {-im * wx, re * wx};
                dyrow[x] = {-im * wy, re * wy};
            }
        }
        ImageF32 gx = fft2DInverseReal(F_dx);
        ImageF32 gy = fft2DInverseReal(F_dy);

        // Floor in-focus intensity I0 and mirror-replicate
        ImageF32 I0(w, h, 0.0f);
        float max_i0 = 0.0f;
        for (size_t i = 0; i < npix; ++i) {
            const float val = has_mid ? mid->data[i] : (0.5f * (lo.data[i] + hi.data[i]));
            I0.data[i] = val;
            if (val > max_i0) max_i0 = val;
        }
        const float floor_val = std::max(1e-12f, cfg.intensity_floor_frac * max_i0);
        for (float& val : I0.data) {
            if (val < floor_val) val = floor_val;
        }
        ImageF32 I0_2x = mirrorReplicate2x(I0);

        for (size_t i = 0; i < gx.size(); ++i) {
            const float inv_i0 = 1.0f / I0_2x.data[i];
            gx.data[i] *= inv_i0;
            gy.data[i] *= inv_i0;
        }

        // Exact divergence in Fourier space (all columns!): F{d/dx(gx) + d/dy(gy)} * H_TIE
        ComplexImageF32 F_gx = fft2DForward(gx);
        ComplexImageF32 F_gy = fft2DForward(gy);
        ComplexImageF32 F_phi(M, N);
        for (int y = 0; y < N; ++y) {
            const float wy = two_pi * v[static_cast<size_t>(y)];
            const std::complex<float>* xrow = F_gx.row(y);
            const std::complex<float>* yrow = F_gy.row(y);
            const float* hrow = neg_inv_lam.row(y);
            std::complex<float>* prow = F_phi.row(y);
            for (int x = 0; x < M; ++x) {
                const float wx = two_pi * u[static_cast<size_t>(x)];
                const float div_re = -xrow[x].imag() * wx - yrow[x].imag() * wy;
                const float div_im =  xrow[x].real() * wx + yrow[x].real() * wy;
                prow[x] = {div_re * hrow[x], div_im * hrow[x]};
            }
        }
        ImageF32 phi_2x = fft2DInverseReal(F_phi);
        for (int y = 0; y < h; ++y) {
            std::copy_n(phi_2x.row(y), w, phase.row(y));
        }
    }

    // 4. Optional post-TIE background removal (port of TIEPhaseCalculator.java methods)
    if (cfg.bg_method == TieBgMethod::None) {
        res.phase = std::move(phase);
        return res;
    }

    if (cfg.bg_method == TieBgMethod::RollingBall) {
        res.background = rollingBallBackground(phase, cfg.rbf_radius, false,
                                               cfg.rbf_paraboloid, cfg.rbf_presmooth, true);
        res.phase = ImageF32(w, h, 0.0f);
        for (size_t i = 0; i < npix; ++i) {
            res.phase.data[i] = phase.data[i] - res.background.data[i];
        }
        return res;
    }

    MaskU8 rbf_bg;
    MaskU8 var_bg;

    if (cfg.bg_method == TieBgMethod::RbfWeighted || cfg.bg_method == TieBgMethod::ComboWeighted) {
        rbf_bg = MaskU8(w, h, 0);
        if (cfg.rbf_percentile > 0.0f) {
            ImageF32 rbf_sub = rollingBallBackground(phase, cfg.rbf_radius, false,
                                                     cfg.rbf_paraboloid, cfg.rbf_presmooth, false);
            const float cut = percentileValue(rbf_sub, std::min(100.0f, cfg.rbf_percentile));
            for (size_t i = 0; i < npix; ++i) {
                rbf_bg.data[i] = (rbf_sub.data[i] <= cut) ? 1 : 0;
            }
        }
    }

    if (cfg.bg_method == TieBgMethod::VarWeighted || cfg.bg_method == TieBgMethod::ComboWeighted) {
        VarianceWeightsResult vw = computeVarianceWeights(hi, cfg.var_radius, 2.0f, cfg.filter_sd_zeros);
        MaskU8 raw_bg(w, h, 0);
        const float sd_cut = vw.mode + cfg.var_sigma * vw.mad;
        for (size_t i = 0; i < npix; ++i) {
            const float sd = vw.local_sd.data[i];
            raw_bg.data[i] = (std::isfinite(sd) && sd > 0.0f && sd <= sd_cut) ? 1 : 0;
        }
        const int open_r = std::max(1, static_cast<int>(std::lround(2.0f * cfg.var_radius)));
        var_bg = morphOpenMask(raw_bg, open_r, StructElemShape::Disk);
        res.var_weights = std::move(vw.weights);
    }

    if (cfg.bg_method == TieBgMethod::ComboWeighted) {
        res.bg_mask = maskOr(var_bg, rbf_bg);
        res.var_mask = std::move(var_bg);
        res.rbf_mask = std::move(rbf_bg);
    } else if (cfg.bg_method == TieBgMethod::RbfWeighted) {
        res.bg_mask = rbf_bg;
        res.rbf_mask = std::move(rbf_bg);
    } else {
        res.bg_mask = var_bg;
        res.var_mask = std::move(var_bg);
    }

    // Weighted background surface via power-law decay FFT convolution:
    //   BG = Convolve(phase * W, K_decay) / Convolve(W, K_decay)
    ImageF32 w_img(w, h, 0.0f);
    ImageF32 pw_img(w, h, 0.0f);
    for (size_t i = 0; i < npix; ++i) {
        const float wv = res.bg_mask.data[i] ? 1.0f : 0.0f;
        w_img.data[i] = wv;
        pw_img.data[i] = phase.data[i] * wv;
    }
    ImageF32 num = decayKernelConvolve(pw_img, cfg.decay_radius, cfg.decay_power);
    ImageF32 den = decayKernelConvolve(w_img, cfg.decay_radius, cfg.decay_power);

    res.background = ImageF32(w, h, 0.0f);
    res.phase = ImageF32(w, h, 0.0f);
    for (size_t i = 0; i < npix; ++i) {
        const float d = den.data[i];
        const float bgv = (d > 1e-7f) ? (num.data[i] / d) : 0.0f;
        res.background.data[i] = bgv;
        res.phase.data[i] = phase.data[i] - bgv;
    }
    return res;
}

} // namespace tools
} // namespace fia
