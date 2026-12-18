#include "fia_convert.hpp"
#include "fia_tiff.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include "third_party/stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "third_party/stb_image_write.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace {

std::string lowerExt(const std::string& path) {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return "";
    std::string ext = path.substr(dot + 1);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext;
}

uint8_t clampByte(float v) {
    if (!std::isfinite(v) || v <= 0.0f) return 0;
    if (v >= 255.0f) return 255;
    return static_cast<uint8_t>(std::lround(v));
}

// High-contrast 24-color Glasbey-inspired palette for visual label PNG export
std::array<uint8_t, 3> labelColorRGB(int32_t id) {
    static const uint8_t pal[24][3] = {
        {230,  25,  75}, { 60, 180,  75}, {255, 225,  25}, {  0, 130, 200},
        {245, 130,  48}, {145,  30, 180}, { 70, 240, 240}, {240,  50, 230},
        {210, 245,  60}, {250, 190, 212}, {  0, 128, 128}, {220, 190, 255},
        {170, 110,  40}, {255, 250, 200}, {128,   0,   0}, {170, 255, 195},
        {128, 128,   0}, {255, 215, 180}, {  0,   0, 128}, {128, 128, 128},
        {255, 102, 102}, {102, 204, 255}, {255, 178, 102}, {178, 102, 255}
    };
    const int idx = (id > 0 ? (id - 1) : 0) % 24;
    return {pal[idx][0], pal[idx][1], pal[idx][2]};
}

// De-interleave raw 8-bit pixels straight into 1+ single-channel fia_image handles
Rcpp::List buildUnifiedImageFromU8Buf(const uint8_t* raw, int w, int h, int n_ch,
                                      const std::string& dtype,
                                      const std::string& file_path) {
    const size_t npix = static_cast<size_t>(w) * static_cast<size_t>(h);
    const bool as_u8 = (fia_r::norm_key(dtype) == "u8");

    std::vector<std::string> ch_names;
    if (n_ch == 1) ch_names = {"m"};
    else if (n_ch == 2) ch_names = {"m", "a"};
    else if (n_ch == 3) ch_names = {"r", "g", "b"};
    else ch_names = {"r", "g", "b", "a"};
    const int use_ch = static_cast<int>(ch_names.size());

    Rcpp::List out(use_ch);
    Rcpp::CharacterVector r_names(use_ch);

    for (int c = 0; c < use_ch; ++c) {
        r_names[c] = ch_names[static_cast<size_t>(c)];
        if (as_u8) {
            fia::ImageU8 ch(w, h, fia::PixelFormat::Gray8, 0);
            for (size_t i = 0; i < npix; ++i) {
                ch.data[i] = raw[i * static_cast<size_t>(n_ch) + static_cast<size_t>(c)];
            }
            out[c] = fia_r::wrap_raw_handle<fia::ImageU8>(std::move(ch), "fia_channel_u8");
        } else {
            fia::ImageF32 ch(w, h, 0.0f);
            for (size_t i = 0; i < npix; ++i) {
                ch.data[i] = static_cast<float>(raw[i * static_cast<size_t>(n_ch) + static_cast<size_t>(c)]);
            }
            out[c] = fia_r::wrap_raw_handle<fia::ImageF32>(std::move(ch), "fia_channel_f32");
        }
    }

    out.attr("names") = r_names;
    out.attr("class") = Rcpp::CharacterVector::create("fia_image");
    out.attr("meta") = fia_r::make_meta_list(w, h, as_u8 ? "u8" : "f32", file_path, 8);
    return out;
}

} // namespace

// ============================================================================
// Memory Management & Telemetry
// ============================================================================

