#include "generated_convert.hpp"
#include "fia/computers/lfa_computer.hpp"
#include "fia/tools/background.hpp"
#include "fia/tools/math.hpp"
#include "fia/tools/radon.hpp"
#include "fia/tools/symmetry.hpp"
#include "fia/tools/tie.hpp"
#include "fia/tools/tube_analysis.hpp"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

// ============================================================================
// Custom / Class-Based / Overloaded Wrappers
// ============================================================================

// --- Downsample to max dim (returns both image & scale) ---

//' Anti-Aliased Area-Averaged Downsampling so `max(width, height) <= max_dim`
//' @param src A 1-channel `fia_image`.
//' @param max_dim Target maximum dimension in pixels.
//' @return Named list `list(image = <fia_image>, scale = <numeric>)`.
// [[Rcpp::export]]
Rcpp::List fia_downsample_to_max_dim(SEXP src, int max_dim) {
    auto b = fia_r::borrow_image_f32(src, "fia_downsample_to_max_dim");
    float scale = 1.0f;
    fia::ImageF32 ds = fia::tools::downsampleToMaxDim(b.ref(), max_dim, scale);
    return Rcpp::List::create(
        Rcpp::Named("image") = fia_r::wrap_fia_image_f32(std::move(ds), "m"),
        Rcpp::Named("scale") = static_cast<double>(scale)
    );
}

// --- IntegralImage (C++-resident summed-area table) ---

//' Build a Double-Precision C++ Summed-Area Table (`IntegralImage`) for O(1) Box Queries
//' @param img A 1-channel `fia_image`.
//' @return A `fia_integral_image` C++ handle.
// [[Rcpp::export]]
SEXP fia_integral_image(SEXP img) {
    auto b = fia_r::borrow_image_f32(img, "fia_integral_image");
    fia::tools::IntegralImage sat(b.ref());
    return fia_r::wrap_raw_handle<fia::tools::IntegralImage>(std::move(sat), "fia_integral_image");
}

//' Query Exact Sum Over Half-Open Rectangle `[x0, x1) x [y0, y1)` from an `IntegralImage`
//' @param sat A `fia_integral_image` handle.
//' @param x0,y0,x1,y1 Half-open rectangle bounds in (0, 0) upper-left pixel coordinates.
//' @return Numeric sum.
// [[Rcpp::export]]
double fia_integral_rect_sum(SEXP sat, int x0, int y0, int x1, int y1) {
    const auto& s = fia_r::deref_raw_handle<fia::tools::IntegralImage>(sat, "fia_integral_image");
    return s.rectSum(x0, y0, x1, y1);
}

//' Query Exact Mean Over Half-Open Rectangle `[x0, x1) x [y0, y1)` from an `IntegralImage`
//' @param sat A `fia_integral_image` handle.
//' @param x0,y0,x1,y1 Half-open rectangle bounds in (0, 0) upper-left pixel coordinates.
//' @return Numeric mean.
// [[Rcpp::export]]
double fia_integral_rect_mean(SEXP sat, int x0, int y0, int x1, int y1) {
    const auto& s = fia_r::deref_raw_handle<fia::tools::IntegralImage>(sat, "fia_integral_image");
    return s.rectMean(x0, y0, x1, y1);
}

// --- GradientField2D Accessors ---

// [[Rcpp::export]]
Rcpp::List fia_grad_field_info(SEXP grad) {
    const auto& g = fia_r::deref_raw_handle<fia::tools::GradientField2D>(grad, "fia_grad_field");
    return Rcpp::List::create(
        Rcpp::Named("roi_x") = g.roi_x,
        Rcpp::Named("roi_y") = g.roi_y,
        Rcpp::Named("width") = g.width,
        Rcpp::Named("height") = g.height,
        Rcpp::Named("sigma") = static_cast<double>(g.sigma)
    );
}

// [[Rcpp::export]]
SEXP fia_grad_field_component(SEXP grad, std::string which) {
    const auto& g = fia_r::deref_raw_handle<fia::tools::GradientField2D>(grad, "fia_grad_field");
    const std::string k = fia_r::norm_key(which);
    if (k == "gx") return fia_r::wrap_fia_image_f32(fia::ImageF32(g.gx), "gx");
    if (k == "gy") return fia_r::wrap_fia_image_f32(fia::ImageF32(g.gy), "gy");
    if (k == "smooth") return fia_r::wrap_fia_image_f32(fia::ImageF32(g.smooth), "smooth");
    Rcpp::stop("Unknown GradientField2D component '%s' (expected gx, gy, or smooth)", which.c_str());
}

// [[Rcpp::export]]
Rcpp::NumericVector fia_grad_field_sample_grad(SEXP grad, double x, double y) {
    const auto& g = fia_r::deref_raw_handle<fia::tools::GradientField2D>(grad, "fia_grad_field");
    return fia_r::point2f_to_r(g.sampleGrad(static_cast<float>(x), static_cast<float>(y)));
}

// [[Rcpp::export]]
double fia_grad_field_sample_smooth(SEXP grad, double x, double y) {
    const auto& g = fia_r::deref_raw_handle<fia::tools::GradientField2D>(grad, "fia_grad_field");
    return static_cast<double>(g.sampleSmooth(static_cast<float>(x), static_cast<float>(y)));
}

// --- Homography3x3 (Native 3x3 R Numeric Matrix) ---

//' Solve a 3x3 Projective Homography from 4 Point Correspondences (DLT)
//' @param src_pts 4 source points `dt(x<num>, y<num>)[4]` or 4x2 numeric matrix.
//' @param dst_pts 4 destination points `dt(x<num>, y<num>)[4]` or 4x2 numeric matrix.
//' @return A 3x3 numeric matrix (`fia_homography`, `matrix(3x3)<num>`).
// [[Rcpp::export]]
Rcpp::NumericMatrix fia_homography_from_4pts(SEXP src_pts, SEXP dst_pts) {
    fia::tools::Homography3x3 H;
    if (!H.solveFrom4Points(fia_r::quad4_from_r(src_pts), fia_r::quad4_from_r(dst_pts))) {
        Rcpp::stop("Failed to solve Homography3x3 from 4 points (degenerate/collinear)");
    }
    return fia_r::homography_to_r(H);
}

//' Build an Output-to-Quad Homography Matrix from 4 Image Corners `[TL, TR, BL, BR]`
//'
//' Computes the 3x3 projective homography mapping output image pixels
//' `[0..out_w-1, 0..out_h-1]` (`(0, 0)` upper-left) to the 4 raw-image quad corners
//' `[TL, TR, BL, BR]`. Pass the resulting 3x3 matrix straight to `fia_apply_homography()`
//' to warp images/masks/labels into a flat rectified frame or map snapped points/ROIs back!
//'
//' @param quad 4 raw-image corners `dt(x<num>, y<num>)[4]` in `[TL, TR, BL, BR]` order.
//' @param out_w,out_h Output width and height in pixels (`<= 0` auto-infers mean quad edge lengths).
//' @return A 3x3 numeric matrix (`fia_homography`) with `out_w` and `out_h` attributes.
// [[Rcpp::export]]
Rcpp::NumericMatrix fia_homography_from_quad(SEXP quad, int out_w = 0, int out_h = 0) {
    const auto q = fia_r::quad4_from_r(quad);
    if (out_w <= 0) {
        const float wt = std::hypot(q[1].x - q[0].x, q[1].y - q[0].y);
        const float wb = std::hypot(q[3].x - q[2].x, q[3].y - q[2].y);
        out_w = std::max(2, static_cast<int>(std::lround(0.5f * (wt + wb))));
    }
    if (out_h <= 0) {
        const float hl = std::hypot(q[2].x - q[0].x, q[2].y - q[0].y);
        const float hr = std::hypot(q[3].x - q[1].x, q[3].y - q[1].y);
        out_h = std::max(2, static_cast<int>(std::lround(0.5f * (hl + hr))));
    }
    fia::tools::Homography3x3 H = fia::tools::Homography3x3::fromOutputToQuad(q, out_w, out_h);
    if (!H.valid) Rcpp::stop("Degenerate quad passed to fia_homography_from_quad");
    return fia_r::homography_to_r(H, out_w, out_h);
}

//' Build a Centered Rectified-to-Image Homography Matrix from 4 Image Corners `[TL, TR, BL, BR]`
//' @param quad_tl_tr_bl_br 4 corners in `[TL, TR, BL, BR]` order.
//' @param rect_w,rect_h Optional physical/rectified rectangle dimensions (`<= 0` auto-infers pixel lengths).
//' @return A 3x3 numeric matrix (`fia_homography`).
// [[Rcpp::export]]
Rcpp::NumericMatrix fia_homography_from_rect_to_quad(SEXP quad_tl_tr_bl_br, double rect_w = 0.0, double rect_h = 0.0) {
    fia::tools::Homography3x3 H = fia::tools::Homography3x3::fromRectToQuad(
        fia_r::quad4_from_r(quad_tl_tr_bl_br),
        static_cast<float>(rect_w),
        static_cast<float>(rect_h));
    if (!H.valid) Rcpp::stop("Degenerate quad passed to fia_homography_from_rect_to_quad");
    return fia_r::homography_to_r(H);
}

//' Map One or More 2D Points Through a 3x3 Homography Matrix
//' @param H A 3x3 numeric matrix (`fia_homography`).
//' @param pts A single point `c(x, y)` / `list(x=, y=)` OR a `data.table(x, y)` / Nx2 matrix of points.
//' @return Named `c(x = ..., y = ...)` for a single point, or a `data.table(x, y)` for multiple points.
// [[Rcpp::export]]
SEXP fia_homography_map(SEXP H, SEXP pts) {
    const fia::tools::Homography3x3 h = fia_r::homography_from_r(H);
    const bool is_table_or_mat = Rf_isMatrix(pts) || Rf_inherits(pts, "data.frame") ||
        (Rf_isNewList(pts) && Rcpp::List(pts).containsElementNamed("x") &&
         Rf_length(Rcpp::List(pts)["x"]) > 1);
    if (is_table_or_mat) {
        auto in_pts = fia_r::points_from_r(pts);
        std::vector<fia::Point2f> out_pts;
        out_pts.reserve(in_pts.size());
        for (const auto& p : in_pts) out_pts.push_back(h.map(p));
        return fia_r::points_to_dt(out_pts);
    }
    return fia_r::point2f_to_r(h.map(fia_r::point2f_from_r(pts)));
}

