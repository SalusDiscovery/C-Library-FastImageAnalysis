#pragma once

#include <Rcpp.h>

#include "fia_handles.hpp"
#include "fia/tools/blob_snap.hpp"
#include "fia/tools/color.hpp"
#include "fia/tools/color_calib.hpp"
#include "fia/tools/edge_snap.hpp"
#include "fia/tools/filter.hpp"
#include "fia/tools/geometry.hpp"
#include "fia/tools/morphology.hpp"
#include "fia/tools/result.hpp"
#include "fia/tools/roi.hpp"
#include "fia/tools/signal.hpp"
#include "fia/tools/snap_engine.hpp"
#include "fia/tools/types.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace fia_r {

// ============================================================================
// String Normalization & Option Helpers
// ============================================================================

inline std::string norm_key(std::string s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '-' || c == ' ' || c == '.') out.push_back('_');
        else out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

template <typename T>
inline void get_opt(const Rcpp::List& opts, const char* name, T& dst) {
    if (opts.containsElementNamed(name) && !Rf_isNull(opts[name])) {
        dst = Rcpp::as<T>(opts[name]);
    }
}

inline void validate_opt_keys(const Rcpp::List& opts, const std::set<std::string>& allowed,
                              const char* struct_name) {
    if (opts.size() == 0) return;
    SEXP nms_sexp = opts.names();
    if (Rf_isNull(nms_sexp)) return;
    Rcpp::CharacterVector nms(nms_sexp);
    for (R_xlen_t i = 0; i < nms.size(); ++i) {
        const std::string k = Rcpp::as<std::string>(nms[i]);
        if (!k.empty() && allowed.find(k) == allowed.end()) {
            Rcpp::stop("Unknown option '%s' for %s", k.c_str(), struct_name);
        }
    }
}

// Allow passing either an R named list OR a JSON string into any config parameter!
inline Rcpp::List as_config_list(SEXP x) {
    if (Rf_isNull(x)) return Rcpp::List::create();
    if (Rf_isNewList(x)) return Rcpp::as<Rcpp::List>(x);
    if (TYPEOF(x) == STRSXP && Rf_length(x) == 1) {
        Rcpp::Environment ns = Rcpp::Environment::namespace_env("jsonlite");
        Rcpp::Function fromJSON = ns["fromJSON"];
        SEXP parsed = fromJSON(x, Rcpp::Named("simplifyVector") = true);
        if (Rf_isNewList(parsed)) return Rcpp::as<Rcpp::List>(parsed);
    }
    Rcpp::stop("Config parameter must be a named R list, a JSON string, or NULL");
}

// Convert any Rcpp::List of equal-length columns into a data.table!
inline Rcpp::List as_data_table(Rcpp::List cols) {
    Rcpp::Environment dt_ns = Rcpp::Environment::namespace_env("data.table");
    Rcpp::Function as_dt = dt_ns["as.data.table"];
    return Rcpp::as<Rcpp::List>(as_dt(cols));
}

// ============================================================================
// Image Extraction Helpers (Supports Unified `fia_image` + Raw Channel XPtrs)
// ============================================================================

inline SEXP unwrap_single_channel_sexp(SEXP x, const char* fn_ctx = "rfia") {
    if (Rf_inherits(x, "fia_image") && Rf_isNewList(x)) {
        Rcpp::List lst(x);
        if (lst.size() == 0) Rcpp::stop("%s: empty fia_image", fn_ctx);
        if (lst.size() > 1) {
            std::string chs;
            SEXP nms = lst.names();
            if (!Rf_isNull(nms)) {
                Rcpp::CharacterVector cv(nms);
                for (R_xlen_t i = 0; i < cv.size(); ++i) {
                    if (i > 0) chs += ", ";
                    chs += Rcpp::as<std::string>(cv[i]);
                }
            }
            Rcpp::stop("%s: expected a 1-channel fia_image, got %d channels [%s]. Select one channel first (e.g., img$g).",
                       fn_ctx, static_cast<int>(lst.size()), chs.c_str());
        }
        return lst[0];
    }
    return x;
}

