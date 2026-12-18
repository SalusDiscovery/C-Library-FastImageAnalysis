# Unified Polymorphic Mask & Label Operations (`fia_mask_*`)
# Every operation works cleanly on both binary `fia_mask` and integer `fia_labels` objects.

.fia_ensure_mask_or_labels <- function(x, fn_name = "fia_mask_*") {
  if (inherits(x, "fia_file_ref")) x <- fia_load(x)
  if (!inherits(x, "fia_mask") && !inherits(x, "fia_labels")) {
    stop(fn_name, "() expects a `fia_mask` or `fia_labels` object (got '",
         paste(class(x), collapse = "/"), "').", call. = FALSE)
  }
  x
}

# ============================================================================
# Morphology (Polymorphic: fia_mask -> fia_mask, fia_labels -> fia_labels)
# ============================================================================

#' Morphological Erosion of a Binary Mask or Label Map
#'
#' Erodes foreground pixels using a Disk, Box, or Cross structuring element of radius `radius`.
#' On `fia_labels`, each label ID is eroded independently (a pixel keeps label `L` only if
#' every pixel under the structuring element also has label `L`), preventing cross-label bleeding.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param radius Integer structuring element radius in pixels (default `1L`).
#' @param shape Structuring element shape: `"disk"` (default), `"box"`, or `"cross"`.
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_erode <- function(x, radius = 1L, shape = "disk") {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_erode")
  rfia_cpp_mask_erode(x, as.integer(radius), as.character(shape))
}

#' Morphological Dilation of a Binary Mask or Label Map
#'
#' Dilates foreground pixels using a Disk, Box, or Cross structuring element.
#' On `fia_labels`, performs non-overlapping Voronoi dilation preserving distinct label IDs.
#' Optionally clips expansion to `restrict_mask`.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param radius Integer structuring element radius in pixels (default `1L`).
#' @param shape Structuring element shape: `"disk"` (default), `"box"`, or `"cross"`.
#' @param restrict_mask Optional `fia_mask` or `fia_labels` restricting dilation to foreground pixels.
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_dilate <- function(x, radius = 1L, shape = "disk", restrict_mask = NULL) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_dilate")
  if (inherits(restrict_mask, "fia_file_ref")) restrict_mask <- fia_load(restrict_mask)
  rfia_cpp_mask_dilate(x, as.integer(radius), as.character(shape), restrict_mask)
}

#' Morphological Opening of a Binary Mask or Label Map
#'
#' Removes thin protrusions and small isolated speckles via erosion followed by dilation.
#' On `fia_labels`, opens each label independently without merging neighboring labels.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param radius Integer structuring element radius in pixels (default `1L`).
#' @param shape Structuring element shape: `"disk"` (default), `"box"`, or `"cross"`.
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_open <- function(x, radius = 1L, shape = "disk") {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_open")
  rfia_cpp_mask_open(x, as.integer(radius), as.character(shape))
}

#' Morphological Closing of a Binary Mask or Label Map
#'
#' Bridges narrow gaps and smooths inward notches via dilation followed by erosion.
#' On `fia_labels`, uses Voronoi dilation followed by per-label erosion so adjacent labels stay separate.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param radius Integer structuring element radius in pixels (default `1L`).
#' @param shape Structuring element shape: `"disk"` (default), `"box"`, or `"cross"`.
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_close <- function(x, radius = 1L, shape = "disk") {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_close")
  rfia_cpp_mask_close(x, as.integer(radius), as.character(shape))
}

#' Morphological Gradient (Boundary Ring) of a Binary Mask or Label Map
#'
#' Computes `dilate(x) - erode(x)`, producing the boundary ring around foreground objects.
#' On `fia_labels`, each boundary pixel retains its object's label ID.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param radius Integer structuring element radius in pixels (default `1L`).
#' @param shape Structuring element shape: `"disk"` (default), `"box"`, or `"cross"`.
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_gradient <- function(x, radius = 1L, shape = "disk") {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_gradient")
  rfia_cpp_mask_gradient(x, as.integer(radius), as.character(shape))
}