// [[Rcpp::export]]
Rcpp::NumericMatrix fia_homography_matrix(SEXP H) {
    const fia::tools::Homography3x3 h = fia_r::homography_from_r(H);
    Rcpp::NumericMatrix m(3, 3);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) m(r, c) = h.h[r * 3 + c];
    }
    return m;
}

// [[Rcpp::export]]
SEXP rfia_cpp_warp_image_homography(SEXP img, SEXP H, int out_w, int out_h, double fill_value = 0.0) {
    auto b = fia_r::borrow_image_f32(img, "fia_apply_homography");
    const fia::tools::Homography3x3 h = fia_r::homography_from_r(H);
    auto out = fia::tools::warpImageHomography(b.ref(), h, out_w, out_h, static_cast<float>(fill_value));
    return fia_r::wrap_fia_image_f32(std::move(out), "m");
}

// [[Rcpp::export]]
SEXP rfia_cpp_warp_mask_homography(SEXP mask, SEXP H, int out_w, int out_h) {
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(mask, "fia_mask");
    const fia::tools::Homography3x3 h = fia_r::homography_from_r(H);
    auto out = fia::tools::warpMaskHomography(m, h, out_w, out_h);
    return fia_r::wrap_fia_mask(std::move(out));
}

// [[Rcpp::export]]
SEXP rfia_cpp_warp_labels_homography(SEXP labels, SEXP H, int out_w, int out_h) {
    const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(labels, "fia_labels");
    const fia::tools::Homography3x3 h = fia_r::homography_from_r(H);
    auto out = fia::tools::warpLabelsHomography(lbl, h, out_w, out_h);
    return fia_r::wrap_fia_labels(std::move(out));
}

// --- SmartFiducialModel Accessors ---

//' Extract Metadata, Corners, Pose, and Homography from a `fia_fiducial_model`
//' @param model A `fia_fiducial_model` handle from `fia_detect_smart_fiducial_*()`.
//' @return Named list of calibration diagnostics, `corners_img` (`data.table`), `homography` (`matrix(3x3)<num>`), and `inferred_strip_pose`.
// [[Rcpp::export]]
Rcpp::List fia_fiducial_model_info(SEXP model) {
    const auto& m = fia_r::deref_raw_handle<fia::tools::SmartFiducialModel>(model, "fia_fiducial_model");
    return Rcpp::List::create(
        Rcpp::Named("valid") = m.valid,
        Rcpp::Named("detected_upstream") = m.detected_upstream,
        Rcpp::Named("fiducials_found") = m.fiducials_found,
        Rcpp::Named("flipped_180") = m.flipped_180,
        Rcpp::Named("corners_img") = fia_r::quad4_to_dt(m.corners_img),
        Rcpp::Named("homography") = fia_r::homography_to_r(m.metric_to_img),
        Rcpp::Named("inferred_strip_pose") = fia_r::pose2d_to_r(m.inferred_strip_pose),
        Rcpp::Named("psf_sigma_mm") = m.psf_sigma_mm,
        Rcpp::Named("shading_asymmetry") = m.shading_asymmetry,
        Rcpp::Named("black_asymmetry") = m.black_asymmetry,
        Rcpp::Named("ccm_fit_rmse") = m.ccm_fit_rmse,
        Rcpp::Named("perspective_tilt_deg") = m.perspective_tilt_deg,
        Rcpp::Named("consistency_ok") = m.consistency_ok,
        Rcpp::Named("glare_warning") = m.glare_warning,
        Rcpp::Named("hard_clipped") = m.hard_clipped,
        Rcpp::Named("warning_code") = m.warning_code,
        Rcpp::Named("warning_message") = m.warning_message,
        Rcpp::Named("device_id") = m.device_id
    );
}

//' Convert an 8-Bit RGB Pixel `(0..255)` to Calibrated Linear D65 Reflectance via SmartFiducial Model
//' @param model A `fia_fiducial_model` handle.
//' @param r_255,g_255,b_255 Observed 8-bit RGB channel values in `[0..255]`.
//' @return Named numeric vector `c(r = ..., g = ..., b = ...)`.
// [[Rcpp::export]]
Rcpp::NumericVector fia_fiducial_calibrate_rgb(SEXP model, double r_255, double g_255, double b_255) {
    const auto& m = fia_r::deref_raw_handle<fia::tools::SmartFiducialModel>(model, "fia_fiducial_model");
    auto out = m.calibrateByteRGB(static_cast<float>(r_255), static_cast<float>(g_255), static_cast<float>(b_255));
    return Rcpp::NumericVector::create(Rcpp::Named("r") = out[0], Rcpp::Named("g") = out[1], Rcpp::Named("b") = out[2]);
}

// --- adjustIntensity (polymorphic scalar or vector old_min) ---

//' Linear or Baseline-Relative 1D Intensity Rescaling
//' @param x Numeric signal vector.
//' @param old_min Scalar lower bound OR per-sample baseline vector of same length as `x`.
//' @param old_max Upper bound.
//' @param new_min,new_max Target output range.
//' @param clip Logical; clip outputs to `[new_min, new_max]`.
//' @return Rescaled numeric vector.
// [[Rcpp::export]]
Rcpp::NumericVector fia_signal_rescale(SEXP x, SEXP old_min, double old_max,
                                       double new_min, double new_max, bool clip = false) {
    auto xv = fia_r::vec_f32_from_r(x);
    Rcpp::NumericVector om(old_min);
    if (om.size() == 1) {
        return fia_r::vec_f32_to_r(fia::tools::adjustIntensity(
            xv, static_cast<float>(om[0]), static_cast<float>(old_max),
            static_cast<float>(new_min), static_cast<float>(new_max), clip));
    }
    return fia_r::vec_f32_to_r(fia::tools::adjustIntensity(
        xv, fia_r::vec_f32_from_r(old_min), static_cast<float>(old_max),
        static_cast<float>(new_min), static_cast<float>(new_max), clip));
}

// --- Four-Side Edge Snapping (polymorphic BoxGuess / Rect / 4-corner Quad) ---

namespace {

fia::tools::BoxGuess parseFlexibleBoxGuess(SEXP guess, float span_frac) {
    if (Rf_isNewList(guess)) {
        Rcpp::List l(guess);
        if (l.containsElementNamed("center") && l.containsElementNamed("span_1")) {
            return fia_r::box_guess_from_r(guess);
        }
        if (l.containsElementNamed("width") && l.containsElementNamed("height")) {
            return fia::tools::BoxGuess::fromRect(fia_r::rect_from_r(guess), span_frac);
        }
        if (l.containsElementNamed("x") && l.containsElementNamed("y")) {
            return fia::tools::BoxGuess::fromQuad(fia_r::quad4_from_r(guess), span_frac);
        }
    }
    if (Rf_isMatrix(guess)) {
        return fia::tools::BoxGuess::fromQuad(fia_r::quad4_from_r(guess), span_frac);
    }
    Rcpp::NumericVector v(guess);
    if (v.size() == 4) {
        fia::Rect r{static_cast<int>(v[0]), static_cast<int>(v[1]),
                    static_cast<int>(v[2]), static_cast<int>(v[3])};
        return fia::tools::BoxGuess::fromRect(r, span_frac);
    }
    if (v.size() == 8) {
        return fia::tools::BoxGuess::fromQuad(fia_r::quad4_from_r(guess), span_frac);
    }
    Rcpp::stop("guess must be a BoxGuess list, a Rect c(x,y,w,h)/list(x,y,width,height), or a 4-point quad [TL,TR,BL,BR]");
}

} // namespace