// Obtain a temporary or borrowed ImageF32 from a 1-channel fia_image (f32 OR u8 Gray8!) or raw XPtr.
struct ImageF32Borrow {
    const fia::ImageF32* ptr = nullptr;
    fia::ImageF32 owned;

    const fia::ImageF32& ref() const { return ptr ? *ptr : owned; }
};

inline ImageF32Borrow borrow_image_f32(SEXP x, const char* fn_ctx = "rfia") {
    ImageF32Borrow b;
    SEXP ch = unwrap_single_channel_sexp(x, fn_ctx);
    if (Rf_inherits(ch, "fia_channel_f32")) {
        b.ptr = &deref_raw_handle<fia::ImageF32>(ch, "fia_channel_f32");
        return b;
    }
    if (Rf_inherits(ch, "fia_channel_u8")) {
        const auto& u8 = deref_raw_handle<fia::ImageU8>(ch, "fia_channel_u8");
        if (u8.channels() != 1) {
            Rcpp::stop("%s: expected single-channel image, got %d-channel ImageU8", fn_ctx, u8.channels());
        }
        b.owned = fia::ImageF32(u8.width, u8.height, 0.0f);
        for (size_t i = 0; i < u8.data.size(); ++i) {
            b.owned.data[i] = static_cast<float>(u8.data[i]);
        }
        return b;
    }
    if (Rf_inherits(ch, "fia_mask")) {
        const auto& m = deref_raw_handle<fia::MaskU8>(ch, "fia_mask");
        b.owned = fia::ImageF32(m.width, m.height, 0.0f);
        for (size_t i = 0; i < m.data.size(); ++i) {
            b.owned.data[i] = m.data[i] ? 1.0f : 0.0f;
        }
        return b;
    }
    Rcpp::stop("%s: expected a 1-channel fia_image", fn_ctx);
}

// Borrow an ImageView from ANY fia_image (1-ch f32/u8, OR 3/4-ch RGB/RGBA packed on the fly!).
struct ImageViewBorrow {
    fia::ImageView view;
    fia::ImageU8 owned_u8;
};