//' Query Live C++ Heap Memory Usage and Handle Counts
//'
//' Returns exact tracked byte sizes and counts for all live C++-resident rfia handles,
//' the current auto-GC soft watermark (MB), and how many automatic GC cycles have run.
//' @return Named list with `live_handles`, `live_bytes`, `live_mb`, `watermark_mb`, `auto_gc_runs`, and `by_class`.
// [[Rcpp::export]]
Rcpp::List fia_mem_stats() {
    auto& mt = fia_r::MemTracker::instance();
    Rcpp::List by_class;
    {
        std::lock_guard<std::mutex> lk(mt.mu);
        for (const auto& kv : mt.count_by_class) {
            if (kv.second > 0) {
                by_class[kv.first] = Rcpp::List::create(
                    Rcpp::Named("count") = static_cast<double>(kv.second),
                    Rcpp::Named("bytes") = static_cast<double>(mt.bytes_by_class[kv.first]),
                    Rcpp::Named("mb") = static_cast<double>(mt.bytes_by_class[kv.first]) / (1024.0 * 1024.0)
                );
            }
        }
    }
    const double live_b = static_cast<double>(mt.live_bytes.load(std::memory_order_relaxed));
    const double wm_b = static_cast<double>(mt.watermark_bytes.load(std::memory_order_relaxed));
    return Rcpp::List::create(
        Rcpp::Named("live_handles") = static_cast<double>(mt.live_handles.load(std::memory_order_relaxed)),
        Rcpp::Named("live_bytes") = live_b,
        Rcpp::Named("live_mb") = live_b / (1024.0 * 1024.0),
        Rcpp::Named("watermark_mb") = wm_b / (1024.0 * 1024.0),
        Rcpp::Named("auto_gc_runs") = static_cast<double>(mt.auto_gc_count.load(std::memory_order_relaxed)),
        Rcpp::Named("by_class") = by_class
    );
}

//' Get or Set the Automatic C++ Heap GC Watermark (MB)
//'
//' When live C++ heap allocations exceed this soft limit, rfia automatically nudges R's `gc()`
//' before the next allocation so naive loops never leak RAM. Pass `mb = 0` to disable; omit
//' `mb` (or pass `< 0`) to query the current watermark.
//' @param mb Soft memory watermark in megabytes (default `-1` queries current value; initial default is 256 MB).
//' @return Current watermark in MB.
// [[Rcpp::export]]
double fia_mem_limit(double mb = -1.0) {
    auto& mt = fia_r::MemTracker::instance();
    if (mb >= 0.0) {
        const size_t bytes = static_cast<size_t>(mb * 1024.0 * 1024.0);
        mt.watermark_bytes.store(bytes, std::memory_order_relaxed);
        mt.next_gc_threshold.store(bytes, std::memory_order_relaxed);
    }
    return static_cast<double>(mt.watermark_bytes.load(std::memory_order_relaxed)) / (1024.0 * 1024.0);
}

// [[Rcpp::export]]
int rfia_cpp_release_handle(SEXP x) {
    if (Rf_isNull(x)) return 0;
    if (TYPEOF(x) == EXTPTRSXP) {
        return fia_r::release_single_handle(x) ? 1 : 0;
    }
    if (Rf_isNewList(x)) {
        Rcpp::List lst(x);
        int freed = 0;
        for (R_xlen_t i = 0; i < lst.size(); ++i) {
            freed += rfia_cpp_release_handle(lst[i]);
        }
        return freed;
    }
    return 0;
}

// ============================================================================
// Direct C++ Image Reading & Writing (PNG / JPEG / BMP + Baseline 32-bit TIFF)
// ============================================================================

