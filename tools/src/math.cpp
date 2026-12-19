#include "fia/tools/math.hpp"
#include "fia/tools/param_checks_autogen.hpp"

#include <algorithm>
#include <cmath>

namespace fia {
namespace tools {

namespace {

inline bool sameDims(const ImageF32& a, const ImageF32& b) {
    return !a.empty() && !b.empty() && a.width == b.width && a.height == b.height;
}

} // namespace

ImageF32 mathAddScalar(const ImageF32& img, float value) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = img.data[i] + value;
    return out;
}

ImageF32 mathAddImage(const ImageF32& a, const ImageF32& b) {
    if (!sameDims(a, b)) return {};
    ImageF32 out(a.width, a.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = a.data[i] + b.data[i];
    return out;
}

ImageF32 mathSubtractScalar(const ImageF32& img, float value) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = img.data[i] - value;
    return out;
}

ImageF32 mathSubtractImage(const ImageF32& a, const ImageF32& b) {
    if (!sameDims(a, b)) return {};
    ImageF32 out(a.width, a.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = a.data[i] - b.data[i];
    return out;
}

ImageF32 mathMultiplyScalar(const ImageF32& img, float value) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = img.data[i] * value;
    return out;
}

ImageF32 mathMultiplyImage(const ImageF32& a, const ImageF32& b) {
    if (!sameDims(a, b)) return {};
    ImageF32 out(a.width, a.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = a.data[i] * b.data[i];
    return out;
}

ImageF32 mathDivideScalar(const ImageF32& img, float value, float div_zero) {
    if (img.empty()) return {};
    if (value == 0.0f) return ImageF32(img.width, img.height, div_zero);
    const float inv = 1.0f / value;
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = img.data[i] * inv;
    return out;
}

ImageF32 mathDivideImage(const ImageF32& a, const ImageF32& b, float div_zero) {
    if (!sameDims(a, b)) return {};
    ImageF32 out(a.width, a.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) {
        const float denom = b.data[i];
        out.data[i] = (denom != 0.0f) ? (a.data[i] / denom) : div_zero;
    }
    return out;
}

ImageF32 mathMinScalar(const ImageF32& img, float value) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = std::min(img.data[i], value);
    return out;
}

ImageF32 mathMinImage(const ImageF32& a, const ImageF32& b) {
    if (!sameDims(a, b)) return {};
    ImageF32 out(a.width, a.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = std::min(a.data[i], b.data[i]);
    return out;
}

ImageF32 mathMaxScalar(const ImageF32& img, float value) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = std::max(img.data[i], value);
    return out;
}

ImageF32 mathMaxImage(const ImageF32& a, const ImageF32& b) {
    if (!sameDims(a, b)) return {};
    ImageF32 out(a.width, a.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = std::max(a.data[i], b.data[i]);
    return out;
}

ImageF32 mathAverageScalar(const ImageF32& img, float value) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = 0.5f * (img.data[i] + value);
    return out;
}

ImageF32 mathAverageImage(const ImageF32& a, const ImageF32& b) {
    if (!sameDims(a, b)) return {};
    ImageF32 out(a.width, a.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = 0.5f * (a.data[i] + b.data[i]);
    return out;
}

ImageF32 mathDifferenceScalar(const ImageF32& img, float value) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = std::abs(img.data[i] - value);
    return out;
}

ImageF32 mathDifferenceImage(const ImageF32& a, const ImageF32& b) {
    if (!sameDims(a, b)) return {};
    ImageF32 out(a.width, a.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = std::abs(a.data[i] - b.data[i]);
    return out;
}

ImageF32 mathClamp(const ImageF32& img, float lo, float hi) {
    if (img.empty()) return {};
    if (lo > hi) std::swap(lo, hi);
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) {
        const float v = img.data[i];
        out.data[i] = (v < lo) ? lo : ((v > hi) ? hi : v);
    }
    return out;
}

ImageF32 mathAbs(const ImageF32& img) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = std::abs(img.data[i]);
    return out;
}

ImageF32 mathGamma(const ImageF32& img, float gamma, float min_val, float max_val) {
    if (img.empty() || !validate_mathGamma(gamma)) return {};
    float lo = min_val;
    float hi = max_val;
    if (!std::isfinite(lo) || !std::isfinite(hi)) {
        float scan_lo = std::numeric_limits<float>::infinity();
        float scan_hi = -std::numeric_limits<float>::infinity();
        for (float v : img.data) {
            if (std::isfinite(v)) {
                if (v < scan_lo) scan_lo = v;
                if (v > scan_hi) scan_hi = v;
            }
        }
        if (!std::isfinite(lo)) lo = std::isfinite(scan_lo) ? scan_lo : 0.0f;
        if (!std::isfinite(hi)) hi = std::isfinite(scan_hi) ? scan_hi : lo;
    }
    if (hi <= lo) {
        return img;
    }
    const float span = hi - lo;
    const float inv_span = 1.0f / span;
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) {
        float t = (img.data[i] - lo) * inv_span;
        if (t < 0.0f) t = 0.0f;
        else if (t > 1.0f) t = 1.0f;
        out.data[i] = lo + std::pow(t, gamma) * span;
    }
    return out;
}