inline ImageViewBorrow borrow_image_view(SEXP x, const char* fn_ctx = "rfia") {
    ImageViewBorrow out;
    if (Rf_inherits(x, "fia_channel_u8")) {
        out.view = deref_raw_handle<fia::ImageU8>(x, "fia_channel_u8").view();
        return out;
    }
    if (Rf_inherits(x, "fia_channel_f32")) {
        out.view = deref_raw_handle<fia::ImageF32>(x, "fia_channel_f32").view();
        return out;
    }
    if (Rf_inherits(x, "fia_image") && Rf_isNewList(x)) {
        Rcpp::List lst(x);
        const R_xlen_t nc = lst.size();
        if (nc == 0) Rcpp::stop("%s: empty fia_image", fn_ctx);
        if (nc == 1) {
            SEXP ch = lst[0];
            if (Rf_inherits(ch, "fia_channel_u8")) {
                out.view = deref_raw_handle<fia::ImageU8>(ch, "fia_channel_u8").view();
                return out;
            }
            if (Rf_inherits(ch, "fia_channel_f32")) {
                out.view = deref_raw_handle<fia::ImageF32>(ch, "fia_channel_f32").view();
                return out;
            }
            Rcpp::stop("%s: unsupported channel handle in fia_image", fn_ctx);
        }
        if (nc >= 3) {
            // Pack first 3 (or 4) channels into an RGBA8 ImageU8 view (clamped 0..255)
            ImageF32Borrow r = borrow_image_f32(lst[0], fn_ctx);
            ImageF32Borrow g = borrow_image_f32(lst[1], fn_ctx);
            ImageF32Borrow b = borrow_image_f32(lst[2], fn_ctx);
            const int w = r.ref().width;
            const int h = r.ref().height;
            if (g.ref().width != w || g.ref().height != h ||
                b.ref().width != w || b.ref().height != h) {
                Rcpp::stop("%s: channel dimensions do not match", fn_ctx);
            }
            std::unique_ptr<ImageF32Borrow> a;
            if (nc >= 4) {
                a = std::make_unique<ImageF32Borrow>(borrow_image_f32(lst[3], fn_ctx));
                if (a->ref().width != w || a->ref().height != h) {
                    Rcpp::stop("%s: alpha channel dimensions do not match", fn_ctx);
                }
            }
            out.owned_u8 = fia::ImageU8(w, h, fia::PixelFormat::RGBA8, 255);
            const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
            auto clamp255 = [](float v) -> uint8_t {
                if (v <= 0.0f) return 0;
                if (v >= 255.0f) return 255;
                return static_cast<uint8_t>(std::lround(v));
            };
            const float* rp = r.ref().data.data();
            const float* gp = g.ref().data.data();
            const float* bp = b.ref().data.data();
            const float* ap = a ? a->ref().data.data() : nullptr;
            uint8_t* dst = out.owned_u8.data.data();
            for (size_t i = 0; i < n; ++i) {
                dst[i * 4 + 0] = clamp255(rp[i]);
                dst[i * 4 + 1] = clamp255(gp[i]);
                dst[i * 4 + 2] = clamp255(bp[i]);
                dst[i * 4 + 3] = ap ? clamp255(ap[i]) : 255;
            }
            out.view = out.owned_u8.view();
            return out;
        }
        Rcpp::stop("%s: ImageView expects 1, 3, or 4 channels, got %d", fn_ctx, static_cast<int>(nc));
    }
    Rcpp::stop("%s: expected a fia_image", fn_ctx);
}

// ============================================================================
// Core Geometry Primitives <-> R
// ============================================================================

inline fia::Point2f point2f_from_r(SEXP x) {
    if (Rf_isNewList(x)) {
        Rcpp::List l(x);
        return {Rcpp::as<float>(l["x"]), Rcpp::as<float>(l["y"])};
    }
    Rcpp::NumericVector v(x);
    if (v.size() < 2) Rcpp::stop("Point2f expects numeric c(x, y) or list(x=, y=)");
    return {static_cast<float>(v[0]), static_cast<float>(v[1])};
}

inline Rcpp::NumericVector point2f_to_r(const fia::Point2f& p) {
    return Rcpp::NumericVector::create(Rcpp::Named("x") = p.x, Rcpp::Named("y") = p.y);
}

inline fia::Rect rect_from_r(SEXP x) {
    if (Rf_isNull(x)) return {};
    if (Rf_isNewList(x)) {
        Rcpp::List l(x);
        fia::Rect r;
        get_opt(l, "x", r.x);
        get_opt(l, "y", r.y);
        get_opt(l, "width", r.width);
        get_opt(l, "height", r.height);
        return r;
    }
    Rcpp::IntegerVector v(x);
    if (v.size() == 0) return {};
    if (v.size() < 4) Rcpp::stop("Rect expects c(x, y, width, height) or list(x=, y=, width=, height=)");
    return {v[0], v[1], v[2], v[3]};
}

inline Rcpp::List rect_to_r(const fia::Rect& r) {
    return Rcpp::List::create(
        Rcpp::Named("x") = r.x,
        Rcpp::Named("y") = r.y,
        Rcpp::Named("width") = r.width,
        Rcpp::Named("height") = r.height
    );
}

inline fia::Pose2D pose2d_from_r(SEXP x) {
    Rcpp::List l(x);
    fia::Pose2D p;
    get_opt(l, "valid", p.valid);
    get_opt(l, "cx", p.cx);
    get_opt(l, "cy", p.cy);
    get_opt(l, "angle_deg", p.angle_deg);
    get_opt(l, "px_per_mm", p.px_per_mm);
    return p;
}