//' Read an Image File Directly onto the C++ Heap (PNG, JPEG, BMP, or Baseline TIFF)
//'
//' Color PNG/JPEG files are de-interleaved directly during C++ decode into separate single-channel
//' handles (`r`, `g`, `b`, and optional `a`) inside a unified `fia_image` object with metadata in `fia_meta()`.
//' Uncompressed 32-bit float TIFFs load bit-exact as float32 `fia_image`; 32-bit int TIFFs load as `fia_labels`.
//' @param path File path to `.png`, `.jpg`, `.jpeg`, `.bmp`, `.tif`, or `.tiff`.
//' @param dtype Target channel storage for 8-bit files: `"f32"` (default) or `"u8"`.
//' @return A unified `fia_image` (or `fia_labels` for 32-bit integer TIFFs).
// [[Rcpp::export]]
SEXP fia_read_image(std::string path, std::string dtype = "f32") {
    const std::string ext = lowerExt(path);
    if (ext == "tif" || ext == "tiff") {
        auto tr = fia_r::readTiffBaseline(path);
        if (!tr.ok) Rcpp::stop("fia_read_image TIFF error: %s", tr.error.c_str());

        const int w = tr.width;
        const int h = tr.height;
        const size_t npix = static_cast<size_t>(w) * static_cast<size_t>(h);

        if (tr.bits_per_sample == 32 && tr.sample_format == 2 && tr.samples_per_pixel == 1) {
            // 32-bit signed integer TIFF -> LabelImageI32
            fia::LabelImageI32 lbl(w, h, 0);
            std::memcpy(lbl.data.data(), tr.raw_bytes.data(), npix * sizeof(int32_t));
            int32_t max_id = 0;
            for (int32_t v : lbl.data) if (v > max_id) max_id = v;
            lbl.num_labels = max_id;
            return fia_r::wrap_fia_labels(std::move(lbl), path);
        }

        if (tr.bits_per_sample == 32 && tr.sample_format == 3 && tr.samples_per_pixel == 1) {
            fia::ImageF32 img(w, h, 0.0f);
            std::memcpy(img.data.data(), tr.raw_bytes.data(), npix * sizeof(float));
            return fia_r::wrap_fia_image_f32(std::move(img), "m", path);
        }

        if (tr.bits_per_sample == 16 && tr.samples_per_pixel == 1) {
            fia::ImageF32 img(w, h, 0.0f);
            const uint16_t* src = reinterpret_cast<const uint16_t*>(tr.raw_bytes.data());
            for (size_t i = 0; i < npix; ++i) img.data[i] = static_cast<float>(src[i]);
            return fia_r::wrap_fia_image_f32(std::move(img), "m", path, 16);
        }

        if (tr.bits_per_sample == 8) {
            return buildUnifiedImageFromU8Buf(tr.raw_bytes.data(), w, h, tr.samples_per_pixel, dtype, path);
        }

        Rcpp::stop("Unsupported TIFF format (bps=%d, fmt=%d, spp=%d)",
                   tr.bits_per_sample, tr.sample_format, tr.samples_per_pixel);
    }

    int w = 0, h = 0, n_ch = 0;
    unsigned char* raw = stbi_load(path.c_str(), &w, &h, &n_ch, 0);
    if (!raw) {
        Rcpp::stop("fia_read_image failed to load '%s': %s", path.c_str(), stbi_failure_reason());
    }
    Rcpp::List out = buildUnifiedImageFromU8Buf(raw, w, h, n_ch, dtype, path);
    stbi_image_free(raw);
    return out;
}

//' Decode an Encoded Image Byte Vector (PNG/JPEG/BMP) Directly on the C++ Heap
//'
//' Useful for decoding in-memory snapshots (e.g., from `USBCamera`) without writing temporary files.
//' @param bytes Raw vector containing encoded PNG/JPEG/BMP bytes.
//' @param dtype Target channel storage: `"f32"` (default) or `"u8"`.
//' @return A unified `fia_image`.
// [[Rcpp::export]]
SEXP fia_read_image_memory(Rcpp::RawVector bytes, std::string dtype = "f32") {
    if (bytes.size() == 0) Rcpp::stop("Empty image byte buffer");
    int w = 0, h = 0, n_ch = 0;
    unsigned char* raw = stbi_load_from_memory(
        reinterpret_cast<const stbi_uc*>(bytes.begin()),
        static_cast<int>(bytes.size()), &w, &h, &n_ch, 0);
    if (!raw) {
        Rcpp::stop("fia_read_image_memory failed: %s", stbi_failure_reason());
    }
    Rcpp::List out = buildUnifiedImageFromU8Buf(raw, w, h, n_ch, dtype, "");
    stbi_image_free(raw);
    return out;
}