ImageF32 mathAdjust(const ImageF32& img,
                    float old_min,
                    float old_max,
                    float new_min,
                    float new_max,
                    float gamma,
                    bool clip) {
    if (img.empty() || !validate_mathAdjust(gamma)) return {};
    float lo = old_min;
    float hi = old_max;
    if (!std::isfinite(lo) || !std::isfinite(hi)) {
        float scan_lo = std::numeric_limits<float>::infinity();
        float scan_hi = -std::numeric_limits<float>::infinity();
        for (float v : img.data) {
            if (std::isfinite(v)) {
                if (v < scan_lo) scan_lo = v;
                if (v > scan_hi) scan_hi = v;
            }
        }
        if (!std::isfinite(lo)) lo = std::isfinite(scan_lo) ? scan_lo : 0.0f;
        if (!std::isfinite(hi)) hi = std::isfinite(scan_hi) ? scan_hi : lo;
    }
    const double old_span = static_cast<double>(hi) - static_cast<double>(lo);
    const double new_span = static_cast<double>(new_max) - static_cast<double>(new_min);
    if (std::abs(old_span) <= 1e-12) {
        return ImageF32(img.width, img.height, new_min);
    }
    const double ratio = new_span / old_span;
    const double offset = static_cast<double>(new_min) - ratio * static_cast<double>(lo);
    const bool do_gamma = std::isfinite(gamma) && std::abs(gamma - 1.0f) > 1e-7f && std::abs(new_span) > 1e-12;
    const float clip_lo = std::min(new_min, new_max);
    const float clip_hi = std::max(new_min, new_max);

    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) {
        double y = static_cast<double>(img.data[i]) * ratio + offset;
        if (do_gamma) {
            double t = (y - static_cast<double>(new_min)) / new_span;
            if (t < 0.0) t = 0.0;
            else if (t > 1.0) t = 1.0;
            y = static_cast<double>(new_min) + std::pow(t, static_cast<double>(gamma)) * new_span;
        }
        float yf = static_cast<float>(y);
        if (clip) {
            if (yf < clip_lo) yf = clip_lo;
            else if (yf > clip_hi) yf = clip_hi;
        }
        out.data[i] = yf;
    }
    return out;
}

ImageF32 mathExp(const ImageF32& img) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = std::exp(img.data[i]);
    return out;
}

ImageF32 mathLog(const ImageF32& img, float eps) {
    if (img.empty() || !validate_mathLog(eps)) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    if (eps > 0.0f) {
        for (size_t i = 0; i < out.size(); ++i) {
            const float v = img.data[i] > eps ? img.data[i] : eps;
            out.data[i] = std::log(v);
        }
    } else {
        for (size_t i = 0; i < out.size(); ++i) {
            out.data[i] = (img.data[i] > 0.0f) ? std::log(img.data[i]) : -std::numeric_limits<float>::infinity();
        }
    }
    return out;
}

ImageF32 mathSquare(const ImageF32& img) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) {
        const float v = img.data[i];
        out.data[i] = v * v;
    }
    return out;
}

ImageF32 mathSqrt(const ImageF32& img) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) {
        const float v = img.data[i];
        out.data[i] = (v > 0.0f) ? std::sqrt(v) : 0.0f;
    }
    return out;
}

ImageF32 mathReciprocal(const ImageF32& img, float div_zero) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) {
        const float v = img.data[i];
        out.data[i] = (v != 0.0f) ? (1.0f / v) : div_zero;
    }
    return out;
}

ImageF32 mathPow(const ImageF32& img, float exponent) {
    if (img.empty()) return {};
    ImageF32 out(img.width, img.height, 0.0f);
    for (size_t i = 0; i < out.size(); ++i) out.data[i] = std::pow(img.data[i], exponent);
    return out;
}

ImageF32 mathSetScalar(const ImageF32& img, float value, const MaskU8* mask, bool invert) {
    if (img.empty()) return {};
    if (!mask) {
        return ImageF32(img.width, img.height, value);
    }
    if (mask->width != img.width || mask->height != img.height) return {};
    ImageF32 out = img;
    for (size_t i = 0; i < out.size(); ++i) {
        const bool sel = invert ? (mask->data[i] == 0) : (mask->data[i] != 0);
        if (sel) out.data[i] = value;
    }
    return out;
}

ImageF32 mathSetImage(const ImageF32& img, const ImageF32& src, const MaskU8* mask, bool invert) {
    if (!sameDims(img, src)) return {};
    if (!mask) {
        return src;
    }
    if (mask->width != img.width || mask->height != img.height) return {};
    ImageF32 out = img;
    for (size_t i = 0; i < out.size(); ++i) {
        const bool sel = invert ? (mask->data[i] == 0) : (mask->data[i] != 0);
        if (sel) out.data[i] = src.data[i];
    }
    return out;
}

} // namespace tools
} // namespace fia
