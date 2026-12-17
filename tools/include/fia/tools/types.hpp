#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace fia {

enum class PixelFormat : uint8_t {
    Gray8 = 0,
    RGB8 = 1,
    RGBA8 = 2,
    BGRA8 = 3,
    GrayF32 = 4
};

inline int bytesPerPixel(PixelFormat fmt) {
    switch (fmt) {
        case PixelFormat::Gray8:   return 1;
        case PixelFormat::RGB8:    return 3;
        case PixelFormat::RGBA8:   return 4;
        case PixelFormat::BGRA8:   return 4;
        case PixelFormat::GrayF32: return 4;
    }
    return 0;
}

struct Point2f {
    float x = 0.0f;
    float y = 0.0f;
};

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool empty() const { return width <= 0 || height <= 0; }
};

struct Pose2D {
    bool valid = false;
    float cx = 0.0f;         // Anchor center X in oriented frame pixels
    float cy = 0.0f;         // Anchor center Y in oriented frame pixels
    float angle_deg = 0.0f;  // Primary axis angle in degrees (0 = horizontal L->R, CCW/image-aware per convention)
    float px_per_mm = 0.0f;  // Estimated or configured spatial scale
};

// Non-owning view over an external pixel buffer (e.g., WASM RGBA heap or sub-ROI).
struct ImageView {
    const uint8_t* data = nullptr;
    int width = 0;
    int height = 0;
    int stride_bytes = 0;
    PixelFormat format = PixelFormat::RGBA8;

    bool empty() const { return data == nullptr || width <= 0 || height <= 0; }

    int effectiveStride() const {
        return stride_bytes > 0 ? stride_bytes : width * bytesPerPixel(format);
    }

    // Zero-copy sub-ROI view clamped to image bounds.
    ImageView subview(Rect roi) const {
        if (empty() || roi.empty()) return {};
        int x0 = roi.x < 0 ? 0 : roi.x;
        int y0 = roi.y < 0 ? 0 : roi.y;
        int x1 = (roi.x + roi.width) > width ? width : (roi.x + roi.width);
        int y1 = (roi.y + roi.height) > height ? height : (roi.y + roi.height);
        if (x1 <= x0 || y1 <= y0) return {};
        int stride = effectiveStride();
        ImageView out;
        out.data = data + static_cast<size_t>(y0) * stride + static_cast<size_t>(x0) * bytesPerPixel(format);
        out.width = x1 - x0;
        out.height = y1 - y0;
        out.stride_bytes = stride;
        out.format = format;
        return out;
    }
};

// Owning contiguous single-channel float32 image (row-major).
struct ImageF32 {
    int width = 0;
    int height = 0;
    std::vector<float> data;

    ImageF32() = default;
    ImageF32(int w, int h, float init_val = 0.0f)
        : width(w > 0 ? w : 0),
          height(h > 0 ? h : 0),
          data(static_cast<size_t>(width) * static_cast<size_t>(height), init_val) {}

    bool empty() const { return width <= 0 || height <= 0 || data.empty(); }
    size_t size() const { return data.size(); }

    float* row(int y) { return data.data() + static_cast<size_t>(y) * width; }
    const float* row(int y) const { return data.data() + static_cast<size_t>(y) * width; }

    float& at(int x, int y) { return data[static_cast<size_t>(y) * width + x]; }
    float at(int x, int y) const { return data[static_cast<size_t>(y) * width + x]; }

    ImageView view() const {
        ImageView v;
        v.data = reinterpret_cast<const uint8_t*>(data.data());
        v.width = width;
        v.height = height;
        v.stride_bytes = width * static_cast<int>(sizeof(float));
        v.format = PixelFormat::GrayF32;
        return v;
    }
};

// Owning contiguous uint8 image (1, 3, or 4 channels, row-major).
struct ImageU8 {
    int width = 0;
    int height = 0;
    PixelFormat format = PixelFormat::RGBA8;
    std::vector<uint8_t> data;

    ImageU8() = default;
    ImageU8(int w, int h, PixelFormat fmt = PixelFormat::RGBA8, uint8_t init_val = 0)
        : width(w > 0 ? w : 0),
          height(h > 0 ? h : 0),
          format(fmt),
          data(static_cast<size_t>(width) * static_cast<size_t>(height) * bytesPerPixel(fmt), init_val) {}

    bool empty() const { return width <= 0 || height <= 0 || data.empty(); }
    int channels() const { return bytesPerPixel(format); }
    uint8_t* row(int y) { return data.data() + static_cast<size_t>(y) * width * channels(); }
    const uint8_t* row(int y) const { return data.data() + static_cast<size_t>(y) * width * channels(); }

    ImageView view() const {
        ImageView v;
        v.data = data.data();
        v.width = width;
        v.height = height;
        v.stride_bytes = width * channels();
        v.format = format;
        return v;
    }
};

// Owning contiguous binary mask (0 = background, 1 = foreground; row-major, upper-left origin (0,0)).
struct MaskU8 {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> data;

    MaskU8() = default;
    MaskU8(int w, int h, uint8_t init_val = 0)
        : width(w > 0 ? w : 0),
          height(h > 0 ? h : 0),
          data(static_cast<size_t>(width) * static_cast<size_t>(height), init_val ? 1 : 0) {}

    bool empty() const { return width <= 0 || height <= 0 || data.empty(); }
    size_t size() const { return data.size(); }

    uint8_t* row(int y) { return data.data() + static_cast<size_t>(y) * width; }
    const uint8_t* row(int y) const { return data.data() + static_cast<size_t>(y) * width; }

    uint8_t& at(int x, int y) { return data[static_cast<size_t>(y) * width + x]; }
    uint8_t at(int x, int y) const { return data[static_cast<size_t>(y) * width + x]; }
};

// Owning contiguous 32-bit integer Label Image / Label Map (0 = background, 1..N = ROI IDs; row-major).
struct LabelImageI32 {
    int width = 0;
    int height = 0;
    int num_labels = 0;
    std::vector<int32_t> data;

    LabelImageI32() = default;
    LabelImageI32(int w, int h, int32_t init_val = 0)
        : width(w > 0 ? w : 0),
          height(h > 0 ? h : 0),
          num_labels(0),
          data(static_cast<size_t>(width) * static_cast<size_t>(height), init_val) {}

    bool empty() const { return width <= 0 || height <= 0 || data.empty(); }
    size_t size() const { return data.size(); }

    int32_t* row(int y) { return data.data() + static_cast<size_t>(y) * width; }
    const int32_t* row(int y) const { return data.data() + static_cast<size_t>(y) * width; }

    int32_t& at(int x, int y) { return data[static_cast<size_t>(y) * width + x]; }
    int32_t at(int x, int y) const { return data[static_cast<size_t>(y) * width + x]; }
};

// Zero-overhead marker tag for column-oriented (Struct-of-Arrays) tables.
// Every std::vector<T> member represents a parallel column of identical length N,
// and any scalar members represent table-level metadata (attached to fia_meta(dt) in R).
// Mirrors R's data.table 1:1 while preserving zero-copy std::vector<T>& chaining in C++.
struct ColumnarTable {};

} // namespace fia
