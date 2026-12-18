#pragma once

#include <Rcpp.h>

#include "fia/computers/lfa_computer.hpp"
#include "fia/tools/color_calib.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/geometry.hpp"
#include "fia/tools/types.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>

namespace fia_r {

// ============================================================================
// Live C++ Heap Byte Accounting + Adaptive Auto-GC Watermark + Deterministic Free
// ============================================================================

struct MemTracker {
    std::atomic<size_t> live_bytes{0};
    std::atomic<size_t> live_handles{0};
    std::atomic<size_t> watermark_bytes{256ull * 1024ull * 1024ull}; // 256 MB default
    std::atomic<size_t> next_gc_threshold{256ull * 1024ull * 1024ull};
    std::atomic<size_t> auto_gc_count{0};
    std::atomic<bool> in_gc_check{false};

    std::mutex mu;
    std::map<std::string, size_t> count_by_class;
    std::map<std::string, size_t> bytes_by_class;

    static MemTracker& instance() {
        static MemTracker t;
        return t;
    }

    void add(const char* cls, size_t bytes) {
        live_bytes.fetch_add(bytes, std::memory_order_relaxed);
        live_handles.fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lk(mu);
        count_by_class[cls] += 1;
        bytes_by_class[cls] += bytes;
    }

    void remove(const char* cls, size_t bytes) {
        size_t cur = live_bytes.load(std::memory_order_relaxed);
        while (cur >= bytes && !live_bytes.compare_exchange_weak(cur, cur - bytes)) {}
        if (cur < bytes) live_bytes.store(0, std::memory_order_relaxed);

        size_t hc = live_handles.load(std::memory_order_relaxed);
        while (hc > 0 && !live_handles.compare_exchange_weak(hc, hc - 1)) {}

        std::lock_guard<std::mutex> lk(mu);
        auto itc = count_by_class.find(cls);
        if (itc != count_by_class.end() && itc->second > 0) itc->second -= 1;
        auto itb = bytes_by_class.find(cls);
        if (itb != bytes_by_class.end()) {
            itb->second = (itb->second >= bytes) ? (itb->second - bytes) : 0;
        }
    }

    // Called BEFORE allocating/wrapping a new handle on the R main thread.
    void maybeTriggerGC(size_t incoming_bytes) {
        const size_t wm = watermark_bytes.load(std::memory_order_relaxed);
        if (wm == 0) return; // disabled
        const size_t live = live_bytes.load(std::memory_order_relaxed);
        const size_t thr = next_gc_threshold.load(std::memory_order_relaxed);
        if (live + incoming_bytes <= thr) return;

        bool expected = false;
        if (!in_gc_check.compare_exchange_strong(expected, true)) return;
        try {
            Rcpp::Function gc_fn("gc");
            gc_fn(Rcpp::Named("verbose") = false);
            auto_gc_count.fetch_add(1, std::memory_order_relaxed);
            const size_t after = live_bytes.load(std::memory_order_relaxed);
            // Dynamic hysteresis prevents GC thrashing if caller legitimately holds > watermark RAM
            const size_t next = std::max(wm, after + wm / 2);
            next_gc_threshold.store(next, std::memory_order_relaxed);
        } catch (...) {
            // Never propagate GC helper error
        }
        in_gc_check.store(false, std::memory_order_relaxed);
    }
};

// Base virtual box so deterministic fia_release() can destroy ANY handle type safely!
struct TrackedBoxBase {
    const char* r_class = "fia_handle";
    size_t tracked_bytes = 0;

    TrackedBoxBase(const char* cls, size_t bytes) : r_class(cls), tracked_bytes(bytes) {
        MemTracker::instance().add(r_class, tracked_bytes);
    }

    virtual ~TrackedBoxBase() {
        MemTracker::instance().remove(r_class, tracked_bytes);
    }
};

template <typename T>
struct TrackedBox : TrackedBoxBase {
    T value;