#' Morphological Top-Hat of a Binary Mask or Label Map
#'
#' Returns pixels present in `x` that are removed by morphological opening (`x - open(x)`),
#' isolating small foreground protrusions or speckles.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param radius Integer structuring element radius in pixels (default `3L`).
#' @param shape Structuring element shape: `"disk"` (default), `"box"`, or `"cross"`.
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_top_hat <- function(x, radius = 3L, shape = "disk") {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_top_hat")
  rfia_cpp_mask_top_hat(x, as.integer(radius), as.character(shape))
}

#' Morphological Black-Hat of a Binary Mask or Label Map
#'
#' Returns background pixels added by morphological closing (`close(x) - x`),
#' isolating small interior gaps or dark notches.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param radius Integer structuring element radius in pixels (default `3L`).
#' @param shape Structuring element shape: `"disk"` (default), `"box"`, or `"cross"`.
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_black_hat <- function(x, radius = 3L, shape = "disk") {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_black_hat")
  rfia_cpp_mask_black_hat(x, as.integer(radius), as.character(shape))
}

# ============================================================================
# Repair & Cleanup (Polymorphic: fia_mask -> fia_mask, fia_labels -> fia_labels)
# ============================================================================

#' Fill All Enclosed Interior Holes in a Binary Mask or Label Map
#'
#' Fills background (`0`) pixels that cannot reach the image border via 4-connectivity.
#' On `fia_labels`, each interior hole is filled with the enclosing object's label ID.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_fill_holes <- function(x) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_fill_holes")
  rfia_cpp_mask_fill_holes(x)
}

#' Remove Border-Touching Objects from a Binary Mask or Label Map
#'
#' Removes any foreground connected component (on `fia_mask`) or label ID (on `fia_labels`)
#' that touches any of the four image borders.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param eight_connected Logical connectivity for `fia_mask` (default `TRUE`).
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_clear_border <- function(x, eight_connected = TRUE) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_clear_border")
  rfia_cpp_mask_clear_border(x, isTRUE(eight_connected))
}

#' Remove Small Objects Below `min_area` from a Binary Mask or Label Map
#'
#' Removes connected components (on `fia_mask`) or label IDs (on `fia_labels`) with fewer
#' than `min_area` pixels.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param min_area Minimum pixel count to retain (default `20L`).
#' @param eight_connected Logical connectivity for `fia_mask` (default `TRUE`).
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_remove_small_objects <- function(x, min_area = 20L, eight_connected = TRUE) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_remove_small_objects")
  rfia_cpp_mask_remove_small_objects(x, as.integer(min_area), isTRUE(eight_connected))
}

#' Fill Small Interior Holes Up to `max_hole_area` in a Binary Mask or Label Map
#'
#' Fills enclosed background holes with area `<= max_hole_area` while leaving larger holes intact.
#' On `fia_labels`, filled holes inherit their enclosing object's label ID.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param max_hole_area Maximum hole pixel count to fill (default `20L`).
#' @return Same class as `x` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_remove_small_holes <- function(x, max_hole_area = 20L) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_remove_small_holes")
  rfia_cpp_mask_remove_small_holes(x, as.integer(max_hole_area))
}

# ============================================================================
# Boolean / Set Operations (Preserve Class of Primary Input `a`)
# ============================================================================

#' Pixelwise Logical AND (Intersection / Clipping) of Masks or Label Maps
#'
#' Preserves the class of `a`: when `a` is a `fia_labels` and `b` is a `fia_mask` or `fia_labels`,
#' clips `a` to foreground pixels of `b` while preserving `a`'s label IDs.
#'
#' @param a Primary `fia_mask` or `fia_labels`.
#' @param b Secondary `fia_mask` or `fia_labels` of matching dimensions.
#' @return Same class as `a` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_and <- function(a, b) {
  a <- .fia_ensure_mask_or_labels(a, "fia_mask_and")
  b <- .fia_ensure_mask_or_labels(b, "fia_mask_and")
  rfia_cpp_mask_boolean(a, b, "and")
}

#' Pixelwise Logical OR (Union) of Masks or Label Maps
#'
#' Preserves the class of `a`: combines foreground of `a` and `b` (`a` takes precedence on overlap).
#'
#' @param a Primary `fia_mask` or `fia_labels`.
#' @param b Secondary `fia_mask` or `fia_labels` of matching dimensions.
#' @return Same class as `a` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_or <- function(a, b) {
  a <- .fia_ensure_mask_or_labels(a, "fia_mask_or")
  b <- .fia_ensure_mask_or_labels(b, "fia_mask_or")
  rfia_cpp_mask_boolean(a, b, "or")
}