//' Read a Binary Mask Image File into a C++ `fia_mask`
//'
//' Any non-zero pixel becomes `1` (foreground); zero pixels become `0` (background).
//' @param path File path to a PNG/TIFF mask image.
//' @return A binary `fia_mask`.
// [[Rcpp::export]]
SEXP fia_read_mask(std::string path) {
    SEXP loaded = fia_read_image(path, "f32");
    if (Rf_inherits(loaded, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(loaded, "fia_labels");
        fia::MaskU8 m(lbl.width, lbl.height, 0);
        for (size_t i = 0; i < m.size(); ++i) m.data[i] = (lbl.data[i] > 0) ? 1 : 0;
        return fia_r::wrap_fia_mask(std::move(m), path);
    }
    // Use first channel
    Rcpp::List lst(loaded);
    auto b = fia_r::borrow_image_f32(lst[0], "fia_read_mask");
    const auto& img = b.ref();
    fia::MaskU8 m(img.width, img.height, 0);
    for (size_t i = 0; i < m.size(); ++i) m.data[i] = (img.data[i] > 0.0f) ? 1 : 0;
    return fia_r::wrap_fia_mask(std::move(m), path);
}

//' Read a Lossless 32-Bit Integer Label Image (`.tif`) into a C++ `fia_labels`
//' @param path File path to a `.tif` / `.tiff` label map.
//' @return An integer `fia_labels` object (`0 = background`, `1..N = ROI IDs`).
// [[Rcpp::export]]
SEXP fia_read_labels(std::string path) {
    const std::string ext = lowerExt(path);
    if (ext == "tif" || ext == "tiff") {
        SEXP loaded = fia_read_image(path, "f32");
        if (Rf_inherits(loaded, "fia_labels")) return loaded;
        // Convert integer-valued float/u8 TIFF cleanly
        Rcpp::List lst(loaded);
        auto b = fia_r::borrow_image_f32(lst[0], "fia_read_labels");
        const auto& img = b.ref();
        fia::LabelImageI32 lbl(img.width, img.height, 0);
        int32_t max_id = 0;
        for (size_t i = 0; i < img.size(); ++i) {
            const int32_t v = static_cast<int32_t>(std::lround(img.data[i]));
            lbl.data[i] = v > 0 ? v : 0;
            if (v > max_id) max_id = v;
        }
        lbl.num_labels = max_id;
        return fia_r::wrap_fia_labels(std::move(lbl), path);
    }
    Rcpp::stop("fia_read_labels expects a lossless 32-bit integer .tif/.tiff file");
}

//' Write a C++ `fia_image`, `fia_mask`, or `fia_labels` Directly to PNG or Lossless TIFF
//'
//' - `.png`: lossless 8-bit PNG (RGB/RGBA for multi-channel `fia_image`, 0/255 for `fia_mask`,
//'   Glasbey-colorized transparent-background RGBA for `fia_labels`).
//' - `.tif` / `.tiff`: fast zero-dependency uncompressed baseline TIFF preserving exact 32-bit
//'   IEEE floats (`fia_image`) and exact 32-bit integer ROI IDs (`fia_labels`), compatible with ImageJ/Fiji.
//' @param x A `fia_image`, `fia_mask`, or `fia_labels`.
//' @param path Destination path ending in `.png`, `.tif`, or `.tiff`.
//' @param auto_contrast If TRUE (default), auto-stretches float32 images outside (0..255) when writing 8-bit PNG.
//' @return The written file path.
// [[Rcpp::export]]
std::string fia_write_image(SEXP x, std::string path, bool auto_contrast = true) {
    const std::string ext = lowerExt(path);
    const bool is_tif = (ext == "tif" || ext == "tiff");
    std::string err;

    // 1. MaskU8
    if (Rf_inherits(x, "fia_mask")) {
        const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
        if (m.empty()) Rcpp::stop("Cannot write empty fia_mask");
        if (is_tif) {
            if (!fia_r::writeTiffMask(path, m, err)) Rcpp::stop("%s", err.c_str());
            return path;
        }
        std::vector<uint8_t> buf(m.size(), 0);
        for (size_t i = 0; i < m.size(); ++i) buf[i] = m.data[i] ? 255 : 0;
        if (!stbi_write_png(path.c_str(), m.width, m.height, 1, buf.data(), m.width)) {
            Rcpp::stop("Failed writing PNG mask to '%s'", path.c_str());
        }
        return path;
    }

    // 2. LabelImageI32
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        if (lbl.empty()) Rcpp::stop("Cannot write empty fia_labels");
        if (is_tif) {
            if (!fia_r::writeTiffI32(path, lbl, err)) Rcpp::stop("%s", err.c_str());
            return path;
        }
        // Colorized RGBA PNG with transparent background (label == 0 -> alpha = 0)
        std::vector<uint8_t> rgba(lbl.size() * 4, 0);
        for (size_t i = 0; i < lbl.size(); ++i) {
            const int32_t id = lbl.data[i];
            if (id > 0) {
                const auto c = labelColorRGB(id);
                rgba[i * 4 + 0] = c[0];
                rgba[i * 4 + 1] = c[1];
                rgba[i * 4 + 2] = c[2];
                rgba[i * 4 + 3] = 255;
            }
        }
        if (!stbi_write_png(path.c_str(), lbl.width, lbl.height, 4, rgba.data(), lbl.width * 4)) {
            Rcpp::stop("Failed writing PNG label preview to '%s'", path.c_str());
        }
        return path;
    }

    // 3. Unified fia_image (1-channel mono OR 3/4-channel color)
    if (Rf_inherits(x, "fia_image") && Rf_isNewList(x)) {
        Rcpp::List lst(x);
        const R_xlen_t nc = lst.size();
        if (nc == 0) Rcpp::stop("Cannot write empty fia_image");

        if (nc == 1) {
            auto b = fia_r::borrow_image_f32(lst[0], "fia_write_image");
            const auto& img = b.ref();
            if (is_tif) {
                if (Rf_inherits(lst[0], "fia_channel_u8")) {
                    const auto& u8 = fia_r::deref_raw_handle<fia::ImageU8>(lst[0], "fia_channel_u8");
                    if (!fia_r::writeTiffU8(path, u8, err)) Rcpp::stop("%s", err.c_str());
                    return path;
                }
                if (!fia_r::writeTiffF32(path, img, err)) Rcpp::stop("%s", err.c_str());
                return path;
            }
            // Write lossless 8-bit grayscale PNG
            std::vector<uint8_t> buf(img.size(), 0);
            float lo = 0.0f, hi = 255.0f;
            if (auto_contrast && !Rf_inherits(lst[0], "fia_channel_u8") && !img.empty()) {
                lo = img.data[0];
                hi = img.data[0];
                for (float v : img.data) {
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
                // If already naturally in [0, 255] with range > 2, keep 0..255 faithfully unless dim/bright
                if (lo >= 0.0f && hi <= 255.0f && (hi - lo) > 20.0f && hi > 1.5f) {
                    lo = 0.0f;
                    hi = 255.0f;
                }
            }
            const float span = (hi > lo + 1e-9f) ? (hi - lo) : 1.0f;
            for (size_t i = 0; i < img.size(); ++i) {
                buf[i] = clampByte((img.data[i] - lo) * 255.0f / span);
            }
            if (!stbi_write_png(path.c_str(), img.width, img.height, 1, buf.data(), img.width)) {
                Rcpp::stop("Failed writing PNG image to '%s'", path.c_str());
            }
            return path;
        }

        // Multi-channel color image (3 or 4 channels -> RGB/RGBA PNG or TIFF)
        const int out_c = (nc >= 4) ? 4 : 3;
        std::vector<fia_r::ImageF32Borrow> chs;
        chs.reserve(static_cast<size_t>(out_c));
        for (int c = 0; c < out_c; ++c) {
            chs.push_back(fia_r::borrow_image_f32(lst[c], "fia_write_image"));
        }
        const int w = chs[0].ref().width;
        const int h = chs[0].ref().height;
        for (int c = 1; c < out_c; ++c) {
            if (chs[c].ref().width != w || chs[c].ref().height != h) {
                Rcpp::stop("Channel dimensions mismatch in fia_write_image");
            }
        }
        // Check if values are normalized [0..1] vs [0..255]
        float max_v = 0.0f;
        for (int c = 0; c < out_c; ++c) {
            for (float v : chs[c].ref().data) if (v > max_v) max_v = v;
        }
        const float scale = (max_v > 0.0f && max_v <= 1.001f) ? 255.0f : 1.0f;

        const size_t npix = static_cast<size_t>(w) * static_cast<size_t>(h);
        fia::ImageU8 packed(w, h, out_c == 4 ? fia::PixelFormat::RGBA8 : fia::PixelFormat::RGB8, 255);
        for (size_t i = 0; i < npix; ++i) {
            for (int c = 0; c < out_c; ++c) {
                packed.data[i * static_cast<size_t>(out_c) + static_cast<size_t>(c)] =
                    clampByte(chs[c].ref().data[i] * scale);
            }
        }
        if (is_tif) {
            if (!fia_r::writeTiffU8(path, packed, err)) Rcpp::stop("%s", err.c_str());
            return path;
        }
        if (!stbi_write_png(path.c_str(), w, h, out_c, packed.data.data(), w * out_c)) {
            Rcpp::stop("Failed writing color PNG to '%s'", path.c_str());
        }
        return path;
    }

    Rcpp::stop("fia_write_image expects a fia_image, fia_mask, or fia_labels object");
}

// ============================================================================
// R Matrix / Array / Raw Interop (Exact (0,0) Upper-Left (x,y) Orientation!)
// ============================================================================

// Standard R matrix: mat[row = y+1, col = x+1] (nrow = height, ncol = width)
//' Create a 1-Channel `fia_image` from an R Numeric Matrix (`mat[row = y+1, col = x+1]`)
//' @param mat Numeric matrix with `nrow = height`, `ncol = width`.
//' @param channel Channel name (default `"m"`).
//' @return A 1-channel `fia_image`.
// [[Rcpp::export]]
SEXP fia_image_from_matrix(Rcpp::NumericMatrix mat, std::string channel = "m") {
    const int h = mat.nrow();
    const int w = mat.ncol();
    fia::ImageF32 img(w, h, 0.0f);
    for (int y = 0; y < h; ++y) {
        float* row = img.row(y);
        for (int x = 0; x < w; ++x) {
            row[x] = static_cast<float>(mat(y, x));
        }
    }
    return fia_r::wrap_fia_image_f32(std::move(img), channel);
}

//' Materialize a 1-Channel `fia_image`, `fia_mask`, or `fia_labels` into an R Numeric Matrix
//'
//' Returns a matrix with `nrow = height`, `ncol = width`, where `mat[y + 1, x + 1]` equals pixel `(x, y)`.
//' @param x A 1-channel `fia_image`, `fia_mask`, or `fia_labels`.
//' @return Numeric matrix (`height x width`).
// [[Rcpp::export]]
Rcpp::NumericMatrix fia_image_to_matrix(SEXP x) {
    if (Rf_inherits(x, "fia_mask")) {
        const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
        Rcpp::NumericMatrix out(m.height, m.width);
        for (int y = 0; y < m.height; ++y) {
            const uint8_t* row = m.row(y);
            for (int x = 0; x < m.width; ++x) out(y, x) = static_cast<double>(row[x]);
        }
        return out;
    }
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        Rcpp::NumericMatrix out(lbl.height, lbl.width);
        for (int y = 0; y < lbl.height; ++y) {
            const int32_t* row = lbl.row(y);
            for (int x = 0; x < lbl.width; ++x) out(y, x) = static_cast<double>(row[x]);
        }
        return out;
    }
    auto b = fia_r::borrow_image_f32(x, "fia_image_to_matrix");
    const auto& img = b.ref();
    Rcpp::NumericMatrix out(img.height, img.width);
    for (int y = 0; y < img.height; ++y) {
        const float* row = img.row(y);
        for (int x = 0; x < img.width; ++x) out(y, x) = static_cast<double>(row[x]);
    }
    return out;
}

