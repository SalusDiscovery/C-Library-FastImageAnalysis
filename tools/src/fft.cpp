#include "fia/tools/fft.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fia {
namespace tools {

namespace {

constexpr double kPi = 3.141592653589793238462643383279502884;

inline bool isPowerOf2(int n) {
    return n > 0 && (n & (n - 1)) == 0;
}

// Precomputed 1D Radix-2 FFT plan (power-of-2 length M)
struct Radix2Plan {
    int n = 0;
    std::vector<int> bitrev;
    std::vector<std::complex<float>> twiddles_fwd; // stage-ordered twiddles
    std::vector<std::complex<float>> twiddles_inv;

    explicit Radix2Plan(int m) : n(m) {
        if (m <= 1) return;
        int log2n = 0;
        while ((1 << log2n) < m) ++log2n;
        bitrev.resize(static_cast<size_t>(m));
        for (int i = 0; i < m; ++i) {
            int r = 0;
            for (int b = 0; b < log2n; ++b) {
                if (i & (1 << b)) r |= (1 << (log2n - 1 - b));
            }
            bitrev[static_cast<size_t>(i)] = r;
        }
        twiddles_fwd.reserve(static_cast<size_t>(m));
        twiddles_inv.reserve(static_cast<size_t>(m));
        for (int len = 2; len <= m; len <<= 1) {
            const int half = len >> 1;
            const double ang_step = -2.0 * kPi / static_cast<double>(len);
            for (int j = 0; j < half; ++j) {
                const double a = ang_step * static_cast<double>(j);
                const float cs = static_cast<float>(std::cos(a));
                const float sn = static_cast<float>(std::sin(a));
                twiddles_fwd.emplace_back(cs, sn);
                twiddles_inv.emplace_back(cs, -sn);
            }
        }
    }

    void execute(std::complex<float>* x, bool inverse, bool scale_inv = true) const {
        if (n <= 1) return;
        for (int i = 0; i < n; ++i) {
            const int j = bitrev[static_cast<size_t>(i)];
            if (i < j) std::swap(x[i], x[j]);
        }
        const auto& tw = inverse ? twiddles_inv : twiddles_fwd;
        size_t tw_off = 0;
        for (int len = 2; len <= n; len <<= 1) {
            const int half = len >> 1;
            for (int i = 0; i < n; i += len) {
                for (int j = 0; j < half; ++j) {
                    const std::complex<float> u = x[i + j];
                    const std::complex<float> v = x[i + j + half] * tw[tw_off + static_cast<size_t>(j)];
                    x[i + j] = u + v;
                    x[i + j + half] = u - v;
                }
            }
            tw_off += static_cast<size_t>(half);
        }
        if (inverse && scale_inv) {
            const float inv_n = 1.0f / static_cast<float>(n);
            for (int i = 0; i < n; ++i) x[i] *= inv_n;
        }
    }
};

// General arbitrary-length 1D FFT plan (Radix-2 direct or Bluestein chirp-z via Radix-2)
struct Fft1DPlan {
    int n = 0;
    bool pow2 = true;
    int m = 0;
    Radix2Plan r2;
    std::vector<std::complex<float>> chirp_fwd;
    std::vector<std::complex<float>> chirp_inv;
    std::vector<std::complex<float>> bfft_fwd;
    std::vector<std::complex<float>> bfft_inv;

    explicit Fft1DPlan(int len)
        : n(len),
          pow2(isPowerOf2(len)),
          m(pow2 ? len : nextPowerOf2(std::max(1, 2 * len - 1))),
          r2(m) {
        if (n <= 1 || pow2) return;
        chirp_fwd.resize(static_cast<size_t>(n));
        chirp_inv.resize(static_cast<size_t>(n));
        for (int k = 0; k < n; ++k) {
            // angle = -pi * (k^2 mod 2n) / n for forward
            const int64_t k2 = (static_cast<int64_t>(k) * static_cast<int64_t>(k)) % (2LL * n);
            const double ang = -kPi * static_cast<double>(k2) / static_cast<double>(n);
            const float cs = static_cast<float>(std::cos(ang));
            const float sn = static_cast<float>(std::sin(ang));
            chirp_fwd[static_cast<size_t>(k)] = {cs, sn};
            chirp_inv[static_cast<size_t>(k)] = {cs, -sn};
        }
        bfft_fwd.assign(static_cast<size_t>(m), {0.0f, 0.0f});
        bfft_inv.assign(static_cast<size_t>(m), {0.0f, 0.0f});
        bfft_fwd[0] = std::conj(chirp_fwd[0]);
        bfft_inv[0] = std::conj(chirp_inv[0]);
        for (int k = 1; k < n; ++k) {
            const auto bf = std::conj(chirp_fwd[static_cast<size_t>(k)]);
            const auto bi = std::conj(chirp_inv[static_cast<size_t>(k)]);
            bfft_fwd[static_cast<size_t>(k)] = bf;
            bfft_fwd[static_cast<size_t>(m - k)] = bf;
            bfft_inv[static_cast<size_t>(k)] = bi;
            bfft_inv[static_cast<size_t>(m - k)] = bi;
        }
        r2.execute(bfft_fwd.data(), false, false);
        r2.execute(bfft_inv.data(), false, false);
    }

