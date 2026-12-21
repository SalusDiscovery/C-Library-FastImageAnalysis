#pragma once

#include "fia/tools/roi.hpp"
#include "fia/tools/types.hpp"

#include <cstdint>
#include <vector>

namespace fia {
namespace tools {

// Line-integral reduction mode for 2D / Annular Radon transforms.
enum class RadonReduction : uint8_t {
    Mean = 0,        // Arithmetic mean along valid segment pixels
    Sum = 1,         // Sum along valid segment pixels
    TrimmedMean = 2, // 10%-trimmed mean (immune to bright specular glints & dead pixels)
    Median = 3       // Exact median along valid segment pixels
};

// 1D matched-filter kernel applied along each angle column (rho axis) of a Radon sinogram.
enum class RadonKernelKind : uint8_t {
    BoxcarCore = 0,     // Uniform positive average across [rho0 - w/2 + inset, rho0 + w/2 - inset]
    BoxcarContrast = 1, // Positive core minus flanking negative wings outside +/- (w/2 + gap)
    DualEdgePair = 2    // Dual positive bands centered at parallel faces rho0 - w/2 and rho0 + w/2
};

struct RadonResult {
    bool valid = false;
    Point2f center = {};
    ImageF32 sinogram;      // width = n_angles (x = angle idx), height = n_rhos (y = rho idx)
    ImageF32 sample_counts; // Number of valid in-bounds/in-annulus samples per (angle, rho)
    std::vector<float> angles_deg;
    std::vector<float> rhos;
};

// Compute a 2D or Annular Radon transform around `center`.
// Each line has direction t(alpha) = (cos(alpha), sin(alpha)) and normal n(alpha) = (-sin(alpha), cos(alpha)),
// parameterized by signed perpendicular offset rho = (p - center) . n(alpha).
// Setting r_min > 0 and/or r_max > 0 restricts integration to the annulus [r_min, r_max] around `center`.
// @param center Origin c(x, y) in upper-left (0, 0) pixel coordinates around which lines are parameterized
// @param angle_start_deg(name="Start Angle (deg)") Starting line orientation angle in degrees (clockwise from +x axis)
// @param angle_end_deg(name="End Angle (deg)") Ending line orientation angle in degrees (exclusive when wrapping 180 deg)
// @param angle_step_deg(name="Angle Step (deg)", min>0, max=45, step=0.25) Angular spacing in degrees between sinogram columns (smaller = finer orientation resolution)
// @param rho_min(name="Min Offset rho (px)") Minimum signed perpendicular offset from center in pixels
// @param rho_max(name="Max Offset rho (px)") Maximum signed perpendicular offset from center in pixels
// @param rho_step(name="Offset Step rho (px)", min>0, max=20, step=0.25) Perpendicular offset spacing in pixels between sinogram rows
// @param r_min(name="Inner Radius (px)", min=0, max=2000, step=1, strict_min=T) Inner annular exclusion radius in pixels around center (excludes dark central cavity)
// @param r_max(name="Outer Radius (px)", min=0, max=4000, step=1, strict_min=T) Outer annular inclusion radius in pixels around center (0 = full image bounds)
// @param sample_step_px(name="Line Sample Step (px)", min>0, max=10, step=0.5) Sampling step along each line in pixels for bilinear integration
// @param reduction(name="Line Reduction") Aggregation along each line: mean, sum, trimmed_mean (10%-trimmed, outlier-resistant), or median
// @param mask Optional binary mask or label image restricting contributing pixels
RadonResult radonTransform(
    const ImageF32& img,
    Point2f center,
    float angle_start_deg = 0.0f,
    float angle_end_deg = 180.0f,
    float angle_step_deg = 1.0f,
    float rho_min = -40.0f,
    float rho_max = 40.0f,
    float rho_step = 1.0f,
    float r_min = 0.0f,
    float r_max = 0.0f,
    float sample_step_px = 1.0f,
    RadonReduction reduction = RadonReduction::Mean,
    const MaskU8* mask = nullptr);

// Compute an exposure-invariant directional normal-gradient Annular Radon transform:
// integrates soft-saturated |grad(I) . n(alpha)| / (|grad(I) . n(alpha)| + g_sat) along each line.
// When `edge_saturation <= 0` (default), automatically sets g_sat = 2 * median(|grad|) inside [r_min, r_max],
// guaranteeing exact invariance under positive affine exposure scaling I -> a*I + b (a > 0).
// @param center Origin c(x, y) in upper-left (0, 0) pixel coordinates around which edge lines are parameterized
// @param angle_start_deg(name="Start Angle (deg)") Starting line orientation angle in degrees (clockwise from +x axis)
// @param angle_end_deg(name="End Angle (deg)") Ending line orientation angle in degrees
// @param angle_step_deg(name="Angle Step (deg)", min>0, max=45, step=0.25) Angular spacing in degrees between sinogram columns
// @param rho_min(name="Min Offset rho (px)") Minimum signed perpendicular offset from center in pixels
// @param rho_max(name="Max Offset rho (px)") Maximum signed perpendicular offset from center in pixels
// @param rho_step(name="Offset Step rho (px)", min>0, max=20, step=0.25) Perpendicular offset spacing in pixels between sinogram rows
// @param r_min(name="Inner Radius (px)", min=0, max=2000, step=1, strict_min=T) Inner annular exclusion radius in pixels
// @param r_max(name="Outer Radius (px)", min=0, max=4000, step=1, strict_min=T) Outer annular inclusion radius in pixels (0 = full image bounds)
// @param sample_step_px(name="Line Sample Step (px)", min>0, max=10, step=0.5) Sampling step along each line in pixels
// @param grad_sigma(name="Edge Gradient Sigma (px)", min=0.2, max=10, step=0.1, strict_min=T) Gaussian derivative smoothing sigma in pixels before directional edge projection
// @param edge_saturation(name="Edge Saturation Scale", min=0, max=200, step=1, strict_min=T) Soft gradient saturation knee g/(g + g_sat) preventing bright wells from dominating (0 = auto exposure-invariant 2*median(|grad|))
// @param signed_grad(name="Keep Gradient Sign") TRUE preserves signed normal gradient (dark-to-bright vs bright-to-dark); FALSE uses unsigned magnitude
// @param mask Optional binary mask or label image restricting contributing pixels
RadonResult radonEdgeTransform(
    const ImageF32& img,
    Point2f center,
    float angle_start_deg = 0.0f,
    float angle_end_deg = 180.0f,
    float angle_step_deg = 1.0f,
    float rho_min = -40.0f,
    float rho_max = 40.0f,
    float rho_step = 1.0f,
    float r_min = 0.0f,
    float r_max = 0.0f,
    float sample_step_px = 1.0f,
    float grad_sigma = 1.2f,
    float edge_saturation = 0.0f,
    bool signed_grad = false,
    const MaskU8* mask = nullptr);

// Apply a 1D matched filter along the rho (row) axis of every angle column in a Radon sinogram.
// @param rho_step(name="Offset Step rho (px)", min>0, max=20, step=0.25) Perpendicular offset spacing of the input sinogram in pixels (auto-read from fia_radon_result)
// @param width_px(name="Strip Width (px)", min>0, max=300, step=1) Target divider / strip thickness in pixels
// @param kernel(name="Matched Filter Kernel") 1D rho filter shape: boxcar_core (flat strip interior), boxcar_contrast (interior minus flanking wings), or dual_edge_pair (parallel wall faces at +/- width/2)
// @param margin_px(name="Margin / Edge Band (px)", min=0, max=50, step=0.5, strict_min=T) Inward core inset for boxcar_core or edge band half-width for dual_edge_pair in pixels
// @param flank_px(name="Flank Width (px)", min=0, max=100, step=1, strict_min=T) Width of negative flanking wings in pixels (used by boxcar_contrast only)
ImageF32 radonMatchedFilter(
    const ImageF32& sinogram,
    float rho_step,
    float width_px,
    RadonKernelKind kernel = RadonKernelKind::BoxcarCore,
    float margin_px = 2.5f,
    float flank_px = 8.0f);

// Configuration for generic N-line concurrent radial-divider 3-DOF rigid alignment.
struct RadialDividerConfig {
    int n_lines = 3;                 // @param(name="Divider Lines", min=1, max=12, step=1, strict_min=T) Number of concurrent straight divider lines intersecting at the tube core (3 lines = 6 equal 60-deg wells)
    float divider_width = 40.0f;     // @param(name="Divider Thickness (px)", min=1, max=300, step=1, strict_min=T) Physical parallel thickness of each divider wall in pixels
    float r_in = 110.0f;             // @param(name="Inner Annulus (px)", min=0, max=2000, step=1, strict_min=T) Inner exclusion radius in pixels (ignores central magnet cavity and blur)
    float r_out = 188.0f;            // @param(name="Outer Annulus (px)", min=1, max=4000, step=1, strict_min=T) Outer inclusion radius in pixels (stays inside heat-block ledge)
    float max_shift_px = 12.0f;      // @param(name="Max Center Shift (px)", min=0, max=100, step=1, strict_min=T) Maximum allowed offset of the divider intersection from the detected heat-block hole center
    float angle_prior_deg = 0.0f;    // @param(name="Prior Angle (deg)", min=-180, max=180, step=1) Expected orientation of divider line 0 in degrees clockwise from horizontal +x (0 = roughly horizontal divider)
    float angle_search_half_deg = 30.0f; // @param(name="Angle Search Half-Width (deg)", min=1, max=90, step=1, strict_min=T) Angular search half-window around angle_prior_deg (capped to 90/n_lines to cover one full unique period)
    float wall_weight = 1.0f;        // @param(name="Wall Evidence Weight", min=0, max=5, step=0.1, strict_min=T) Relative weight on smooth autofluorescent wall-evidence sinogram score
    float edge_weight = 0.75f;       // @param(name="Wall Edge Weight", min=0, max=5, step=0.1, strict_min=T) Relative weight on exposure-invariant parallel wall-face gradient pairs at +/- divider_width/2 (0 disables edge term)
    float sym_weight = 0.25f;        // @param(name="Dihedral Symmetry Weight", min=0, max=5, step=0.05, strict_min=T) Weight on 2N-axis dihedral reflection symmetry polish across divider and well-bisector lines
    float shift_penalty = 0.08f;     // @param(name="Center Shift Penalty", min=0, max=2, step=0.01, strict_min=T) Soft quadratic penalty on (shift / max_shift)^2 keeping divider intersection gently anchored near tube center
    float angle_penalty = 0.0f;      // @param(name="Angle Deviation Penalty", min=0, max=2, step=0.01, strict_min=T) Soft quadratic penalty on angular deviation from angle_prior_deg (0 = uniform within search window)
    float grad_sigma = 1.2f;         // @param(name="Edge Gradient Sigma (px)", min=0.2, max=10, step=0.1, strict_min=T) Gaussian derivative smoothing sigma in pixels for wall-edge detection
    float edge_saturation = 0.0f;    // @param(name="Edge Saturation Scale", min=0, max=200, step=1, strict_min=T) Soft gradient saturation scale (0 = automatic exposure-invariant 2*median(|grad|))
    float core_inset_px = 3.0f;      // @param(name="Wall Core Inset (px)", min=0, max=30, step=0.5, strict_min=T) Inward inset from divider faces when integrating smooth interior wall evidence
    float edge_band_px = 2.5f;       // @param(name="Edge Band Half-Width (px)", min=0.5, max=20, step=0.5, strict_min=T) Half-width of parallel-edge detection bands centered at +/- divider_width/2
    float coarse_angle_step_deg = 1.0f; // @param(name="Coarse Angle Step (deg)", min=0.25, max=5, step=0.25, strict_min=T) Stage-1 coarse angular scan step in degrees
    float fine_angle_step_deg = 0.25f;  // @param(name="Fine Angle Step (deg)", min=0.05, max=2, step=0.05, strict_min=T) Stage-2 fine angular refinement step in degrees
    float sample_step_px = 1.5f;     // @param(name="Radial Sample Step (px)", min=0.5, max=5, step=0.5, strict_min=T) Sampling spacing along each radial integration line in pixels
    RadonReduction wall_reduction = RadonReduction::TrimmedMean;
    bool polish = true;              // @param(name="Sub-Pixel Polish") Enable continuous sub-pixel (dx, dy) and sub-degree (angle) coordinate-descent polish
};

struct RadialDividerResult {
    bool valid = false;
    Point2f center_prior = {};
    Point2f center_img = {};         // Refined common intersection point of all N divider centerlines
    float shift_dx = 0.0f;
    float shift_dy = 0.0f;
    float shift_dist = 0.0f;
    float angle_deg = 0.0f;          // Canonical line-0 angle nearest to angle_prior_deg (CW from +x)
    float divider_width = 0.0f;
    int n_lines = 3;