inline Rcpp::List pose2d_to_r(const fia::Pose2D& p) {
    return Rcpp::List::create(
        Rcpp::Named("valid") = p.valid,
        Rcpp::Named("cx") = p.cx,
        Rcpp::Named("cy") = p.cy,
        Rcpp::Named("angle_deg") = p.angle_deg,
        Rcpp::Named("px_per_mm") = p.px_per_mm
    );
}

inline std::vector<fia::Point2f> points_from_r(SEXP x) {
    std::vector<fia::Point2f> out;
    if (Rf_isNull(x)) return out;
    if (Rf_isNewList(x)) {
        Rcpp::List l(x);
        if (l.containsElementNamed("x") && l.containsElementNamed("y")) {
            Rcpp::NumericVector xs(l["x"]);
            Rcpp::NumericVector ys(l["y"]);
            const R_xlen_t n = std::min(xs.size(), ys.size());
            out.reserve(static_cast<size_t>(n));
            for (R_xlen_t i = 0; i < n; ++i) {
                out.push_back({static_cast<float>(xs[i]), static_cast<float>(ys[i])});
            }
            return out;
        }
        out.reserve(static_cast<size_t>(l.size()));
        for (R_xlen_t i = 0; i < l.size(); ++i) out.push_back(point2f_from_r(l[i]));
        return out;
    }
    if (Rf_isMatrix(x)) {
        Rcpp::NumericMatrix m(x);
        if (m.ncol() < 2) Rcpp::stop("Points matrix must have at least 2 columns (x, y)");
        out.reserve(static_cast<size_t>(m.nrow()));
        for (int i = 0; i < m.nrow(); ++i) {
            out.push_back({static_cast<float>(m(i, 0)), static_cast<float>(m(i, 1))});
        }
        return out;
    }
    Rcpp::NumericVector v(x);
    if (v.size() % 2 != 0) Rcpp::stop("Flat point vector must have even length (x1, y1, ...)");
    out.reserve(static_cast<size_t>(v.size() / 2));
    for (R_xlen_t i = 0; i + 1 < v.size(); i += 2) {
        out.push_back({static_cast<float>(v[i]), static_cast<float>(v[i + 1])});
    }
    return out;
}

inline Rcpp::List points_to_dt(const std::vector<fia::Point2f>& pts) {
    Rcpp::NumericVector xs(pts.size()), ys(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) {
        xs[static_cast<R_xlen_t>(i)] = pts[i].x;
        ys[static_cast<R_xlen_t>(i)] = pts[i].y;
    }
    return as_data_table(Rcpp::List::create(Rcpp::Named("x") = xs, Rcpp::Named("y") = ys));
}

inline std::array<fia::Point2f, 4> quad4_from_r(SEXP x) {
    auto pts = points_from_r(x);
    if (pts.size() != 4) {
        Rcpp::stop("Expected 4 points [TL, TR, BL, BR], got %zu", pts.size());
    }
    return {pts[0], pts[1], pts[2], pts[3]};
}

inline Rcpp::List quad4_to_dt(const std::array<fia::Point2f, 4>& q) {
    Rcpp::CharacterVector corner = Rcpp::CharacterVector::create("TL", "TR", "BL", "BR");
    Rcpp::NumericVector xs = Rcpp::NumericVector::create(q[0].x, q[1].x, q[2].x, q[3].x);
    Rcpp::NumericVector ys = Rcpp::NumericVector::create(q[0].y, q[1].y, q[2].y, q[3].y);
    return as_data_table(Rcpp::List::create(
        Rcpp::Named("corner") = corner,
        Rcpp::Named("x") = xs,
        Rcpp::Named("y") = ys
    ));
}

