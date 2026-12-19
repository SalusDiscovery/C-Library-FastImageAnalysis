#pragma once

#include "fia/tools/types.hpp"

#include <complex>
#include <vector>

namespace fia {
namespace tools {

// Complex 2D image buffer (row-major, width x height).
struct ComplexImageF32 {
    int width = 0;
    int height = 0;
    std::vector<std::complex<float>> data;

    ComplexImageF32() = default;
    ComplexImageF32(int w, int h, std::complex<float> fill = {0.0f, 0.0f})
        : width(w), height(h), data(static_cast<size_t>(w) * static_cast<size_t>(h), fill) {}

    bool empty() const { return width <= 0 || height <= 0 || data.empty(); }
    size_t size() const { return data.size(); }
    std::complex<float>* row(int y) { return data.data() + static_cast<size_t>(y) * static_cast<size_t>(width); }
    const std::complex<float>* row(int y) const { return data.data() + static_cast<size_t>(y) * static_cast<size_t>(width); }
    std::complex<float>& at(int x, int y) { return data[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
    const std::complex<float>& at(int x, int y) const { return data[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
};

// Smallest power of 2 >= n (returns 1 for n <= 1).
int nextPowerOf2(int n);

// Exact 1D FFT (Radix-2 Cooley-Tukey for powers of 2; Bluestein chirp-z for arbitrary N).
// When inverse == true, divides by N (unnormalized forward, 1/N inverse).
void fft1D(std::vector<std::complex<float>>& buf, bool inverse = false);

// Exact 2D FFT on arbitrary dimensions (W x H).
ComplexImageF32 fft2DForward(const ImageF32& img);
void fft2DInPlace(ComplexImageF32& buf, bool inverse = false);
ImageF32 fft2DInverseReal(const ComplexImageF32& spectrum);

// Center-padded power-of-2 square image with edge-clamped border replication (matches TIECalculator.pad2Power2).
ImageF32 padEdgeToPowerOf2Square(const ImageF32& img, int& origin_x, int& origin_y);

// Mirror-replicated 2W x 2H image [A, fliplr(A); flipud(A), flipud(fliplr(A))] for Neumann BCs.
ImageF32 mirrorReplicate2x(const ImageF32& img);

} // namespace tools
} // namespace fia