//' Create a Binary `fia_mask` from an R Numeric/Logical Matrix
//' @param mat Matrix (`nrow = height`, `ncol = width`); values > 0 become 1.
//' @return A `fia_mask`.
// [[Rcpp::export]]
SEXP fia_mask_from_matrix(Rcpp::NumericMatrix mat) {
    const int h = mat.nrow();
    const int w = mat.ncol();
    fia::MaskU8 m(w, h, 0);
    for (int y = 0; y < h; ++y) {
        uint8_t* row = m.row(y);
        for (int x = 0; x < w; ++x) row[x] = (mat(y, x) > 0.0) ? 1 : 0;
    }
    return fia_r::wrap_fia_mask(std::move(m));
}

//' Create an Integer `fia_labels` Label Map from an R Integer Matrix
//' @param mat Integer matrix (`nrow = height`, `ncol = width`; `0 = background`, `1..N = ROI IDs`).
//' @return A `fia_labels`.
// [[Rcpp::export]]
SEXP fia_mask_labels_from_matrix(Rcpp::IntegerMatrix mat) {
    const int h = mat.nrow();
    const int w = mat.ncol();
    fia::LabelImageI32 lbl(w, h, 0);
    int32_t max_id = 0;
    for (int y = 0; y < h; ++y) {
        int32_t* row = lbl.row(y);
        for (int x = 0; x < w; ++x) {
            const int32_t v = mat(y, x);
            row[x] = v > 0 ? v : 0;
            if (v > max_id) max_id = v;
        }
    }
    lbl.num_labels = max_id;
    return fia_r::wrap_fia_labels(std::move(lbl));
}