inline std::vector<float> vec_f32_from_r(SEXP x) {
    if (Rf_isNull(x)) return {};
    Rcpp::NumericVector v(x);
    std::vector<float> out(static_cast<size_t>(v.size()));
    for (R_xlen_t i = 0; i < v.size(); ++i) out[static_cast<size_t>(i)] = static_cast<float>(v[i]);
    return out;
}

inline Rcpp::NumericVector vec_f32_to_r(const std::vector<float>& v) {
    Rcpp::NumericVector out(v.size());
    for (size_t i = 0; i < v.size(); ++i) out[static_cast<R_xlen_t>(i)] = static_cast<double>(v[i]);
    return out;
}

inline std::vector<int> vec_int_from_r(SEXP x) {
    if (Rf_isNull(x)) return {};
    Rcpp::IntegerVector v(x);
    return std::vector<int>(v.begin(), v.end());
}

inline Rcpp::LogicalVector vec_bool_to_r(const std::vector<bool>& v) {
    Rcpp::LogicalVector out(v.size());
    for (size_t i = 0; i < v.size(); ++i) out[static_cast<R_xlen_t>(i)] = v[i] ? 1 : 0;
    return out;
}

inline Rcpp::NumericMatrix homography_to_r(const fia::tools::Homography3x3& h,
                                           int out_w = 0,
                                           int out_h = 0) {
    Rcpp::NumericMatrix m(3, 3);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) m(r, c) = h.h[r * 3 + c];
    }
    m.attr("class") = Rcpp::CharacterVector::create("fia_homography", "matrix", "array");
    m.attr("valid") = h.valid;
    if (out_w > 0) m.attr("out_w") = out_w;
    if (out_h > 0) m.attr("out_h") = out_h;
    return m;
}

inline fia::tools::Homography3x3 homography_from_r(SEXP x) {
    if (TYPEOF(x) == EXTPTRSXP && Rf_inherits(x, "fia_homography")) {
        return deref_raw_handle<fia::tools::Homography3x3>(x, "fia_homography");
    }
    if (Rf_isMatrix(x)) {
        Rcpp::NumericMatrix m(x);
        if (m.nrow() != 3 || m.ncol() != 3) {
            Rcpp::stop("Homography matrix must be 3x3, got %dx%d", m.nrow(), m.ncol());
        }
        fia::tools::Homography3x3 H;
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) H.h[r * 3 + c] = m(r, c);
        }
        H.valid = true;
        return H;
    }
    Rcpp::stop("Expected a 3x3 numeric matrix (fia_homography)");
}

struct HomographyBorrow {
    fia::tools::Homography3x3 owned;
    bool has_value = false;
    const fia::tools::Homography3x3* ptr() const { return has_value ? &owned : nullptr; }
};

inline HomographyBorrow borrow_opt_homography(SEXP x) {
    HomographyBorrow b;
    if (!Rf_isNull(x)) {
        b.owned = homography_from_r(x);
        b.has_value = true;
    }
    return b;
}

inline const fia::tools::GradientField2D* opt_grad_ptr(SEXP x) {
    if (Rf_isNull(x)) return nullptr;
    return &deref_raw_handle<fia::tools::GradientField2D>(x, "fia_grad_field");
}

inline const fia::MaskU8* opt_mask_ptr(SEXP x) {
    if (Rf_isNull(x)) return nullptr;
    return &deref_raw_handle<fia::MaskU8>(x, "fia_mask");
}

// ============================================================================
// Vector ROI <-> R
// ============================================================================

inline fia::tools::RoiKind roi_kind_from_string(const std::string& s) {
    const std::string k = norm_key(s);
    if (k == "point") return fia::tools::RoiKind::Point;
    if (k == "line") return fia::tools::RoiKind::Line;
    if (k == "polyline") return fia::tools::RoiKind::Polyline;
    if (k == "polygon") return fia::tools::RoiKind::Polygon;
    if (k == "rect" || k == "rectangle") return fia::tools::RoiKind::Rect;
    if (k == "circle") return fia::tools::RoiKind::Circle;
    if (k == "ellipse") return fia::tools::RoiKind::Ellipse;
    Rcpp::stop("Unknown RoiKind '%s'. Expected one of: point, line, polyline, polygon, rect, circle, ellipse", s.c_str());
}