    TrackedBox(T&& v, const char* cls, size_t bytes)
        : TrackedBoxBase(cls, bytes), value(std::move(v)) {}
};

// Exact byte-size estimators for every C++-resident fia handle type
inline size_t estimateBytes(const fia::ImageU8& x) {
    return sizeof(fia::ImageU8) + x.data.capacity();
}
inline size_t estimateBytes(const fia::ImageF32& x) {
    return sizeof(fia::ImageF32) + x.data.capacity() * sizeof(float);
}
inline size_t estimateBytes(const fia::MaskU8& x) {
    return sizeof(fia::MaskU8) + x.data.capacity();
}
inline size_t estimateBytes(const fia::LabelImageI32& x) {
    return sizeof(fia::LabelImageI32) + x.data.capacity() * sizeof(int32_t);
}
inline size_t estimateBytes(const fia::tools::GradientField2D& x) {
    return sizeof(fia::tools::GradientField2D) +
           estimateBytes(x.gx) + estimateBytes(x.gy) + estimateBytes(x.smooth);
}
inline size_t estimateBytes(const fia::tools::IntegralImage& x) {
    return sizeof(fia::tools::IntegralImage) +
           static_cast<size_t>(x.width() + 1) * static_cast<size_t>(x.height() + 1) * sizeof(double);
}
inline size_t estimateBytes(const fia::tools::Homography3x3&) {
    return sizeof(fia::tools::Homography3x3);
}
inline size_t estimateBytes(const fia::tools::SmartFiducialModel&) {
    return sizeof(fia::tools::SmartFiducialModel) + 2048;
}
inline size_t estimateBytes(const fia::computers::LfaComputer&) {
    return sizeof(fia::computers::LfaComputer) + 65536;
}

inline void trackedFinalizer(SEXP ext) {
    auto* box = static_cast<TrackedBoxBase*>(R_ExternalPtrAddr(ext));
    if (box != nullptr) {
        delete box;
        R_ClearExternalPtr(ext);
    }
}

template <typename T>
inline SEXP wrap_raw_handle(T&& obj, const char* r_class) {
    const size_t bytes = estimateBytes(obj);
    MemTracker::instance().maybeTriggerGC(bytes);
    auto* box = new TrackedBox<T>(std::move(obj), r_class, bytes);
    SEXP ext = PROTECT(R_MakeExternalPtr(static_cast<TrackedBoxBase*>(box), Rf_install(r_class), R_NilValue));
    R_RegisterCFinalizerEx(ext, trackedFinalizer, TRUE);
    Rcpp::RObject robj(ext);
    robj.attr("class") = Rcpp::CharacterVector::create(r_class, "fia_handle");
    UNPROTECT(1);
    return robj;
}

template <typename T>
inline T& deref_raw_handle_mut(SEXP x, const char* expected_class) {
    if (TYPEOF(x) != EXTPTRSXP || !Rf_inherits(x, expected_class)) {
        Rcpp::stop("Expected a '%s' C++ handle", expected_class);
    }
    auto* base = static_cast<TrackedBoxBase*>(R_ExternalPtrAddr(x));
    if (!base) {
        Rcpp::stop("Null or released '%s' handle (already freed via fia_release() or loaded from RDS)",
                   expected_class);
    }
    return static_cast<TrackedBox<T>*>(base)->value;
}

template <typename T>
inline const T& deref_raw_handle(SEXP x, const char* expected_class) {
    return deref_raw_handle_mut<T>(x, expected_class);
}

inline bool is_live_handle(SEXP x) {
    return TYPEOF(x) == EXTPTRSXP && Rf_inherits(x, "fia_handle") && R_ExternalPtrAddr(x) != nullptr;
}

inline bool release_single_handle(SEXP x) {
    if (TYPEOF(x) != EXTPTRSXP || !Rf_inherits(x, "fia_handle")) return false;
    auto* base = static_cast<TrackedBoxBase*>(R_ExternalPtrAddr(x));
    if (!base) return false;
    delete base;
    R_ClearExternalPtr(x);
    return true;
}

// ============================================================================
// Unified `fia_image` Currency Helpers (1+ Single-Channel XPtrs + attr("meta"))
// ============================================================================

inline Rcpp::List make_meta_list(int width, int height, const std::string& dtype,
                                 const std::string& file_path = "",
                                 int bit_depth = 0) {
    if (bit_depth > 0) {
        return Rcpp::List::create(
            Rcpp::Named("width") = width,
            Rcpp::Named("height") = height,
            Rcpp::Named("dtype") = dtype,
            Rcpp::Named("bit_depth") = bit_depth,
            Rcpp::Named("file_path") = file_path
        );
    }
    return Rcpp::List::create(
        Rcpp::Named("width") = width,
        Rcpp::Named("height") = height,
        Rcpp::Named("dtype") = dtype,
        Rcpp::Named("file_path") = file_path
    );
}

inline Rcpp::List wrap_fia_image_f32(fia::ImageF32&& img,
                                     const std::string& ch_name = "m",
                                     const std::string& file_path = "",
                                     int bit_depth = 0) {
    const int w = img.width;
    const int h = img.height;
    SEXP ptr = PROTECT(wrap_raw_handle<fia::ImageF32>(std::move(img), "fia_channel_f32"));
    Rcpp::List out(1);
    out[0] = ptr;
    out.attr("names") = Rcpp::CharacterVector::create(ch_name);
    out.attr("class") = Rcpp::CharacterVector::create("fia_image");
    out.attr("meta") = make_meta_list(w, h, "f32", file_path, bit_depth);
    UNPROTECT(1);
    return out;
}

inline Rcpp::List wrap_fia_image_u8(fia::ImageU8&& img,
                                    const std::string& ch_name = "m",
                                    const std::string& file_path = "") {
    const int w = img.width;
    const int h = img.height;
    const std::string dtype = (img.channels() == 1) ? "u8" : (img.channels() == 3 ? "rgb8" : "rgba8");
    SEXP ptr = PROTECT(wrap_raw_handle<fia::ImageU8>(std::move(img), "fia_channel_u8"));
    Rcpp::List out(1);
    out[0] = ptr;
    out.attr("names") = Rcpp::CharacterVector::create(ch_name);
    out.attr("class") = Rcpp::CharacterVector::create("fia_image");
    out.attr("meta") = make_meta_list(w, h, dtype, file_path, 8);
    UNPROTECT(1);
    return out;
}

inline SEXP wrap_fia_mask(fia::MaskU8&& mask, const std::string& file_path = "") {
    const int w = mask.width;
    const int h = mask.height;
    Rcpp::RObject robj(wrap_raw_handle<fia::MaskU8>(std::move(mask), "fia_mask"));
    robj.attr("meta") = make_meta_list(w, h, "mask", file_path);
    return robj;
}

inline SEXP wrap_fia_labels(fia::LabelImageI32&& lbl, const std::string& file_path = "") {
    const int w = lbl.width;
    const int h = lbl.height;
    const int n_lbl = lbl.num_labels;
    Rcpp::RObject robj(wrap_raw_handle<fia::LabelImageI32>(std::move(lbl), "fia_labels"));
    Rcpp::List meta = make_meta_list(w, h, "i32", file_path);
    meta["num_labels"] = n_lbl;
    robj.attr("meta") = meta;
    return robj;
}

} // namespace fia_r