// [[Rcpp::export]]
Rcpp::List rfia_cpp_snap_four_side_edges(SEXP img, SEXP guess,
                                        std::string constraint = "free_quad",
                                        SEXP cfg_axis1 = R_NilValue,
                                        SEXP cfg_axis2 = R_NilValue,
                                        double span_frac = 0.72) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_four_side_edges");
    fia::tools::BoxGuess bg = parseFlexibleBoxGuess(guess, static_cast<float>(span_frac));
    fia::tools::EdgeSnapConfig c1 = fia_r::edge_snap_config_from_r(cfg_axis1);
    fia::tools::EdgeSnapConfig c2;
    const fia::tools::EdgeSnapConfig* c2_ptr = nullptr;
    if (!Rf_isNull(cfg_axis2)) {
        c2 = fia_r::edge_snap_config_from_r(cfg_axis2);
        c2_ptr = &c2;
    }
    auto res = fia::tools::snapFourSideEdges(
        b.ref(), bg, fia_r::four_side_constraint_from_string(constraint),
        c1, c2_ptr);
    return fia_r::four_side_edge_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_snap_blob_from_seed(SEXP img, SEXP seed, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_blob_from_seed");
    auto res = fia::tools::snapBlobFromSeed(b.ref(), fia_r::point2f_from_r(seed), fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_snap_blob_from_circle(SEXP img, SEXP center, double radius, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_blob_from_circle");
    auto res = fia::tools::snapBlobFromCircle(b.ref(), fia_r::point2f_from_r(center), static_cast<float>(radius), fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_snap_blob_from_contour(SEXP img, SEXP init_contour, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_blob_from_contour");
    auto res = fia::tools::snapBlobFromContour(b.ref(), fia_r::points_from_r(init_contour), fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_snap_blob_from_box(SEXP img, SEXP roi, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_blob_from_box");
    auto res = fia::tools::snapBlobFromBox(b.ref(), fia_r::rect_from_r(roi), fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_snap_circle(SEXP img, SEXP center, double radius, bool outward = true, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_circle");
    auto res = fia::tools::snapCircle(b.ref(), fia_r::point2f_from_r(center), static_cast<float>(radius), outward, fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_snap_single_edge(SEXP img, SEXP guess_p0, SEXP guess_p1, int search_dir = 1, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_single_edge");
    auto res = fia::tools::snapSingleEdge(b.ref(), fia_r::point2f_from_r(guess_p0), fia_r::point2f_from_r(guess_p1), search_dir, fia_r::edge_snap_config_from_r(cfg));
    return fia_r::single_edge_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_snap_corridor_edges(SEXP img, SEXP guess_p0, SEXP guess_p1, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_corridor_edges");
    auto res = fia::tools::snapCorridorEdges(b.ref(), fia_r::point2f_from_r(guess_p0), fia_r::point2f_from_r(guess_p1), fia_r::edge_snap_config_from_r(cfg));
    return fia_r::corridor_edge_result_to_r(res);
}

// --- evaluateClosedBSpline (returns points, normals, curvature) ---

//' Evaluate a Closed Periodic Uniform Cubic B-Spline (Points, Outward Normals, Curvature)
//' @param control_points Data.frame/matrix of control points `(x, y)`.
//' @param samples_per_span Evaluation stations per B-spline span (default 4).
//' @return Named list with `points` (`data.table`), `normals` (`data.table`), and `curvature` (`numeric`).
// [[Rcpp::export]]
Rcpp::List fia_evaluate_closed_bspline(SEXP control_points, int samples_per_span = 4) {
    std::vector<fia::Point2f> pts, norms;
    std::vector<float> curv;
    fia::tools::evaluateClosedBSpline(fia_r::points_from_r(control_points), samples_per_span, pts, &norms, &curv);
    return Rcpp::List::create(
        Rcpp::Named("points") = fia_r::points_to_dt(pts),
        Rcpp::Named("normals") = fia_r::points_to_dt(norms),
        Rcpp::Named("curvature") = fia_r::vec_f32_to_r(curv)
    );
}

// --- ROI Rasterization Raw Bridges (called by polymorphic R fia_rois_to_mask() / fia_rois_to_labels()) ---

// [[Rcpp::export]]
SEXP rfia_cpp_roi_to_mask(SEXP roi, int width, int height) {
    std::string perr;
    if (!fia::tools::validate_roiToMask(width, height, &perr)) Rcpp::stop("%s", perr.c_str());
    return fia_r::wrap_fia_mask(fia::tools::roiToMask(fia_r::roi_from_r(roi), width, height));
}

// [[Rcpp::export]]
SEXP rfia_cpp_rois_to_labels(SEXP rois, int width, int height) {
    std::string perr;
    if (!fia::tools::validate_roisToLabels(width, height, &perr)) Rcpp::stop("%s", perr.c_str());
    return fia_r::wrap_fia_labels(fia::tools::roisToLabels(fia_r::rois_from_r(rois), width, height));
}

// --- Region Feature Measurement Raw Bridge (called by ergonomic R fia_measure_regions()) ---

// [[Rcpp::export]]
Rcpp::List rfia_cpp_measure_regions(SEXP img, SEXP labels, SEXP cfg = R_NilValue) {
    const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(labels, "fia_labels");
    auto c = fia_r::region_measure_config_from_r(cfg);
    if (Rf_isNull(img)) {
        c.compute_intensity = false;
        fia::ImageF32 empty_img;
        return fia_r::vec_region_feature_row_to_dt(fia::tools::measureRegions(empty_img, lbl, c));
    }
    auto b = fia_r::borrow_image_f32(img, "fia_measure_regions");
    return fia_r::vec_region_feature_row_to_dt(fia::tools::measureRegions(b.ref(), lbl, c));
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_measure_whole_image(SEXP img, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_measure_regions");
    auto c = fia_r::region_measure_config_from_r(cfg);
    std::vector<fia::tools::RegionFeatureRow> rows{fia::tools::measureWholeImage(b.ref(), c)};
    return fia_r::vec_region_feature_row_to_dt(rows);
}

// --- Unified Polymorphic Mask & Label Morphology / Cleanup / Boolean Bridges ---

// [[Rcpp::export]]
SEXP rfia_cpp_mask_erode(SEXP x, int radius = 1, std::string shape = "disk") {
    const auto se = fia_r::struct_elem_shape_from_string(shape);
    {
        std::string perr;
        if (!fia::tools::validate_erodeMask(radius, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::erodeLabels(lbl, radius, se));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::erodeMask(m, radius, se));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_dilate(SEXP x, int radius = 1, std::string shape = "disk", SEXP restrict_mask = R_NilValue) {
    {
        std::string perr;
        if (!fia::tools::validate_dilateMask(radius, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    const auto se = fia_r::struct_elem_shape_from_string(shape);
    fia::MaskU8 rmask_buf;
    const fia::MaskU8* rmask_ptr = nullptr;
    if (!Rf_isNull(restrict_mask)) {
        if (Rf_inherits(restrict_mask, "fia_mask")) {
            rmask_ptr = &fia_r::deref_raw_handle<fia::MaskU8>(restrict_mask, "fia_mask");
        } else if (Rf_inherits(restrict_mask, "fia_labels")) {
            rmask_buf = fia::tools::labelsToMask(
                fia_r::deref_raw_handle<fia::LabelImageI32>(restrict_mask, "fia_labels"), 0);
            rmask_ptr = &rmask_buf;
        } else {
            Rcpp::stop("restrict_mask must be a fia_mask, fia_labels, or NULL");
        }
    }
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::dilateLabelsShape(lbl, radius, se, rmask_ptr));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    fia::MaskU8 out = fia::tools::dilateMask(m, radius, se);
    if (rmask_ptr) out = fia::tools::maskAnd(out, *rmask_ptr);
    return fia_r::wrap_fia_mask(std::move(out));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_open(SEXP x, int radius = 1, std::string shape = "disk") {
    {
        std::string perr;
        if (!fia::tools::validate_morphOpenMask(radius, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    const auto se = fia_r::struct_elem_shape_from_string(shape);
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::morphOpenLabels(lbl, radius, se));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::morphOpenMask(m, radius, se));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_close(SEXP x, int radius = 1, std::string shape = "disk") {
    {
        std::string perr;
        if (!fia::tools::validate_morphCloseMask(radius, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    const auto se = fia_r::struct_elem_shape_from_string(shape);
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::morphCloseLabels(lbl, radius, se));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::morphCloseMask(m, radius, se));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_gradient(SEXP x, int radius = 1, std::string shape = "disk") {
    {
        std::string perr;
        if (!fia::tools::validate_morphGradientMask(radius, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    const auto se = fia_r::struct_elem_shape_from_string(shape);
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::morphGradientLabels(lbl, radius, se));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::morphGradientMask(m, radius, se));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_top_hat(SEXP x, int radius = 3, std::string shape = "disk") {
    {
        std::string perr;
        if (!fia::tools::validate_topHatMask(radius, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    const auto se = fia_r::struct_elem_shape_from_string(shape);
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::topHatLabels(lbl, radius, se));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::topHatMask(m, radius, se));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_black_hat(SEXP x, int radius = 3, std::string shape = "disk") {
    {
        std::string perr;
        if (!fia::tools::validate_blackHatMask(radius, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    const auto se = fia_r::struct_elem_shape_from_string(shape);
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::blackHatLabels(lbl, radius, se));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::blackHatMask(m, radius, se));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_fill_holes(SEXP x) {
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::fillHolesLabels(lbl));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::fillHolesMask(m));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_clear_border(SEXP x, bool eight_connected = true) {
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::clearBorderLabels(lbl));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::clearBorderMask(m, eight_connected));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_remove_small_objects(SEXP x, int min_area = 20, bool eight_connected = true) {
    {
        std::string perr;
        if (!fia::tools::validate_removeSmallObjectsMask(min_area, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::removeSmallObjectsLabels(lbl, min_area));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::removeSmallObjectsMask(m, min_area, eight_connected));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_remove_small_holes(SEXP x, int max_hole_area = 20) {
    {
        std::string perr;
        if (!fia::tools::validate_removeSmallHolesMask(max_hole_area, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::removeSmallHolesLabels(lbl, max_hole_area));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::removeSmallHolesMask(m, max_hole_area));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_boolean(SEXP a, SEXP b, std::string op) {
    const bool a_lbl = Rf_inherits(a, "fia_labels");
    const bool b_lbl = Rf_inherits(b, "fia_labels");

    if (!a_lbl) {
        const auto& ma = fia_r::deref_raw_handle<fia::MaskU8>(a, "fia_mask");
        fia::MaskU8 mb_buf;
        const fia::MaskU8* mb = nullptr;
        if (b_lbl) {
            mb_buf = fia::tools::labelsToMask(fia_r::deref_raw_handle<fia::LabelImageI32>(b, "fia_labels"), 0);
            mb = &mb_buf;
        } else {
            mb = &fia_r::deref_raw_handle<fia::MaskU8>(b, "fia_mask");
        }
        if (ma.width != mb->width || ma.height != mb->height) {
            Rcpp::stop("Dimension mismatch in fia_mask_%s: (%dx%d) vs (%dx%d)",
                       op.c_str(), ma.width, ma.height, mb->width, mb->height);
        }
        if (op == "and") return fia_r::wrap_fia_mask(fia::tools::maskAnd(ma, *mb));
        if (op == "or") return fia_r::wrap_fia_mask(fia::tools::maskOr(ma, *mb));
        if (op == "xor") return fia_r::wrap_fia_mask(fia::tools::maskXor(ma, *mb));
        if (op == "subtract") return fia_r::wrap_fia_mask(fia::tools::maskSubtract(ma, *mb));
        Rcpp::stop("Unknown mask boolean op '%s'", op.c_str());
    }

    const auto& la = fia_r::deref_raw_handle<fia::LabelImageI32>(a, "fia_labels");
    if (op == "and" || op == "subtract") {
        fia::MaskU8 mb_buf;
        const fia::MaskU8* mb = nullptr;
        if (b_lbl) {
            mb_buf = fia::tools::labelsToMask(fia_r::deref_raw_handle<fia::LabelImageI32>(b, "fia_labels"), 0);
            mb = &mb_buf;
        } else {
            mb = &fia_r::deref_raw_handle<fia::MaskU8>(b, "fia_mask");
        }
        if (la.width != mb->width || la.height != mb->height) {
            Rcpp::stop("Dimension mismatch in fia_mask_%s: (%dx%d) vs (%dx%d)",
                       op.c_str(), la.width, la.height, mb->width, mb->height);
        }
        if (op == "and") return fia_r::wrap_fia_labels(fia::tools::labelsAndMask(la, *mb));
        return fia_r::wrap_fia_labels(fia::tools::labelsSubtractMask(la, *mb));
    }

    // op == "or" or "xor" with a as fia_labels
    fia::LabelImageI32 lb_buf;
    const fia::LabelImageI32* lb = nullptr;
    if (b_lbl) {
        lb = &fia_r::deref_raw_handle<fia::LabelImageI32>(b, "fia_labels");
    } else {
        const auto& mb = fia_r::deref_raw_handle<fia::MaskU8>(b, "fia_mask");
        const int32_t new_id = std::max(1, la.num_labels + 1);
        lb_buf = fia::LabelImageI32(mb.width, mb.height, 0);
        for (size_t i = 0; i < mb.size(); ++i) {
            if (mb.data[i]) lb_buf.data[i] = new_id;
        }
        lb_buf.num_labels = new_id;
        lb = &lb_buf;
    }
    if (la.width != lb->width || la.height != lb->height) {
        Rcpp::stop("Dimension mismatch in fia_mask_%s: (%dx%d) vs (%dx%d)",
                   op.c_str(), la.width, la.height, lb->width, lb->height);
    }
    if (op == "or") return fia_r::wrap_fia_labels(fia::tools::labelsOrLabels(la, *lb));
    if (op == "xor") return fia_r::wrap_fia_labels(fia::tools::labelsXorLabels(la, *lb));
    Rcpp::stop("Unknown mask boolean op '%s'", op.c_str());
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_not(SEXP x) {
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_mask(fia::tools::maskNot(fia::tools::labelsToMask(lbl, 0)));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_mask(fia::tools::maskNot(m));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_distance_transform(SEXP x) {
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_image_f32(fia::tools::distanceTransformLabels(lbl), "m");
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_image_f32(fia::tools::distanceTransformMask(m), "m");
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_connected(SEXP x, bool eight_connected = true, int min_area = 1) {
    {
        std::string perr;
        if (!fia::tools::validate_labelConnectedComponents(min_area, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(
            fia::tools::labelConnectedComponents(fia::tools::labelsToMask(lbl, 0), eight_connected, min_area));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_labels(fia::tools::labelConnectedComponents(m, eight_connected, min_area));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_watershed_distance(SEXP x, int min_peak_distance = 5, double min_peak_height = 2.0,
                                      bool eight_connected = true) {
    {
        std::string perr;
        if (!fia::tools::validate_watershedDistanceLabels(min_peak_distance, static_cast<float>(min_peak_height), &perr)) {
            Rcpp::stop("%s", perr.c_str());
        }
    }
    if (Rf_inherits(x, "fia_labels")) {
        const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
        return fia_r::wrap_fia_labels(fia::tools::watershedDistanceLabels(
            fia::tools::labelsToMask(lbl, 0), min_peak_distance, static_cast<float>(min_peak_height), eight_connected));
    }
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    return fia_r::wrap_fia_labels(fia::tools::watershedDistanceLabels(
        m, min_peak_distance, static_cast<float>(min_peak_height), eight_connected));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_watershed_seeded(SEXP x, SEXP seeds, SEXP elevation = R_NilValue,
                                    bool invert_elevation = true, bool eight_connected = true) {
    fia::MaskU8 m_buf;
    const fia::MaskU8* m_ptr = nullptr;
    if (Rf_inherits(x, "fia_labels")) {
        m_buf = fia::tools::labelsToMask(fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels"), 0);
        m_ptr = &m_buf;
    } else {
        m_ptr = &fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
    }
    fia::LabelImageI32 s_buf;
    const fia::LabelImageI32* s_ptr = nullptr;
    if (Rf_inherits(seeds, "fia_mask")) {
        s_buf = fia::tools::labelConnectedComponents(
            fia_r::deref_raw_handle<fia::MaskU8>(seeds, "fia_mask"), eight_connected, 1);
        s_ptr = &s_buf;
    } else {
        s_ptr = &fia_r::deref_raw_handle<fia::LabelImageI32>(seeds, "fia_labels");
    }
    if (Rf_isNull(elevation)) {
        return fia_r::wrap_fia_labels(fia::tools::watershedSeededLabels(
            *m_ptr, *s_ptr, nullptr, invert_elevation, eight_connected));
    }
    auto eb = fia_r::borrow_image_f32(elevation, "fia_mask_watershed_seeded");
    return fia_r::wrap_fia_labels(fia::tools::watershedSeededLabels(
        *m_ptr, *s_ptr, &eb.ref(), invert_elevation, eight_connected));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_filter(SEXP x, Rcpp::IntegerVector keep_ids, bool relabel = false) {
    const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
    std::vector<int> ids(keep_ids.begin(), keep_ids.end());
    return fia_r::wrap_fia_labels(fia::tools::filterLabels(lbl, ids, relabel));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_relabel(SEXP x) {
    if (Rf_inherits(x, "fia_mask")) {
        const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
        return fia_r::wrap_fia_labels(fia::tools::labelConnectedComponents(m, true, 1));
    }
    const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
    return fia_r::wrap_fia_labels(fia::tools::relabelSequential(lbl));
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_to_binary(SEXP x, int label_id = 0) {
    if (Rf_inherits(x, "fia_mask")) {
        const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
        return fia_r::wrap_fia_mask(fia::MaskU8(m));
    }
    const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
    return fia_r::wrap_fia_mask(fia::tools::labelsToMask(lbl, label_id));
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_mask_to_rois(SEXP x, bool simplify = true) {
    if (Rf_inherits(x, "fia_mask")) {
        const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
        auto lbl = fia::tools::labelConnectedComponents(m, true, 1);
        return fia_r::rois_to_r(fia::tools::labelsToRois(lbl, simplify));
    }
    const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
    return fia_r::rois_to_r(fia::tools::labelsToRois(lbl, simplify));
}

// [[Rcpp::export]]
Rcpp::NumericVector rfia_cpp_mask_pixels(SEXP img, SEXP x, int label_id = 0) {
    auto b = fia_r::borrow_image_f32(img, "fia_mask_pixels");
    if (Rf_inherits(x, "fia_mask")) {
        const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(x, "fia_mask");
        return fia_r::vec_f32_to_r(fia::tools::extractMaskPixels(b.ref(), m));
    }
    const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(x, "fia_labels");
    return fia_r::vec_f32_to_r(fia::tools::extractMaskedPixels(b.ref(), lbl, label_id));
}

// --- Native C++17 Image Math Bridges (called by polymorphic R/math_ops.R) ---

// [[Rcpp::export]]
Rcpp::NumericVector rfia_cpp_image_minmax(SEXP img) {
    auto b = fia_r::borrow_image_f32(img, "fia_math_gamma");
    const auto& im = b.ref();
    float lo = std::numeric_limits<float>::infinity();
    float hi = -std::numeric_limits<float>::infinity();
    for (float v : im.data) {
        if (std::isfinite(v)) {
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
    }
    if (!std::isfinite(lo)) { lo = 0.0f; hi = 0.0f; }
    return Rcpp::NumericVector::create(Rcpp::Named("min") = static_cast<double>(lo),
                                       Rcpp::Named("max") = static_cast<double>(hi));
}

// [[Rcpp::export]]
SEXP rfia_cpp_math_binary_scalar(SEXP img, std::string op, double value, double param2 = 0.0) {
    auto b = fia_r::borrow_image_f32(img, ("fia_math_" + op).c_str());
    const float val = static_cast<float>(value);
    const float p2 = static_cast<float>(param2);
    fia::ImageF32 out;
    if (op == "add") out = fia::tools::mathAddScalar(b.ref(), val);
    else if (op == "subtract") out = fia::tools::mathSubtractScalar(b.ref(), val);
    else if (op == "multiply") out = fia::tools::mathMultiplyScalar(b.ref(), val);
    else if (op == "divide") out = fia::tools::mathDivideScalar(b.ref(), val, p2);
    else if (op == "min") out = fia::tools::mathMinScalar(b.ref(), val);
    else if (op == "max") out = fia::tools::mathMaxScalar(b.ref(), val);
    else if (op == "average") out = fia::tools::mathAverageScalar(b.ref(), val);
    else if (op == "difference") out = fia::tools::mathDifferenceScalar(b.ref(), val);
    else if (op == "clamp") out = fia::tools::mathClamp(b.ref(), val, p2);
    else Rcpp::stop("Unknown math binary scalar op '%s'", op.c_str());
    return fia_r::wrap_fia_image_f32(std::move(out), "m");
}

// [[Rcpp::export]]
SEXP rfia_cpp_math_binary_image(SEXP a, SEXP b, std::string op, double param2 = 0.0) {
    auto ba = fia_r::borrow_image_f32(a, ("fia_math_" + op).c_str());
    auto bb = fia_r::borrow_image_f32(b, ("fia_math_" + op).c_str());
    if (ba.ref().width != bb.ref().width || ba.ref().height != bb.ref().height) {
        Rcpp::stop("Dimension mismatch in fia_math_%s: (%dx%d) vs (%dx%d)",
                   op.c_str(), ba.ref().width, ba.ref().height, bb.ref().width, bb.ref().height);
    }
    const float p2 = static_cast<float>(param2);
    fia::ImageF32 out;
    if (op == "add") out = fia::tools::mathAddImage(ba.ref(), bb.ref());
    else if (op == "subtract") out = fia::tools::mathSubtractImage(ba.ref(), bb.ref());
    else if (op == "multiply") out = fia::tools::mathMultiplyImage(ba.ref(), bb.ref());
    else if (op == "divide") out = fia::tools::mathDivideImage(ba.ref(), bb.ref(), p2);
    else if (op == "min") out = fia::tools::mathMinImage(ba.ref(), bb.ref());
    else if (op == "max") out = fia::tools::mathMaxImage(ba.ref(), bb.ref());
    else if (op == "average") out = fia::tools::mathAverageImage(ba.ref(), bb.ref());
    else if (op == "difference") out = fia::tools::mathDifferenceImage(ba.ref(), bb.ref());
    else Rcpp::stop("Unknown math binary image op '%s'", op.c_str());
    return fia_r::wrap_fia_image_f32(std::move(out), "m");
}

// [[Rcpp::export]]
SEXP rfia_cpp_math_unary(SEXP img, std::string op, double param1 = 0.0, double param2 = 0.0, double param3 = 0.0) {
    auto b = fia_r::borrow_image_f32(img, ("fia_math_" + op).c_str());
    fia::ImageF32 out;
    if (op == "abs") out = fia::tools::mathAbs(b.ref());
    else if (op == "gamma") {
        std::string perr;
        if (!fia::tools::validate_mathGamma(static_cast<float>(param1), &perr)) Rcpp::stop("%s", perr.c_str());
        const float lo = R_IsNA(param2) || !std::isfinite(param2)
            ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(param2);
        const float hi = R_IsNA(param3) || !std::isfinite(param3)
            ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(param3);
        out = fia::tools::mathGamma(b.ref(), static_cast<float>(param1), lo, hi);
    }
    else if (op == "exp") out = fia::tools::mathExp(b.ref());
    else if (op == "log") {
        std::string perr;
        if (!fia::tools::validate_mathLog(static_cast<float>(param1), &perr)) Rcpp::stop("%s", perr.c_str());
        out = fia::tools::mathLog(b.ref(), static_cast<float>(param1));
    }
    else if (op == "square") out = fia::tools::mathSquare(b.ref());
    else if (op == "sqrt") out = fia::tools::mathSqrt(b.ref());
    else if (op == "reciprocal") out = fia::tools::mathReciprocal(b.ref(), static_cast<float>(param1));
    else if (op == "pow") out = fia::tools::mathPow(b.ref(), static_cast<float>(param1));
    else Rcpp::stop("Unknown math unary op '%s'", op.c_str());
    return fia_r::wrap_fia_image_f32(std::move(out), "m");
}

// [[Rcpp::export]]
SEXP rfia_cpp_math_set_scalar(SEXP img, double value, SEXP mask = R_NilValue, bool invert = false) {
    auto b = fia_r::borrow_image_f32(img, "fia_math_set");
    if (Rf_isNull(mask)) {
        return fia_r::wrap_fia_image_f32(
            fia::tools::mathSetScalar(b.ref(), static_cast<float>(value), nullptr, invert), "m");
    }
    fia::MaskU8 mbuf;
    const fia::MaskU8* mptr = nullptr;
    if (Rf_inherits(mask, "fia_labels")) {
        mbuf = fia::tools::labelsToMask(fia_r::deref_raw_handle<fia::LabelImageI32>(mask, "fia_labels"), 0);
        mptr = &mbuf;
    } else {
        mptr = &fia_r::deref_raw_handle<fia::MaskU8>(mask, "fia_mask");
    }
    if (mptr->width != b.ref().width || mptr->height != b.ref().height) {
        Rcpp::stop("Dimension mismatch in fia_math_set: image (%dx%d) vs mask (%dx%d)",
                   b.ref().width, b.ref().height, mptr->width, mptr->height);
    }
    return fia_r::wrap_fia_image_f32(
        fia::tools::mathSetScalar(b.ref(), static_cast<float>(value), mptr, invert), "m");
}

// [[Rcpp::export]]
SEXP rfia_cpp_math_set_image(SEXP img, SEXP src, SEXP mask = R_NilValue, bool invert = false) {
    auto b = fia_r::borrow_image_f32(img, "fia_math_set");
    auto s = fia_r::borrow_image_f32(src, "fia_math_set");
    if (b.ref().width != s.ref().width || b.ref().height != s.ref().height) {
        Rcpp::stop("Dimension mismatch in fia_math_set: image (%dx%d) vs value (%dx%d)",
                   b.ref().width, b.ref().height, s.ref().width, s.ref().height);
    }
    if (Rf_isNull(mask)) {
        return fia_r::wrap_fia_image_f32(
            fia::tools::mathSetImage(b.ref(), s.ref(), nullptr, invert), "m");
    }
    fia::MaskU8 mbuf;
    const fia::MaskU8* mptr = nullptr;
    if (Rf_inherits(mask, "fia_labels")) {
        mbuf = fia::tools::labelsToMask(fia_r::deref_raw_handle<fia::LabelImageI32>(mask, "fia_labels"), 0);
        mptr = &mbuf;
    } else {
        mptr = &fia_r::deref_raw_handle<fia::MaskU8>(mask, "fia_mask");
    }
    if (mptr->width != b.ref().width || mptr->height != b.ref().height) {
        Rcpp::stop("Dimension mismatch in fia_math_set: image (%dx%d) vs mask (%dx%d)",
                   b.ref().width, b.ref().height, mptr->width, mptr->height);
    }
    return fia_r::wrap_fia_image_f32(
        fia::tools::mathSetImage(b.ref(), s.ref(), mptr, invert), "m");
}

// [[Rcpp::export]]
SEXP rfia_cpp_math_adjust(SEXP img, double old_min, double old_max,
                          double new_min, double new_max, double gamma, bool clip) {
    {
        std::string perr;
        if (!fia::tools::validate_mathAdjust(static_cast<float>(gamma), &perr)) Rcpp::stop("%s", perr.c_str());
    }
    auto b = fia_r::borrow_image_f32(img, "fia_math_adjust");
    const float lo = (R_IsNA(old_min) || !std::isfinite(old_min))
        ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(old_min);
    const float hi = (R_IsNA(old_max) || !std::isfinite(old_max))
        ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(old_max);
    return fia_r::wrap_fia_image_f32(
        fia::tools::mathAdjust(b.ref(), lo, hi,
                               static_cast<float>(new_min), static_cast<float>(new_max),
                               static_cast<float>(gamma), clip), "m");
}

// [[Rcpp::export]]
Rcpp::NumericMatrix rfia_cpp_measure_quantile_means(SEXP img, SEXP labels,
                                                    Rcpp::NumericVector lo_vec,
                                                    Rcpp::NumericVector hi_vec,
                                                    int threads = 0) {
    auto b = fia_r::borrow_image_f32(img, "fia_measure_regions");
    const R_xlen_t nr = std::min(lo_vec.size(), hi_vec.size());
    std::vector<fia::tools::QuantileRange> ranges;
    ranges.reserve(static_cast<size_t>(nr));
    for (R_xlen_t i = 0; i < nr; ++i) {
        fia::tools::QuantileRange qr{static_cast<float>(lo_vec[i]), static_cast<float>(hi_vec[i])};
        std::string perr;
        if (!fia::tools::validate(qr, &perr)) Rcpp::stop("%s", perr.c_str());
        ranges.push_back(qr);
    }
    {
        std::string perr;
        if (!fia::tools::validate_computeRegionQuantileMeans(threads, &perr)) Rcpp::stop("%s", perr.c_str());
    }
    fia::LabelImageI32 empty_lbl;
    const fia::LabelImageI32& lbl = Rf_isNull(labels)
        ? empty_lbl
        : fia_r::deref_raw_handle<fia::LabelImageI32>(labels, "fia_labels");
    auto res = fia::tools::computeRegionQuantileMeans(b.ref(), lbl, ranges, threads);
    const R_xlen_t n_rows = static_cast<R_xlen_t>(res.size());
    Rcpp::NumericMatrix out(n_rows, nr);
    for (R_xlen_t r = 0; r < n_rows; ++r) {
        for (R_xlen_t c = 0; c < nr; ++c) {
            out(r, c) = static_cast<double>(res[static_cast<size_t>(r)][static_cast<size_t>(c)]);
        }
    }
    return out;
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_filter_weighted_mean(SEXP img,
                                         std::string operation = "subtract",
                                         double mean_radius = 50.0,
                                         double var_radius = 2.0,
                                         double sub_scale = 2.0,
                                         double thresh_scale = 0.75,
                                         double nominal = 0.0,
                                         double threshold_sigma = 0.0,
                                         double darkfield = 0.0,
                                         double mean_outer_radius = 0.0,
                                         bool filter_sd_zeros = true,
                                         SEXP custom_weights = R_NilValue,
                                         SEXP flat_field = R_NilValue,
                                         bool invert_mask = false) {
    auto b = fia_r::borrow_image_f32(img, "fia_filter_weighted_mean");
    const auto op = fia_r::weighted_mean_op_from_string(operation);
    {
        std::string perr;
        if (!fia::tools::validate_weightedMeanFilter(
                static_cast<float>(mean_radius),
                static_cast<float>(var_radius),
                static_cast<float>(sub_scale),
                static_cast<float>(thresh_scale),
                static_cast<float>(mean_outer_radius),
                &perr)) {
            Rcpp::stop("fia_filter_weighted_mean: %s", perr.c_str());
        }
    }
    std::unique_ptr<fia_r::ImageF32Borrow> bw;
    fia::ImageF32 owned_mask_weights;
    const fia::ImageF32* custom_w_ptr = nullptr;
    if (!Rf_isNull(custom_weights)) {
        if (Rf_inherits(custom_weights, "fia_mask") || Rf_inherits(custom_weights, "fia_labels")) {
            const int w = b.ref().width;
            const int h = b.ref().height;
            const float bg_w = 1.0f;
            const float fg_w = 1e-7f;
            owned_mask_weights = fia::ImageF32(w, h, bg_w);
            if (Rf_inherits(custom_weights, "fia_mask")) {
                const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(custom_weights, "fia_mask");
                if (m.width != w || m.height != h) {
                    Rcpp::stop("Dimension mismatch in fia_filter_weighted_mean: image (%dx%d) vs mask (%dx%d)",
                               w, h, m.width, m.height);
                }
                for (size_t i = 0; i < owned_mask_weights.size(); ++i) {
                    const bool hit = (m.data[i] != 0);
                    owned_mask_weights.data[i] = (invert_mask ? hit : !hit) ? bg_w : fg_w;
                }
            } else {
                const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(custom_weights, "fia_labels");
                if (lbl.width != w || lbl.height != h) {
                    Rcpp::stop("Dimension mismatch in fia_filter_weighted_mean: image (%dx%d) vs labels (%dx%d)",
                               w, h, lbl.width, lbl.height);
                }
                for (size_t i = 0; i < owned_mask_weights.size(); ++i) {
                    const bool hit = (lbl.data[i] > 0);
                    owned_mask_weights.data[i] = (invert_mask ? hit : !hit) ? bg_w : fg_w;
                }
            }
            custom_w_ptr = &owned_mask_weights;
        } else {
            bw = std::make_unique<fia_r::ImageF32Borrow>(
                fia_r::borrow_image_f32(custom_weights, "fia_filter_weighted_mean"));
            custom_w_ptr = &bw->ref();
        }
    }
    std::unique_ptr<fia_r::ImageF32Borrow> bff;
    if (!Rf_isNull(flat_field)) {
        bff = std::make_unique<fia_r::ImageF32Borrow>(
            fia_r::borrow_image_f32(flat_field, "fia_filter_weighted_mean"));
    }
    auto res = fia::tools::weightedMeanFilter(
        b.ref(),
        op,
        static_cast<float>(mean_radius),
        static_cast<float>(var_radius),
        static_cast<float>(sub_scale),
        static_cast<float>(thresh_scale),
        static_cast<float>(nominal),
        static_cast<float>(threshold_sigma),
        static_cast<float>(darkfield),
        static_cast<float>(mean_outer_radius),
        filter_sd_zeros,
        custom_w_ptr,
        bff ? &bff->ref() : nullptr);
    Rcpp::List out = Rcpp::List::create(
        Rcpp::Named("image") = res.image.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_image_f32(std::move(res.image), "m")),
        Rcpp::Named("background") = res.background.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_image_f32(std::move(res.background), "m")),
        Rcpp::Named("snr") = res.snr.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_image_f32(std::move(res.snr), "m")),
        Rcpp::Named("mask") = res.mask.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_mask(std::move(res.mask))),
        Rcpp::Named("var_weights") = res.var_weights.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_image_f32(std::move(res.var_weights), "m"))
    );
    out.attr("class") = Rcpp::CharacterVector::create("fia_weighted_mean_result", "fia_result", "list");
    return out;
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_filter_tie_phase(SEXP lo, SEXP hi, SEXP mid = R_NilValue, SEXP cfg = R_NilValue) {
    auto blo = fia_r::borrow_image_f32(lo, "fia_filter_tie_phase");
    auto bhi = fia_r::borrow_image_f32(hi, "fia_filter_tie_phase");
    std::unique_ptr<fia_r::ImageF32Borrow> bmid;
    if (!Rf_isNull(mid)) {
        bmid = std::make_unique<fia_r::ImageF32Borrow>(
            fia_r::borrow_image_f32(mid, "fia_filter_tie_phase"));
    }
    const auto c = fia_r::tie_config_from_r(cfg);
    auto res = fia::tools::computeTiePhase(blo.ref(), bhi.ref(), bmid ? &bmid->ref() : nullptr, c);
    Rcpp::List out = Rcpp::List::create(
        Rcpp::Named("phase") = res.phase.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_image_f32(std::move(res.phase), "m")),
        Rcpp::Named("background") = res.background.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_image_f32(std::move(res.background), "m")),
        Rcpp::Named("bg_mask") = res.bg_mask.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_mask(std::move(res.bg_mask))),
        Rcpp::Named("var_weights") = res.var_weights.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_image_f32(std::move(res.var_weights), "m")),
        Rcpp::Named("var_mask") = res.var_mask.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_mask(std::move(res.var_mask))),
        Rcpp::Named("rbf_mask") = res.rbf_mask.empty() ? R_NilValue : Rcpp::wrap(fia_r::wrap_fia_mask(std::move(res.rbf_mask)))
    );
    out.attr("class") = Rcpp::CharacterVector::create("fia_tie_result", "fia_result", "list");
    return out;
}

// --- Stateful LfaComputer ---

//' Create a Stateful C++ `LfaComputer` Instance
//' @return A `fia_lfa_computer` C++ handle.
// [[Rcpp::export]]
SEXP fia_lfa_create() {
    fia::computers::LfaComputer comp;
    return fia_r::wrap_raw_handle<fia::computers::LfaComputer>(std::move(comp), "fia_lfa_computer");
}

//' Hot-Reload JSON Configuration into an `LfaComputer`
//' @param comp A `fia_lfa_computer` handle.
//' @param json_config JSON configuration string (e.g., `fia_to_json(list(channel = "G"))`).
//' @return Logical `TRUE` on success (raises an R error on invalid config).
// [[Rcpp::export]]
bool fia_lfa_configure(SEXP comp, std::string json_config) {
    auto& c = fia_r::deref_raw_handle_mut<fia::computers::LfaComputer>(comp, "fia_lfa_computer");
    std::string err;
    if (!c.configure(json_config, err)) {
        Rcpp::stop("LfaComputer configure error: %s", err.c_str());
    }
    return true;
}

//' Reset Temporal Tracking and Burst Buffer State on an `LfaComputer`
//' @param comp A `fia_lfa_computer` handle.
// [[Rcpp::export]]
void fia_lfa_reset(SEXP comp) {
    auto& c = fia_r::deref_raw_handle_mut<fia::computers::LfaComputer>(comp, "fia_lfa_computer");
    c.reset();
}

namespace {

Rcpp::List packetToCurrencyList(const fia::ResultPacket& pkt) {
    // Convert overlays -> fia_roi_set!
    Rcpp::List overlays(pkt.overlays.size());
    for (size_t i = 0; i < pkt.overlays.size(); ++i) {
        const auto& ov = pkt.overlays[i];
        fia::tools::Roi r;
        r.id = static_cast<int>(i + 1);
        r.role = ov.role;
        r.label = ov.label;
        r.color_hex = ov.color_hex;
        r.dashed = ov.dashed;
        switch (ov.kind) {
            case fia::OverlayPrimitive::Kind::Line:
                r.kind = fia::tools::RoiKind::Line;
                if (ov.coords.size() >= 4) {
                    r.points = {{ov.coords[0], ov.coords[1]}, {ov.coords[2], ov.coords[3]}};
                }
                break;
            case fia::OverlayPrimitive::Kind::Rect:
                r.kind = fia::tools::RoiKind::Rect;
                if (ov.coords.size() >= 4) {
                    r.x = ov.coords[0]; r.y = ov.coords[1];
                    r.width = ov.coords[2]; r.height = ov.coords[3];
                }
                break;
            case fia::OverlayPrimitive::Kind::Circle:
                r.kind = fia::tools::RoiKind::Circle;
                if (ov.coords.size() >= 3) {
                    r.x = ov.coords[0]; r.y = ov.coords[1]; r.rx = ov.coords[2];
                }
                break;
            case fia::OverlayPrimitive::Kind::Point:
            case fia::OverlayPrimitive::Kind::Text:
                r.kind = fia::tools::RoiKind::Point;
                if (ov.coords.size() >= 2) {
                    r.x = ov.coords[0]; r.y = ov.coords[1];
                }
                break;
            case fia::OverlayPrimitive::Kind::Polyline:
                r.kind = fia::tools::RoiKind::Polyline;
                for (size_t k = 0; k + 1 < ov.coords.size(); k += 2) {
                    r.points.push_back({ov.coords[k], ov.coords[k + 1]});
                }
                break;
            case fia::OverlayPrimitive::Kind::Polygon:
            default:
                r.kind = fia::tools::RoiKind::Polygon;
                for (size_t k = 0; k + 1 < ov.coords.size(); k += 2) {
                    r.points.push_back({ov.coords[k], ov.coords[k + 1]});
                }
                break;
        }
        overlays[static_cast<R_xlen_t>(i)] = fia_r::roi_to_r(r);
    }
    overlays.attr("class") = Rcpp::CharacterVector::create("fia_roi_set", "list");

    // Convert NamedSeries vectors -> named list (and data.table if all lengths match!)
    Rcpp::List vecs;
    bool all_same_len = !pkt.vectors.empty();
    size_t len0 = pkt.vectors.empty() ? 0 : pkt.vectors[0].values.size();
    for (const auto& s : pkt.vectors) {
        vecs[s.name] = fia_r::vec_f32_to_r(s.values);
        if (s.values.size() != len0) all_same_len = false;
    }
    Rcpp::RObject vec_obj = (all_same_len && len0 > 0)
        ? Rcpp::RObject(fia_r::as_data_table(vecs))
        : Rcpp::RObject(vecs);

    // Parse analyzer-specific data_json into native R list via jsonlite
    Rcpp::RObject data_obj = R_NilValue;
    if (!pkt.data_json.empty() && pkt.data_json != "null") {
        Rcpp::Environment ns = Rcpp::Environment::namespace_env("jsonlite");
        Rcpp::Function fromJSON = ns["fromJSON"];
        data_obj = fromJSON(pkt.data_json, Rcpp::Named("simplifyVector") = true);
    }

    Rcpp::List out = Rcpp::List::create(
        Rcpp::Named("meta") = Rcpp::List::create(
            Rcpp::Named("analyzer_id") = pkt.analyzer_id,
            Rcpp::Named("analyzer_version") = pkt.analyzer_version,
            Rcpp::Named("frame_index") = static_cast<double>(pkt.frame_index),
            Rcpp::Named("timestamp_ms") = pkt.timestamp_ms,
            Rcpp::Named("elapsed_ms") = pkt.elapsed_ms,
            Rcpp::Named("width") = pkt.width,
            Rcpp::Named("height") = pkt.height
        ),
        Rcpp::Named("status") = Rcpp::List::create(
            Rcpp::Named("state") = std::string(fia::statusStateToString(pkt.status.state)),
            Rcpp::Named("ok") = pkt.status.ok,
            Rcpp::Named("stable") = pkt.status.stable,
            Rcpp::Named("confidence") = static_cast<double>(pkt.status.confidence),
            Rcpp::Named("codes") = pkt.status.codes,
            Rcpp::Named("message") = pkt.status.message
        ),
        Rcpp::Named("data") = data_obj,
        Rcpp::Named("overlays") = overlays,
        Rcpp::Named("vectors") = vec_obj,
        Rcpp::Named("json") = fia::toJson(pkt, fia::VectorSerializeMode::None)
    );
    out.attr("class") = Rcpp::CharacterVector::create("fia_result_packet", "list");
    return out;
}

} // namespace

//' Analyze One Frame with `LfaComputer`, Returning a 5-Currency Result Packet
//' @param comp A `fia_lfa_computer` handle.
//' @param frame A `fia_image` (color RGB/RGBA or 1-channel).
//' @param frame_index Optional frame index (default 0).
//' @param timestamp_ms Optional timestamp in ms (default 0).
//' @return Named list (`fia_result_packet`) with `meta`, `status`, `data`, `overlays` (`fia_roi_set`), `vectors` (`data.table`), and `json`.
// [[Rcpp::export]]
Rcpp::List fia_lfa_compute(SEXP comp, SEXP frame, int frame_index = 0, double timestamp_ms = 0.0) {
    auto& c = fia_r::deref_raw_handle_mut<fia::computers::LfaComputer>(comp, "fia_lfa_computer");
    auto vb = fia_r::borrow_image_view(frame, "fia_lfa_compute");
    fia::FrameMeta meta;
    meta.frame_index = static_cast<uint64_t>(frame_index);
    meta.timestamp_ms = timestamp_ms;
    return packetToCurrencyList(c.compute(vb.view, meta));
}

//' Quantify the Pose-Registered Burst Average Buffered in `LfaComputer`
//' @param comp A `fia_lfa_computer` handle.
//' @param max_frames Maximum frames to aggregate (`<= 0` uses all buffered frames).
//' @return A `fia_result_packet` list.
// [[Rcpp::export]]
Rcpp::List fia_lfa_compute_burst(SEXP comp, int max_frames = 0) {
    auto& c = fia_r::deref_raw_handle_mut<fia::computers::LfaComputer>(comp, "fia_lfa_computer");
    return packetToCurrencyList(c.computeRegisteredBurstAverage(max_frames));
}

//' Return Number of Sharp Registered Frames Currently Buffered in `LfaComputer`
//' @param comp A `fia_lfa_computer` handle.
//' @return Integer count.
// [[Rcpp::export]]
int fia_lfa_burst_frame_count(SEXP comp) {
    const auto& c = fia_r::deref_raw_handle<fia::computers::LfaComputer>(comp, "fia_lfa_computer");
    return c.bufferedBurstFrames();
}

// ============================================================================
// Annular Radon, Concurrent Radial-Divider Alignment & Symmetry Suite
// ============================================================================

namespace {

const fia::MaskU8* resolve_opt_mask(SEXP mask, fia::MaskU8& tmp_buf) {
    if (Rf_isNull(mask)) return nullptr;
    if (Rf_inherits(mask, "fia_mask")) {
        return &fia_r::deref_raw_handle<fia::MaskU8>(mask, "fia_mask");
    }
    if (Rf_inherits(mask, "fia_labels")) {
        tmp_buf = fia::tools::labelsToMask(
            fia_r::deref_raw_handle<fia::LabelImageI32>(mask, "fia_labels"), 0);
        return &tmp_buf;
    }
    Rcpp::stop("Expected `fia_mask`, `fia_labels`, or NULL for mask argument.");
}

} // namespace

// [[Rcpp::export]]
Rcpp::List rfia_cpp_radon_transform(SEXP img,
                                    SEXP center,
                                    double angle_start_deg = 0.0,
                                    double angle_end_deg = 180.0,
                                    double angle_step_deg = 1.0,
                                    double rho_min = -40.0,
                                    double rho_max = 40.0,
                                    double rho_step = 1.0,
                                    double r_min = 0.0,
                                    double r_max = 0.0,
                                    double sample_step_px = 1.0,
                                    std::string reduction = "mean",
                                    SEXP mask = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_radon_transform");
    fia::MaskU8 m_buf;
    const fia::MaskU8* m_ptr = resolve_opt_mask(mask, m_buf);
    const fia::Point2f c = fia_r::point2f_from_r(center);
    const auto red = fia_r::radon_reduction_from_string(reduction);
    auto res = fia::tools::radonTransform(
        b.ref(), c,
        static_cast<float>(angle_start_deg), static_cast<float>(angle_end_deg), static_cast<float>(angle_step_deg),
        static_cast<float>(rho_min), static_cast<float>(rho_max), static_cast<float>(rho_step),
        static_cast<float>(r_min), static_cast<float>(r_max), static_cast<float>(sample_step_px),
        red, m_ptr);
    Rcpp::List out = fia_r::radon_result_to_r(res);
    out.attr("class") = Rcpp::CharacterVector::create("fia_radon_result", "fia_result", "list");
    return out;
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_radon_edge_transform(SEXP img,
                                         SEXP center,
                                         double angle_start_deg = 0.0,
                                         double angle_end_deg = 180.0,
                                         double angle_step_deg = 1.0,
                                         double rho_min = -40.0,
                                         double rho_max = 40.0,
                                         double rho_step = 1.0,
                                         double r_min = 0.0,
                                         double r_max = 0.0,
                                         double sample_step_px = 1.0,
                                         double grad_sigma = 1.2,
                                         double edge_saturation = 0.0,
                                         bool signed_grad = false,
                                         SEXP mask = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_radon_edge_transform");
    fia::MaskU8 m_buf;
    const fia::MaskU8* m_ptr = resolve_opt_mask(mask, m_buf);
    const fia::Point2f c = fia_r::point2f_from_r(center);
    auto res = fia::tools::radonEdgeTransform(
        b.ref(), c,
        static_cast<float>(angle_start_deg), static_cast<float>(angle_end_deg), static_cast<float>(angle_step_deg),
        static_cast<float>(rho_min), static_cast<float>(rho_max), static_cast<float>(rho_step),
        static_cast<float>(r_min), static_cast<float>(r_max), static_cast<float>(sample_step_px),
        static_cast<float>(grad_sigma), static_cast<float>(edge_saturation), signed_grad, m_ptr);
    Rcpp::List out = fia_r::radon_result_to_r(res);
    out.attr("class") = Rcpp::CharacterVector::create("fia_radon_result", "fia_result", "list");
    return out;
}

// [[Rcpp::export]]
SEXP rfia_cpp_radon_matched_filter(SEXP sinogram,
                                   double rho_step = 1.0,
                                   double width_px = 40.0,
                                   std::string kernel = "boxcar_core",
                                   double margin_px = 2.5,
                                   double flank_px = 8.0) {
    auto b = fia_r::borrow_image_f32(sinogram, "fia_radon_matched_filter");
    const auto k = fia_r::radon_kernel_kind_from_string(kernel);
    fia::ImageF32 out = fia::tools::radonMatchedFilter(
        b.ref(), static_cast<float>(rho_step), static_cast<float>(width_px),
        k, static_cast<float>(margin_px), static_cast<float>(flank_px));
    return fia_r::wrap_fia_image_f32(std::move(out), "m");
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_align_radial_dividers(SEXP wall_evidence,
                                          SEXP raw_img,
                                          SEXP center_prior,
                                          SEXP cfg = R_NilValue) {
    std::unique_ptr<fia_r::ImageF32Borrow> bw;
    std::unique_ptr<fia_r::ImageF32Borrow> br;
    if (!Rf_isNull(wall_evidence)) {
        bw = std::make_unique<fia_r::ImageF32Borrow>(
            fia_r::borrow_image_f32(wall_evidence, "fia_align_radial_dividers"));
    }
    if (!Rf_isNull(raw_img)) {
        br = std::make_unique<fia_r::ImageF32Borrow>(
            fia_r::borrow_image_f32(raw_img, "fia_align_radial_dividers"));
    }
    if (!bw && !br) {
        Rcpp::stop("fia_align_radial_dividers(): at least one of `wall_evidence` or `raw_img` must be provided.");
    }
    const fia::ImageF32 empty_img;
    const fia::Point2f c = fia_r::point2f_from_r(center_prior);
    const auto c_cfg = fia_r::radial_divider_config_from_r(cfg);
    auto res = fia::tools::alignRadialDividers(
        bw ? bw->ref() : empty_img,
        br ? &br->ref() : nullptr,
        c, c_cfg);
    Rcpp::List out = fia_r::radial_divider_result_to_r(res);
    out["divider_rois"] = fia_r::rois_to_r(res.divider_rois);
    out.attr("class") = Rcpp::CharacterVector::create("fia_radial_divider_result", "fia_result", "list");
    return out;
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_build_sector_wells(int width,
                                       int height,
                                       SEXP outer_center,
                                       double outer_radius,
                                       SEXP divider_center,
                                       double angle_deg,
                                       SEXP cfg = R_NilValue) {
    const fia::Point2f oc = fia_r::point2f_from_r(outer_center);
    const fia::Point2f dc = fia_r::point2f_from_r(divider_center);
    const auto c_cfg = fia_r::sector_wells_config_from_r(cfg);
    auto res = fia::tools::buildSectorWells(
        width, height, oc, static_cast<float>(outer_radius), dc, static_cast<float>(angle_deg), c_cfg);
    Rcpp::List out = fia_r::sector_wells_result_to_r(res);
    out["well_rois"] = fia_r::rois_to_r(res.well_rois);
    out["divider_rois"] = fia_r::rois_to_r(res.divider_rois);
    out.attr("class") = Rcpp::CharacterVector::create("fia_sector_wells_result", "fia_result", "list");
    return out;
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_symmetry_harmonics(SEXP img = R_NilValue,
                                       SEXP mask = R_NilValue,
                                       SEXP center = R_NilValue,
                                       int max_fold = 6,
                                       double r_min = 0.0,
                                       double r_max = 0.0,
                                       std::string baseline_mode = "min",
                                       double radial_power = 0.0) {
    std::unique_ptr<fia_r::ImageF32Borrow> bi;
    if (!Rf_isNull(img)) {
        bi = std::make_unique<fia_r::ImageF32Borrow>(
            fia_r::borrow_image_f32(img, "fia_symmetry_harmonics"));
    }
    fia::MaskU8 m_buf;
    const fia::MaskU8* m_ptr = resolve_opt_mask(mask, m_buf);
    const bool use_c = !Rf_isNull(center);
    const fia::Point2f c = use_c ? fia_r::point2f_from_r(center) : fia::Point2f{0.0f, 0.0f};
    const auto bm = fia_r::harmonic_baseline_mode_from_string(baseline_mode);
    auto res = fia::tools::computeAngularHarmonics(
        bi ? &bi->ref() : nullptr, m_ptr, c, use_c, max_fold,
        static_cast<float>(r_min), static_cast<float>(r_max), bm, static_cast<float>(radial_power));
    Rcpp::List out = fia_r::angular_harmonics_result_to_r(res);
    out["folds"] = fia_r::vec_angular_harmonic_row_to_dt(res.folds);
    out.attr("class") = Rcpp::CharacterVector::create("fia_symmetry_harmonics_result", "fia_result", "list");
    return out;
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_symmetry_reflection(SEXP img,
                                        Rcpp::NumericVector angles_deg,
                                        SEXP center = R_NilValue,
                                        SEXP mask = R_NilValue,
                                        double r_min = 0.0,
                                        double r_max = 0.0,
                                        std::string metric = "spearman",
                                        bool paired_inside_only = false,
                                        SEXP weights = R_NilValue) {
    auto bi = fia_r::borrow_image_f32(img, "fia_symmetry_reflection");
    fia::MaskU8 m_buf;
    const fia::MaskU8* m_ptr = resolve_opt_mask(mask, m_buf);
    std::unique_ptr<fia_r::ImageF32Borrow> bw;
    if (!Rf_isNull(weights)) {
        bw = std::make_unique<fia_r::ImageF32Borrow>(
            fia_r::borrow_image_f32(weights, "fia_symmetry_reflection"));
    }
    const bool use_c = !Rf_isNull(center);
    const fia::Point2f c = use_c ? fia_r::point2f_from_r(center) : fia::Point2f{0.0f, 0.0f};
    std::vector<float> angs;
    angs.reserve(static_cast<size_t>(angles_deg.size()));
    for (R_xlen_t i = 0; i < angles_deg.size(); ++i) angs.push_back(static_cast<float>(angles_deg[i]));
    const auto met = fia_r::symmetry_metric_from_string(metric);
    auto res = fia::tools::computeReflectionSymmetry(
        bi.ref(), angs, c, use_c, m_ptr, static_cast<float>(r_min), static_cast<float>(r_max),
        met, paired_inside_only, bw ? &bw->ref() : nullptr);
    Rcpp::List out = fia_r::reflection_symmetry_result_to_r(res);
    out["axes"] = fia_r::vec_reflection_axis_row_to_dt(res.axes);
    out.attr("class") = Rcpp::CharacterVector::create("fia_symmetry_reflection_result", "fia_result", "list");
    return out;
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_symmetry_rotational(SEXP img,
                                        Rcpp::IntegerVector folds,
                                        SEXP center = R_NilValue,
                                        SEXP mask = R_NilValue,
                                        double r_min = 0.0,
                                        double r_max = 0.0,
                                        std::string metric = "spearman",
                                        SEXP weights = R_NilValue) {
    auto bi = fia_r::borrow_image_f32(img, "fia_symmetry_rotational");
    fia::MaskU8 m_buf;
    const fia::MaskU8* m_ptr = resolve_opt_mask(mask, m_buf);
    std::unique_ptr<fia_r::ImageF32Borrow> bw;
    if (!Rf_isNull(weights)) {
        bw = std::make_unique<fia_r::ImageF32Borrow>(
            fia_r::borrow_image_f32(weights, "fia_symmetry_rotational"));
    }
    const bool use_c = !Rf_isNull(center);
    const fia::Point2f c = use_c ? fia_r::point2f_from_r(center) : fia::Point2f{0.0f, 0.0f};
    std::vector<int> flist;
    flist.reserve(static_cast<size_t>(folds.size()));
    for (R_xlen_t i = 0; i < folds.size(); ++i) flist.push_back(folds[i]);
    const auto met = fia_r::symmetry_metric_from_string(metric);
    auto rows = fia::tools::computeRotationalSymmetry(
        bi.ref(), flist, c, use_c, m_ptr, static_cast<float>(r_min), static_cast<float>(r_max),
        met, bw ? &bw->ref() : nullptr);
    return fia_r::vec_rotational_fold_row_to_dt(rows);
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_symmetry_features(SEXP img,
                                      SEXP mask = R_NilValue,
                                      SEXP center = R_NilValue,
                                      int max_fold = 6,
                                      double r_min = 0.0,
                                      double r_max = 0.0,
                                      std::string metric = "spearman",
                                      std::string baseline_mode = "min",
                                      bool paired_inside_only = false) {
    auto bi = fia_r::borrow_image_f32(img, "fia_symmetry_features");
    fia::MaskU8 m_buf;
    const fia::MaskU8* m_ptr = resolve_opt_mask(mask, m_buf);
    const bool use_c = !Rf_isNull(center);
    const fia::Point2f c = use_c ? fia_r::point2f_from_r(center) : fia::Point2f{0.0f, 0.0f};
    const auto met = fia_r::symmetry_metric_from_string(metric);
    const auto bm = fia_r::harmonic_baseline_mode_from_string(baseline_mode);
    auto res = fia::tools::computeSymmetryFeatures(
        bi.ref(), m_ptr, c, use_c, max_fold, static_cast<float>(r_min), static_cast<float>(r_max),
        met, bm, paired_inside_only);
    Rcpp::List out = fia_r::symmetry_features_result_to_r(res);
    out["harmonics"] = fia_r::vec_angular_harmonic_row_to_dt(res.harmonics);
    out["axis_corrs"] = fia_r::vec_symmetry_axis_corr_row_to_dt(res.axis_corrs);
    out.attr("class") = Rcpp::CharacterVector::create("fia_symmetry_features_result", "fia_result", "list");
    return out;
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_radial_localization(SEXP img,
                                        SEXP labels,
                                        SEXP center = R_NilValue,
                                        bool subtract_min = true) {
    auto bi = fia_r::borrow_image_f32(img, "fia_radial_localization");
    fia::LabelImageI32 lbl_buf;
    const fia::LabelImageI32* lbl_ptr = nullptr;
    if (Rf_inherits(labels, "fia_labels")) {
        lbl_ptr = &fia_r::deref_raw_handle<fia::LabelImageI32>(labels, "fia_labels");
    } else if (Rf_inherits(labels, "fia_mask")) {
        const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(labels, "fia_mask");
        lbl_buf = fia::LabelImageI32(m.width, m.height, 0);
        for (size_t i = 0; i < m.size(); ++i) lbl_buf.data[i] = m.data[i] ? 1 : 0;
        lbl_ptr = &lbl_buf;
    } else {
        Rcpp::stop("fia_radial_localization(): `labels` must be a `fia_labels` or `fia_mask`.");
    }
    const bool use_c = !Rf_isNull(center);
    const fia::Point2f c = use_c ? fia_r::point2f_from_r(center) : fia::Point2f{0.0f, 0.0f};
    auto rows = fia::tools::computeRadialLocalization(bi.ref(), *lbl_ptr, c, use_c, subtract_min);
    return fia_r::vec_radial_localization_row_to_dt(rows);
}

// [[Rcpp::export]]
SEXP rfia_cpp_mask_from_matrix(Rcpp::NumericMatrix mat) {
    const int h = mat.nrow();
    const int w = mat.ncol();
    fia::MaskU8 m(w, h, 0);
    for (int y = 0; y < h; ++y) {
        uint8_t* dst = m.row(y);
        for (int x = 0; x < w; ++x) {
            const double v = mat(y, x);
            dst[x] = (Rcpp::NumericMatrix::is_na(v) || v == 0.0) ? 0 : 1;
        }
    }
    return fia_r::wrap_fia_mask(std::move(m));
}

// [[Rcpp::export]]
SEXP rfia_cpp_labels_from_matrix(Rcpp::IntegerMatrix mat) {
    const int h = mat.nrow();
    const int w = mat.ncol();
    fia::LabelImageI32 lbl(w, h, 0);
    for (int y = 0; y < h; ++y) {
        int32_t* dst = lbl.row(y);
        for (int x = 0; x < w; ++x) {
            const int v = mat(y, x);
            dst[x] = (v == NA_INTEGER || v < 0) ? 0 : static_cast<int32_t>(v);
        }
    }
    return fia_r::wrap_fia_labels(std::move(lbl));
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_wall_evidence_map(SEXP img,
                                      Rcpp::NumericVector center,
                                      double radius,
                                      Rcpp::List cfg_list) {
    if (center.size() < 2) {
        Rcpp::stop("fia_wall_evidence_map: `center` must have length 2.");
    }
    auto b = fia_r::borrow_image_f32(img, "fia_wall_evidence_map");
    fia::tools::WallEvidenceConfig cfg;
    auto has_num = [&](const char* k, float& dst) {
        if (!cfg_list.containsElementNamed(k)) return;
        SEXP v = cfg_list[k];
        if (!Rf_isNull(v) && Rf_isNumeric(v) && Rf_length(v) >= 1) {
            const double d = Rcpp::as<double>(v);
            if (std::isfinite(d)) dst = static_cast<float>(d);
        }
    };
    has_num("var_radius", cfg.var_radius);
    has_num("var_scale", cfg.var_scale);
    has_num("r_in_frac", cfg.r_in_frac);
    has_num("r_out_frac", cfg.r_out_frac);
    has_num("r_in", cfg.r_in_px);
    has_num("r_out", cfg.r_out_px);
    has_num("floor_mad_mult", cfg.floor_mad_mult);
    has_num("floor_soft_mad", cfg.floor_soft_mad);
    has_num("ext_gap_frac", cfg.ext_gap_frac);
    has_num("ext_width_frac", cfg.ext_width_frac);
    has_num("sd_outlier_k", cfg.sd_outlier_k);
    has_num("sd_min_rel_scale", cfg.sd_min_rel_scale);

    auto res = fia::tools::computeWallEvidenceMap(
        b.ref(),
        static_cast<float>(center[0]),
        static_cast<float>(center[1]),
        static_cast<float>(radius),
        cfg);

    Rcpp::List out = Rcpp::List::create(
        Rcpp::Named("wall_map") = fia_r::wrap_fia_image_f32(std::move(res.wall_map), "m"),
        Rcpp::Named("var_weights") = fia_r::wrap_fia_image_f32(std::move(res.var_weights), "m"),
        Rcpp::Named("above_bg") = fia_r::wrap_fia_image_f32(std::move(res.above_bg), "m"),
        Rcpp::Named("ext_mask") = fia_r::wrap_fia_mask(std::move(res.ext_mask)),
        Rcpp::Named("ext_median") = static_cast<double>(res.ext_median),
        Rcpp::Named("ext_mad") = static_cast<double>(res.ext_mad),
        Rcpp::Named("sd_mode") = static_cast<double>(res.sd_mode),
        Rcpp::Named("sd_scale") = static_cast<double>(res.sd_scale),
        Rcpp::Named("sd_source") = res.sd_source,
        Rcpp::Named("r_in_px") = static_cast<double>(res.r_in_px),
        Rcpp::Named("r_out_px") = static_cast<double>(res.r_out_px)
    );
    out.attr("class") = Rcpp::CharacterVector::create("fia_wall_evidence_result", "fia_result", "list");
    return out;
}

// [[Rcpp::export]]
Rcpp::List rfia_cpp_measure_focus(SEXP img,
                                  SEXP region = R_NilValue,
                                  SEXP noise_region = R_NilValue,
                                  double noise_radius = 1.5,
                                  double min_snr = 2.5) {
    auto b = fia_r::borrow_image_f32(img, "fia_measure_focus");
    std::string perr;
    if (!fia::tools::validate_measureFocus(static_cast<float>(noise_radius),
                                           static_cast<float>(min_snr), &perr)) {
        Rcpp::stop("%s", perr.c_str());
    }
    fia::MaskU8 reg_buf;
    fia::MaskU8 ns_buf;
    const fia::MaskU8* reg_ptr = resolve_opt_mask(region, reg_buf);
    const fia::MaskU8* ns_ptr = resolve_opt_mask(noise_region, ns_buf);

    auto res = fia::tools::measureFocus(
        b.ref(), reg_ptr, ns_ptr, static_cast<float>(noise_radius), static_cast<float>(min_snr));

    Rcpp::List out = Rcpp::List::create(
        Rcpp::Named("focus") = static_cast<double>(res.focus),
        Rcpp::Named("snr") = static_cast<double>(res.snr),
        Rcpp::Named("low_signal") = res.low_signal
    );
    out.attr("class") = Rcpp::CharacterVector::create("fia_focus_result", "fia_result", "list");
    return out;
}