#' Pixelwise Logical XOR (Symmetric Difference) of Masks or Label Maps
#'
#' Keeps pixels that are foreground in exactly one of `a` or `b`, preserving class of `a`.
#'
#' @param a Primary `fia_mask` or `fia_labels`.
#' @param b Secondary `fia_mask` or `fia_labels` of matching dimensions.
#' @return Same class as `a` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_xor <- function(a, b) {
  a <- .fia_ensure_mask_or_labels(a, "fia_mask_xor")
  b <- .fia_ensure_mask_or_labels(b, "fia_mask_xor")
  rfia_cpp_mask_boolean(a, b, "xor")
}

#' Pixelwise Set Difference (`a & !b`) of Masks or Label Maps
#'
#' Removes pixels where `b > 0` from `a`, preserving the class and label IDs of `a`.
#'
#' @param a Primary `fia_mask` or `fia_labels`.
#' @param b Mask or label map to subtract from `a`.
#' @return Same class as `a` (`fia_mask` or `fia_labels`).
#' @export
fia_mask_subtract <- function(a, b) {
  a <- .fia_ensure_mask_or_labels(a, "fia_mask_subtract")
  b <- .fia_ensure_mask_or_labels(b, "fia_mask_subtract")
  rfia_cpp_mask_boolean(a, b, "subtract")
}

#' Pixelwise Logical NOT (Invert) of a Binary Mask or Label Map
#'
#' Returns a binary `fia_mask` with `1` wherever `x == 0` and `0` wherever `x > 0`.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @return A binary `fia_mask`.
#' @export
fia_mask_not <- function(x) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_not")
  rfia_cpp_mask_not(x)
}

# ============================================================================
# Distance Transform, Connected Components, Watershed & Label Utilities
# ============================================================================

#' Exact 2D Euclidean Distance Transform of a Binary Mask or Label Map
#'
#' Computes the exact Euclidean distance from each foreground pixel to the nearest background pixel
#' (on `fia_mask`) or to the nearest pixel outside its own label (on `fia_labels`).
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @return A 1-channel float32 `fia_image` of Euclidean distances in pixels.
#' @export
fia_mask_distance_transform <- function(x) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_distance_transform")
  rfia_cpp_mask_distance_transform(x)
}

#' Label Connected Components of a Binary Mask or Label Map
#'
#' Assigns sequential integer IDs `1..K` to each connected foreground component with area `>= min_area`.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param eight_connected Logical; `TRUE` (default) for 8-connectivity, `FALSE` for 4-connectivity.
#' @param min_area Minimum component area in pixels (default `1L`).
#' @return An integer `fia_labels` map.
#' @export
fia_mask_connected <- function(x, eight_connected = TRUE, min_area = 1L) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_connected")
  rfia_cpp_mask_connected(x, isTRUE(eight_connected), as.integer(min_area))
}

#' Distance-Transform Seeded Meyer Watershed Segmentation
#'
#' Splits touching foreground objects using peaks of the Euclidean distance transform as markers.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` object.
#' @param min_peak_distance Minimum separation in pixels between watershed seeds (default `5L`).
#' @param min_peak_height Minimum distance-transform peak height in pixels (default `2.0`).
#' @param eight_connected Logical connectivity (default `TRUE`).
#' @return An integer `fia_labels` map.
#' @export
fia_mask_watershed_distance <- function(x, min_peak_distance = 5L, min_peak_height = 2.0,
                                        eight_connected = TRUE) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_watershed_distance")
  rfia_cpp_mask_watershed_distance(x, as.integer(min_peak_distance), as.numeric(min_peak_height),
                                   isTRUE(eight_connected))
}