inline const char* roi_kind_to_string(fia::tools::RoiKind k) {
    switch (k) {
        case fia::tools::RoiKind::Point: return "point";
        case fia::tools::RoiKind::Line: return "line";
        case fia::tools::RoiKind::Polyline: return "polyline";
        case fia::tools::RoiKind::Polygon: return "polygon";
        case fia::tools::RoiKind::Rect: return "rect";
        case fia::tools::RoiKind::Circle: return "circle";
        case fia::tools::RoiKind::Ellipse: return "ellipse";
    }
    return "polygon";
}

inline fia::tools::Roi roi_from_r(SEXP x) {
    Rcpp::List l(x);
    fia::tools::Roi r;
    get_opt(l, "id", r.id);
    if (l.containsElementNamed("kind") && !Rf_isNull(l["kind"])) {
        r.kind = roi_kind_from_string(Rcpp::as<std::string>(l["kind"]));
    }
    get_opt(l, "label", r.label);
    get_opt(l, "role", r.role);
    get_opt(l, "color", r.color_hex);
    get_opt(l, "color_hex", r.color_hex);
    get_opt(l, "dashed", r.dashed);
    get_opt(l, "x", r.x);
    get_opt(l, "y", r.y);
    get_opt(l, "width", r.width);
    get_opt(l, "height", r.height);
    get_opt(l, "rx", r.rx);
    get_opt(l, "ry", r.ry);
    get_opt(l, "radius", r.rx);
    get_opt(l, "angle_deg", r.angle_deg);
    if (l.containsElementNamed("points") && !Rf_isNull(l["points"])) {
        r.points = points_from_r(l["points"]);
    }
    return r;
}

inline Rcpp::List roi_to_r(const fia::tools::Roi& r) {
    Rcpp::List out = Rcpp::List::create(
        Rcpp::Named("id") = r.id,
        Rcpp::Named("kind") = std::string(roi_kind_to_string(r.kind)),
        Rcpp::Named("label") = r.label,
        Rcpp::Named("role") = r.role,
        Rcpp::Named("color") = r.color_hex,
        Rcpp::Named("dashed") = r.dashed,
        Rcpp::Named("x") = r.x,
        Rcpp::Named("y") = r.y,
        Rcpp::Named("width") = r.width,
        Rcpp::Named("height") = r.height,
        Rcpp::Named("rx") = r.rx,
        Rcpp::Named("ry") = r.ry,
        Rcpp::Named("angle_deg") = r.angle_deg,
        Rcpp::Named("points") = points_to_dt(r.points)
    );
    out.attr("class") = Rcpp::CharacterVector::create("fia_roi", "list");
    return out;
}

inline std::vector<fia::tools::Roi> rois_from_r(SEXP x) {
    std::vector<fia::tools::Roi> out;
    if (Rf_isNull(x)) return out;
    if (Rf_inherits(x, "fia_roi")) {
        out.push_back(roi_from_r(x));
        return out;
    }
    Rcpp::List l(x);
    out.reserve(static_cast<size_t>(l.size()));
    for (R_xlen_t i = 0; i < l.size(); ++i) out.push_back(roi_from_r(l[i]));
    return out;
}

inline Rcpp::List rois_to_r(const std::vector<fia::tools::Roi>& rois) {
    Rcpp::List out(rois.size());
    for (size_t i = 0; i < rois.size(); ++i) {
        out[static_cast<R_xlen_t>(i)] = roi_to_r(rois[i]);
    }
    out.attr("class") = Rcpp::CharacterVector::create("fia_roi_set", "list");
    return out;
}

} // namespace fia_r