    float total_score = 0.0f;
    float wall_score = 0.0f;         // Normalized wall matched-filter score (1.0 = sinogram baseline)
    float edge_score = 0.0f;         // Normalized edge matched-filter score (1.0 = sinogram baseline)
    float sym_score = 0.0f;          // Dihedral 2N-axis reflection symmetry score on wall_evidence
    float wall_snr = 0.0f;           // Coarse peak-to-median ratio of wall response
    float edge_snr = 0.0f;           // Coarse peak-to-median ratio of edge response
    float peak_to_median_snr = 0.0f; // Combined coarse peak-to-median SNR

    std::vector<float> per_spoke_scores;     // Size 2*n_lines: individual ray confidence
    std::vector<float> per_spoke_offsets_px; // Size 2*n_lines: unconstrained transverse residual per spoke
    std::vector<float> angles_deg;           // Coarse scan angles
    std::vector<float> score_vs_angle;       // Combined coarse score vs angle

    ImageF32 sinogram_wall;          // Inspectable annular Radon sinogram of wall_evidence
    ImageF32 sinogram_edge;          // Inspectable annular Radon sinogram of normal edges
    std::vector<Roi> divider_rois;   // Centerlines + parallel wall-face polygons for overlay QA
};

// Solve 3-DOF rigid-body pose (angle_deg, dx, dy) of N concurrent finite-width radial dividers
// using Annular Radon space + exact concurrency sinusoid rho_k = -dx*sin(a_k) + dy*cos(a_k)
// + optional 2N-axis dihedral symmetry polish. Strictly exposure-invariant.
RadialDividerResult alignRadialDividers(
    const ImageF32& wall_evidence,
    const ImageF32* raw_img,
    Point2f center_prior,
    const RadialDividerConfig& cfg = {});

struct SectorWellsConfig {
    int n_lines = 3;                  // @param(name="Divider Lines", min=1, max=12, step=1, strict_min=T) Number of concurrent divider lines (produces 2*n_lines numbered wells)
    float divider_width = 40.0f;      // @param(name="Divider Thickness (px)", min=0, max=300, step=1, strict_min=T) Parallel thickness of each plastic divider wall in pixels
    float inner_radius = 116.0f;      // @param(name="Inner Cavity Radius (px)", min=0, max=2000, step=1, strict_min=T) Inner exclusion radius around divider center excluding the magnet cavity and dark blur
    float outer_inset_px = 4.0f;      // @param(name="Outer Rim Inset (px)", min=0, max=100, step=0.5, strict_min=T) Inward radial inset in pixels from the detected heat-block hole edge to trim the outer tube wall
    float well_margin_px = 2.0f;      // @param(name="Divider Wall Margin (px)", min=0, max=50, step=0.5, strict_min=T) Extra inward safety margin in pixels away from each parallel divider wall face
    float corner_radius = 0.0f;       // @param(name="Corner Fillet Radius (px)", min=0, max=200, step=0.5, strict_min=T) Circular fillet radius in pixels for rounding all 4 internal corners of each molded well (0 = sharp corners)
    float divider_inset_px = 4.0f;    // @param(name="Divider Core Inset (px)", min=0, max=50, step=0.5, strict_min=T) Inward trim in pixels on divider_labels so plastic reference sampling stays strictly on flat divider cores
    float numbering_start_deg = -90.0f; // @param(name="Well 1 Angle (deg)", min=-180, max=180, step=15) Canonical angular location of Well 1 in degrees CW from +x (-90 = 12 o'clock / top)
    bool clockwise = true;            // @param(name="Clockwise Numbering") TRUE numbers wells clockwise (1 at top -> 2 upper-right -> ...); FALSE numbers counter-clockwise
    float ext_donut_gap_px = 10.0f;   // @param(name="Exterior Donut Gap (px)", min=0, max=200, step=1, strict_min=T) Safety gap outside outer_radius before sampling exterior heat-block background
    float ext_donut_width_px = 20.0f; // @param(name="Exterior Donut Width (px)", min=1, max=200, step=1, strict_min=T) Radial thickness of the exterior background reference donut in pixels
};

struct SectorWellsResult {
    bool valid = false;
    int n_wells = 0;
    LabelImageI32 well_labels;        // Labels 1..2N (1 at numbering_start_deg, stepping CW or CCW)
    LabelImageI32 divider_labels;     // Labels 1..2N (spoke k is the leading/CCW wall of Well k; (k%2N)+1 is trailing/CW wall)
    MaskU8 exterior_donut_mask;       // Exterior background reference ring around outer_center
    std::vector<float> well_center_angles_deg; // Size 2N: center angle of each numbered well
    std::vector<Roi> well_rois;       // Analytical closed polygon ROIs for wells 1..2N
    std::vector<Roi> divider_rois;    // Analytical closed polygon ROIs for dividers 1..2N
};

// Build exact annular-sector well labels, divider spoke labels, exterior background donut, and vector ROIs.
// Supports independent outer_center (e.g. heat-block hole) and divider_center (molded tube core intersection),
// with true parallel offset wall faces that do not pinch to the center.
SectorWellsResult buildSectorWells(
    int width,
    int height,
    Point2f outer_center,
    float outer_radius,
    Point2f divider_center,
    float angle_deg,
    const SectorWellsConfig& cfg = {});

} // namespace tools
} // namespace fia