#' Marker-Seeded Meyer Watershed Segmentation
#'
#' Floods foreground region `x` starting from marker labels `seeds`, guided by optional `elevation`.
#'
#' @param x A binary `fia_mask` or integer `fia_labels` defining the floodable foreground.
#' @param seeds A `fia_labels` (or `fia_mask`, auto-labeled via connected components) marker map.
#' @param elevation Optional 1-channel `fia_image` elevation surface (default `NULL`).
#' @param invert_elevation Logical; when `TRUE` (default), higher elevation floods earlier (e.g. distance transform).
#' @param eight_connected Logical connectivity (default `TRUE`).
#' @return An integer `fia_labels` map.
#' @export
fia_mask_watershed_seeded <- function(x, seeds, elevation = NULL, invert_elevation = TRUE,
                                      eight_connected = TRUE) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_watershed_seeded")
  seeds <- .fia_ensure_mask_or_labels(seeds, "fia_mask_watershed_seeded")
  if (inherits(elevation, "fia_file_ref")) elevation <- fia_load(elevation)
  rfia_cpp_mask_watershed_seeded(x, seeds, elevation, isTRUE(invert_elevation), isTRUE(eight_connected))
}

#' Filter a Label Map to Retain Only Selected Label IDs
#'
#' @param x A `fia_labels` object.
#' @param keep_ids Integer vector of label IDs to retain.
#' @param relabel Logical; if `TRUE`, renumber retained labels sequentially `1..K` (default `FALSE`).
#' @return A filtered `fia_labels` map.
#' @export
fia_mask_filter <- function(x, keep_ids, relabel = FALSE) {
  if (inherits(x, "fia_file_ref")) x <- fia_load(x)
  if (!inherits(x, "fia_labels")) {
    stop("fia_mask_filter() expects a `fia_labels` object.", call. = FALSE)
  }
  rfia_cpp_mask_filter(x, as.integer(keep_ids), isTRUE(relabel))
}

#' Relabel a Label Map Sequentially (`1..K`) or Label a Binary Mask
#'
#' Compacts non-contiguous label IDs into `1..K` on `fia_labels`, or labels connected components
#' on a binary `fia_mask`.
#'
#' @param x A `fia_labels` or `fia_mask` object.
#' @return An integer `fia_labels` map with contiguous IDs `1..K`.
#' @export
fia_mask_relabel <- function(x) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_relabel")
  rfia_cpp_mask_relabel(x)
}

#' Convert a Label Map (or Mask) to a Binary `fia_mask`
#'
#' Binarizes all foreground labels (`label_id = 0L`, default) or isolates a single `label_id`
#' as a `0`/`1` `fia_mask`. On a `fia_mask`, returns a copy.
#'
#' @param x A `fia_labels` or `fia_mask` object.
#' @param label_id Integer label ID to extract (`0L` = all foreground labels `> 0`).
#' @return A binary `fia_mask`.
#' @export
fia_mask_to_binary <- function(x, label_id = 0L) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_to_binary")
  rfia_cpp_mask_to_binary(x, as.integer(label_id))
}

#' Trace Outer Polygon Vector ROIs from a Label Map or Binary Mask
#'
#' Traces outer boundaries for every label ID in a `fia_labels` (or connected component in a `fia_mask`)
#' into a `fia_roi_set` of vector polygons in `(0, 0)` upper-left pixel coordinates.
#'
#' @param x A `fia_labels` or `fia_mask` object.
#' @param simplify Logical; simplify collinear boundary points (default `TRUE`).
#' @return A `fia_roi_set` of polygon `fia_roi` objects.
#' @export
fia_mask_to_rois <- function(x, simplify = TRUE) {
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_to_rois")
  rfia_cpp_mask_to_rois(x, isTRUE(simplify))
}

#' Extract Raw Pixel Values Inside a Mask, Label ID, or Vector ROI
#'
#' @param img A 1-channel `fia_image`.
#' @param x A `fia_mask`, `fia_labels`, `fia_roi`, or `fia_roi_set`.
#' @param label_id Integer label ID when `x` is a `fia_labels` (`0L` = all foreground labels `> 0`).
#' @return Numeric vector of pixel values inside the selected region.
#' @export
fia_mask_pixels <- function(img, x, label_id = 0L) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(x, "fia_file_ref")) x <- fia_load(x)
  if (inherits(x, "fia_roi") || inherits(x, "fia_roi_set")) {
    m <- fia_rois_to_mask(x, dim = img)
    on.exit(fia_release(m), add = TRUE)
    return(rfia_cpp_mask_pixels(img, m, 0L))
  }
  x <- .fia_ensure_mask_or_labels(x, "fia_mask_pixels")
  rfia_cpp_mask_pixels(img, x, as.integer(label_id))
}