    void execute(std::complex<float>* x, bool inverse, std::vector<std::complex<float>>& scratch) const {
        if (n <= 1) return;
        if (pow2) {
            r2.execute(x, inverse, true);
            return;
        }
        const auto& chirp = inverse ? chirp_inv : chirp_fwd;
        const auto& bfft = inverse ? bfft_inv : bfft_fwd;
        scratch.assign(static_cast<size_t>(m), {0.0f, 0.0f});
        for (int k = 0; k < n; ++k) {
            scratch[static_cast<size_t>(k)] = x[k] * chirp[static_cast<size_t>(k)];
        }
        r2.execute(scratch.data(), false, false);
        for (int k = 0; k < m; ++k) {
            scratch[static_cast<size_t>(k)] *= bfft[static_cast<size_t>(k)];
        }
        r2.execute(scratch.data(), true, true);
        if (inverse) {
            const float inv_n = 1.0f / static_cast<float>(n);
            for (int k = 0; k < n; ++k) {
                x[k] = scratch[static_cast<size_t>(k)] * chirp[static_cast<size_t>(k)] * inv_n;
            }
        } else {
            for (int k = 0; k < n; ++k) {
                x[k] = scratch[static_cast<size_t>(k)] * chirp[static_cast<size_t>(k)];
            }
        }
    }
};

} // namespace

int nextPowerOf2(int n) {
    if (n <= 1) return 1;
    int p = 1;
    while (p < n && p < (1 << 29)) p <<= 1;
    return p;
}

void fft1D(std::vector<std::complex<float>>& buf, bool inverse) {
    const int n = static_cast<int>(buf.size());
    if (n <= 1) return;
    Fft1DPlan plan(n);
    std::vector<std::complex<float>> scratch;
    plan.execute(buf.data(), inverse, scratch);
}

void fft2DInPlace(ComplexImageF32& buf, bool inverse) {
    if (buf.empty()) return;
    const int w = buf.width;
    const int h = buf.height;

    // Pass 1: transform every row
    if (w > 1) {
        Fft1DPlan row_plan(w);
        std::vector<std::complex<float>> scratch;
        for (int y = 0; y < h; ++y) {
            row_plan.execute(buf.row(y), inverse, scratch);
        }
    }

    // Pass 2: transform every column (contiguous buffer for cache friendliness)
    if (h > 1) {
        Fft1DPlan col_plan(h);
        std::vector<std::complex<float>> col(static_cast<size_t>(h));
        std::vector<std::complex<float>> scratch;
        for (int x = 0; x < w; ++x) {
            for (int y = 0; y < h; ++y) {
                col[static_cast<size_t>(y)] = buf.at(x, y);
            }
            col_plan.execute(col.data(), inverse, scratch);
            for (int y = 0; y < h; ++y) {
                buf.at(x, y) = col[static_cast<size_t>(y)];
            }
        }
    }
}

ComplexImageF32 fft2DForward(const ImageF32& img) {
    if (img.empty()) return {};
    ComplexImageF32 out(img.width, img.height);
    const size_t n = img.size();
    for (size_t i = 0; i < n; ++i) {
        out.data[i] = {img.data[i], 0.0f};
    }
    fft2DInPlace(out, false);
    return out;
}

ImageF32 fft2DInverseReal(const ComplexImageF32& spectrum) {
    if (spectrum.empty()) return {};
    ComplexImageF32 tmp = spectrum;
    fft2DInPlace(tmp, true);
    ImageF32 out(tmp.width, tmp.height, 0.0f);
    const size_t n = out.size();
    for (size_t i = 0; i < n; ++i) {
        out.data[i] = tmp.data[i].real();
    }
    return out;
}

ImageF32 padEdgeToPowerOf2Square(const ImageF32& img, int& origin_x, int& origin_y) {
    if (img.empty()) {
        origin_x = 0;
        origin_y = 0;
        return {};
    }
    const int w = img.width;
    const int h = img.height;
    const int sz = nextPowerOf2(std::max(w, h));
    origin_x = sz / 2 - w / 2;
    origin_y = sz / 2 - h / 2;
    ImageF32 out(sz, sz, 0.0f);
    for (int y = 0; y < sz; ++y) {
        const int sy = std::clamp(y - origin_y, 0, h - 1);
        const float* srow = img.row(sy);
        float* drow = out.row(y);
        for (int x = 0; x < sz; ++x) {
            const int sx = std::clamp(x - origin_x, 0, w - 1);
            drow[x] = srow[sx];
        }
    }
    return out;
}

ImageF32 mirrorReplicate2x(const ImageF32& img) {
    if (img.empty()) return {};
    const int w = img.width;
    const int h = img.height;
    ImageF32 out(2 * w, 2 * h, 0.0f);
    for (int y = 0; y < h; ++y) {
        const float* srow = img.row(y);
        float* top = out.row(y);
        float* bot = out.row(2 * h - 1 - y);
        for (int x = 0; x < w; ++x) {
            const float v = srow[x];
            top[x] = v;
            top[2 * w - 1 - x] = v;
            bot[x] = v;
            bot[2 * w - 1 - x] = v;
        }
    }
    return out;
}

} // namespace tools
} // namespace fia