// Raw RGBA8 byte vector (e.g., from USBCamera or canvas) -> unified fia_image [r, g, b, a]
//' Create a 4-Channel `fia_image` (`r, g, b, a`) from a Packed Raw RGBA8 Byte Vector
//' @param raw_rgba Raw vector of length `width * height * 4`.
//' @param width Image width in pixels.
//' @param height Image height in pixels.
//' @param dtype Target storage: `"f32"` (default) or `"u8"`.
//' @return A 4-channel `fia_image`.
// [[Rcpp::export]]
SEXP fia_image_from_raw_rgba(Rcpp::RawVector raw_rgba, int width, int height, std::string dtype = "f32") {
    const size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    if (static_cast<size_t>(raw_rgba.size()) < expected) {
        Rcpp::stop("raw_rgba buffer too small: got %zu, expected %zu",
                   static_cast<size_t>(raw_rgba.size()), expected);
    }
    return buildUnifiedImageFromU8Buf(reinterpret_cast<const uint8_t*>(raw_rgba.begin()),
                                      width, height, 4, dtype, "");
}

// Fast C++ extraction of raw bytes for the HTML5 Canvas interactive viewer (zero R loop overhead!)
// [[Rcpp::export]]
Rcpp::List rfia_cpp_pack_for_viewer(SEXP x, int max_dim = 1024) {
    auto downsampleF32IfNeeded = [&](const fia::ImageF32& src, float& scale) -> fia::ImageF32 {
        scale = 1.0f;
        if (max_dim > 0 && std::max(src.width, src.height) > max_dim) {
            return fia::tools::downsampleToMaxDim(src, max_dim, scale);
        }
        return src;
    };

    if (Rf_inherits(x, "fia_mask")) {
        const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
        int w = m.width, h = m.height;
        int stride = 1;
        if (max_dim > 0 && std::max(w, h) > max_dim) {
            stride = static_cast<int>(std::ceil(static_cast<double>(std::max(w, h)) / max_dim));
        }
        const int dw = std::max(1, (w + stride - 1) / stride);
        const int dh = std::max(1, (h + stride - 1) / stride);
        Rcpp::RawVector buf(static_cast<R_xlen_t>(dw) * dh);
        for (int y = 0; y < dh; ++y) {
            const int sy = std::min(h - 1, y * stride);
            for (int x_i = 0; x_i < dw; ++x_i) {
                const int sx = std::min(w - 1, x_i * stride);
                buf[static_cast<R_xlen_t>(y) * dw + x_i] = m.at(sx, sy) ? 1 : 0;
            }
        }
        return Rcpp::List::create(
            Rcpp::Named("kind") = "mask",
            Rcpp::Named("width") = dw,
            Rcpp::Named("height") = dh,
            Rcpp::Named("orig_width") = w,
            Rcpp::Named("orig_height") = h,
            Rcpp::Named("bytes") = buf
        );
    }

    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        int w = lbl.width, h = lbl.height;
        int stride = 1;
        if (max_dim > 0 && std::max(w, h) > max_dim) {
            stride = static_cast<int>(std::ceil(static_cast<double>(std::max(w, h)) / max_dim));
        }
        const int dw = std::max(1, (w + stride - 1) / stride);
        const int dh = std::max(1, (h + stride - 1) / stride);
        Rcpp::RawVector buf(static_cast<R_xlen_t>(dw) * dh * 4);
        int32_t* dst = reinterpret_cast<int32_t*>(buf.begin());
        for (int y = 0; y < dh; ++y) {
            const int sy = std::min(h - 1, y * stride);
            for (int x_i = 0; x_i < dw; ++x_i) {
                const int sx = std::min(w - 1, x_i * stride);
                dst[static_cast<size_t>(y) * dw + x_i] = lbl.at(sx, sy);
            }
        }
        return Rcpp::List::create(
            Rcpp::Named("kind") = "labels",
            Rcpp::Named("width") = dw,
            Rcpp::Named("height") = dh,
            Rcpp::Named("orig_width") = w,
            Rcpp::Named("orig_height") = h,
            Rcpp::Named("num_labels") = lbl.num_labels,
            Rcpp::Named("bytes") = buf
        );
    }

    if (Rf_inherits(x, "fia_image") && Rf_isNewList(x)) {
        Rcpp::List lst(x);
        if (lst.size() == 0) Rcpp::stop("Empty fia_image");
        if (lst.size() < 3) {
            auto b = fia_r::borrow_image_f32(lst[0], "rfia_cpp_pack_for_viewer");
            float scale = 1.0f;
            fia::ImageF32 ds = downsampleF32IfNeeded(b.ref(), scale);
            float vmin = 0.0f, vmax = 1.0f;
            if (!ds.empty()) {
                vmin = ds.data[0];
                vmax = ds.data[0];
                for (float v : ds.data) {
                    if (std::isfinite(v)) {
                        if (v < vmin) vmin = v;
                        if (v > vmax) vmax = v;
                    }
                }
            }
            Rcpp::RawVector buf(static_cast<R_xlen_t>(ds.data.size() * sizeof(float)));
            if (!ds.empty()) {
                std::memcpy(buf.begin(), ds.data.data(), ds.data.size() * sizeof(float));
            }
            return Rcpp::List::create(
                Rcpp::Named("kind") = "f32",
                Rcpp::Named("width") = ds.width,
                Rcpp::Named("height") = ds.height,
                Rcpp::Named("orig_width") = b.ref().width,
                Rcpp::Named("orig_height") = b.ref().height,
                Rcpp::Named("min") = vmin,
                Rcpp::Named("max") = vmax,
                Rcpp::Named("bytes") = buf
            );
        }

        // Color RGB composite (first 3 channels)
        auto br = fia_r::borrow_image_f32(lst[0], "rfia_cpp_pack_for_viewer");
        auto bg = fia_r::borrow_image_f32(lst[1], "rfia_cpp_pack_for_viewer");
        auto bb = fia_r::borrow_image_f32(lst[2], "rfia_cpp_pack_for_viewer");
        float sc = 1.0f;
        fia::ImageF32 r = downsampleF32IfNeeded(br.ref(), sc);
        fia::ImageF32 g = downsampleF32IfNeeded(bg.ref(), sc);
        fia::ImageF32 b = downsampleF32IfNeeded(bb.ref(), sc);
        const size_t n = r.size();
        float vmax = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            vmax = std::max(vmax, std::max(r.data[i], std::max(g.data[i], b.data[i])));
        }
        const float mul = (vmax > 0.0f && vmax <= 1.001f) ? 255.0f : 1.0f;
        Rcpp::RawVector buf(static_cast<R_xlen_t>(n * 3));
        uint8_t* dst = reinterpret_cast<uint8_t*>(buf.begin());
        for (size_t i = 0; i < n; ++i) {
            dst[i * 3 + 0] = clampByte(r.data[i] * mul);
            dst[i * 3 + 1] = clampByte(g.data[i] * mul);
            dst[i * 3 + 2] = clampByte(b.data[i] * mul);
        }
        return Rcpp::List::create(
            Rcpp::Named("kind") = "rgb8",
            Rcpp::Named("width") = r.width,
            Rcpp::Named("height") = r.height,
            Rcpp::Named("orig_width") = br.ref().width,
            Rcpp::Named("orig_height") = br.ref().height,
            Rcpp::Named("bytes") = buf
        );
    }

    Rcpp::stop("rfia_cpp_pack_for_viewer expects a fia_image, fia_mask, or fia_labels");
}
