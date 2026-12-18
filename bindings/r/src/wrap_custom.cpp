#include "generated_convert.hpp"
#include "fia/computers/lfa_computer.hpp"

#include <cmath>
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
SEXP fia_warp_image_homography_cpp(SEXP img, SEXP H, int out_w, int out_h, double fill_value = 0.0) {
    auto b = fia_r::borrow_image_f32(img, "fia_apply_homography");
    const fia::tools::Homography3x3 h = fia_r::homography_from_r(H);
    auto out = fia::tools::warpImageHomography(b.ref(), h, out_w, out_h, static_cast<float>(fill_value));
    return fia_r::wrap_fia_image_f32(std::move(out), "m");
}

// [[Rcpp::export]]
SEXP fia_warp_mask_homography_cpp(SEXP mask, SEXP H, int out_w, int out_h) {
    const auto& m = fia_r::deref_raw_handle<fia::MaskU8>(mask, "fia_mask");
    const fia::tools::Homography3x3 h = fia_r::homography_from_r(H);
    auto out = fia::tools::warpMaskHomography(m, h, out_w, out_h);
    return fia_r::wrap_fia_mask(std::move(out));
}

// [[Rcpp::export]]
SEXP fia_warp_labels_homography_cpp(SEXP labels, SEXP H, int out_w, int out_h) {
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
Rcpp::NumericVector fia_adjust_intensity(SEXP x, SEXP old_min, double old_max,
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
Rcpp::List fia_snap_four_side_edges_cpp(SEXP img, SEXP guess,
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
Rcpp::List fia_snap_blob_from_seed_cpp(SEXP img, SEXP seed, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_blob_from_seed");
    auto res = fia::tools::snapBlobFromSeed(b.ref(), fia_r::point2f_from_r(seed), fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List fia_snap_blob_from_circle_cpp(SEXP img, SEXP center, double radius, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_blob_from_circle");
    auto res = fia::tools::snapBlobFromCircle(b.ref(), fia_r::point2f_from_r(center), static_cast<float>(radius), fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List fia_snap_blob_from_contour_cpp(SEXP img, SEXP init_contour, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_blob_from_contour");
    auto res = fia::tools::snapBlobFromContour(b.ref(), fia_r::points_from_r(init_contour), fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List fia_snap_blob_from_box_cpp(SEXP img, SEXP roi, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_blob_from_box");
    auto res = fia::tools::snapBlobFromBox(b.ref(), fia_r::rect_from_r(roi), fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List fia_snap_circle_cpp(SEXP img, SEXP center, double radius, bool outward = true, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_circle");
    auto res = fia::tools::snapCircle(b.ref(), fia_r::point2f_from_r(center), static_cast<float>(radius), outward, fia_r::blob_snap_config_from_r(cfg));
    return fia_r::blob_snap_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List fia_snap_single_edge_cpp(SEXP img, SEXP guess_p0, SEXP guess_p1, int search_dir = 1, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_snap_single_edge");
    auto res = fia::tools::snapSingleEdge(b.ref(), fia_r::point2f_from_r(guess_p0), fia_r::point2f_from_r(guess_p1), search_dir, fia_r::edge_snap_config_from_r(cfg));
    return fia_r::single_edge_result_to_r(res);
}

// [[Rcpp::export]]
Rcpp::List fia_snap_corridor_edges_cpp(SEXP img, SEXP guess_p0, SEXP guess_p1, SEXP cfg = R_NilValue) {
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

// --- ROI Rasterization Raw Bridges (called by polymorphic R fia_roi_to_mask() / fia_rois_to_labels()) ---

// [[Rcpp::export]]
SEXP fia_roi_to_mask_cpp(SEXP roi, int width, int height) {
    return fia_r::wrap_fia_mask(fia::tools::roiToMask(fia_r::roi_from_r(roi), width, height));
}

// [[Rcpp::export]]
SEXP fia_rois_to_labels_cpp(SEXP rois, int width, int height) {
    return fia_r::wrap_fia_labels(fia::tools::roisToLabels(fia_r::rois_from_r(rois), width, height));
}

// --- Region Feature Measurement Raw Bridge (called by ergonomic R fia_measure_regions()) ---

// [[Rcpp::export]]
Rcpp::List fia_measure_regions_cpp(SEXP img, SEXP labels, SEXP cfg = R_NilValue) {
    const auto& lbl = fia_r::deref_raw_handle<fia::LabelImageI32>(labels, "fia_labels");
    auto c = fia_r::region_measure_config_from_r(cfg);
    if (Rf_isNull(img)) {
        c.compute_intensity = false;
        fia::ImageF32 empty_img;
        return fia_r::vec_region_feature_row_to_dt(fia::tools::measureRegions(empty_img, lbl, c));
    }
    auto b = fia_r::borrow_image_f32(img, "fia_measure_regions_cpp");
    return fia_r::vec_region_feature_row_to_dt(fia::tools::measureRegions(b.ref(), lbl, c));
}

// [[Rcpp::export]]
Rcpp::List fia_measure_whole_image_cpp(SEXP img, SEXP cfg = R_NilValue) {
    auto b = fia_r::borrow_image_f32(img, "fia_measure_whole_image_cpp");
    auto c = fia_r::region_measure_config_from_r(cfg);
    std::vector<fia::tools::RegionFeatureRow> rows{fia::tools::measureWholeImage(b.ref(), c)};
    return fia_r::vec_region_feature_row_to_dt(rows);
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
