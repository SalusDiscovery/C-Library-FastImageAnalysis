test_that("Auto-discovery catalog lists all fia::tools modules", {
  cat_dt <- fia_list_tools()
  expect_true(data.table::is.data.table(cat_dt))
  expect_gte(nrow(cat_dt), 100L)
  expect_true("fia_gaussian_blur_2d" %in% cat_dt$r_name)
  expect_true("fia_baseline_als" %in% cat_dt$r_name)
  expect_true("fia_snap_blob_from_seed" %in% cat_dt$r_name)
  expect_true("fia_erode_mask" %in% cat_dt$r_name)
  expect_true("fia_watershed_distance_labels" %in% cat_dt$r_name)
  expect_true("fia_rois_to_labels" %in% cat_dt$r_name)
})

test_that("Unified fia_image currency & asymmetric orientation parity (no 90-deg rotation!)", {
  # Asymmetric 100(W) x 60(H) image with bright marker at physical (x = 30, y = 10)
  mat <- matrix(10, nrow = 60, ncol = 100)
  mat[10 + 1, 30 + 1] <- 240  # mat[row=y+1, col=x+1]
  img <- as_fia_image(mat)

  expect_s3_class(img, "fia_image")
  expect_equal(names(img), "m")
  expect_equal(unname(dim(img)), c(100L, 60L, 1L))
  expect_equal(fia_meta(img)$width, 100L)
  expect_equal(fia_meta(img)$height, 60L)
  expect_equal(fia_sample_bilinear(img, 30, 10), 240, tolerance = 1e-4)
  expect_equal(fia_sample_bilinear(img, 10, 30), 10, tolerance = 1e-4)

  # Matrix round-trip preserves exact (x, y)
  mat2 <- as.matrix(img)
  expect_equal(dim(mat2), c(60L, 100L))
  expect_equal(mat2[11, 31], 240)
  expect_equal(mat2[31, 11], 10)

  # EBImage round-trip preserves exact (x, y) without 90-deg rotation!
  if (requireNamespace("EBImage", quietly = TRUE)) {
    eb <- as_ebimage(img, normalize_255 = FALSE)
    expect_equal(dim(eb), c(100L, 60L)) # EBImage is [x, y]
    expect_equal(as.numeric(eb[31, 11]), 240, tolerance = 1e-4)
    img_back <- as_fia_image(eb, scale_01 = FALSE)
    expect_equal(fia_sample_bilinear(img_back, 30, 10), 240, tolerance = 1e-4)
    expect_equal(fia_sample_bilinear(img_back, 10, 30), 10, tolerance = 1e-4)
    fia_release(img_back)
  }

  # Color 3-channel fia_image combine + PNG write/read round-trip (channel split on read!)
  r_ch <- as_fia_image(mat)
  g_ch <- as_fia_image(matrix(50, nrow = 60, ncol = 100))
  b_ch <- as_fia_image(matrix(120, nrow = 60, ncol = 100))
  rgb <- fia_combine(r = r_ch, g = g_ch, b = b_ch)
  expect_equal(fia_channels(rgb), c("r", "g", "b"))
  expect_equal(fia_channels(rgb$g), "g")

  png_path <- tempfile(fileext = ".png")
  on.exit(unlink(png_path), add = TRUE)
  fia_write_image(rgb, png_path)
  rgb_in <- fia_read_image(png_path)
  expect_equal(fia_channels(rgb_in), c("r", "g", "b"))
  expect_equal(fia_sample_bilinear(rgb_in$r, 30, 10), 240, tolerance = 1e-3)
  expect_equal(fia_sample_bilinear(rgb_in$r, 10, 30), 10, tolerance = 1e-3)
  expect_equal(fia_sample_bilinear(rgb_in$g, 30, 10), 50, tolerance = 1e-3)
  expect_equal(fia_sample_bilinear(rgb_in$b, 30, 10), 120, tolerance = 1e-3)

  fia_release(img, r_ch, g_ch, b_ch, rgb, rgb_in)
})

test_that("Bit-exact lossless 32-bit float TIFF and 32-bit int Label TIFF round-trip", {
  # Float32 with negative and sub-unit values
  m_f32 <- matrix(seq(-12.5, 42.25, length.out = 40 * 30), nrow = 30, ncol = 40)
  img_f32 <- as_fia_image(m_f32)
  tif_f32 <- tempfile(fileext = ".tif")
  on.exit(unlink(tif_f32), add = TRUE)
  fia_write_image(img_f32, tif_f32)
  img_back <- fia_read_image(tif_f32)
  expect_equal(as.matrix(img_back), m_f32, tolerance = 1e-5)

  # Int32 LabelImage with ID > 65535 (impossible in 16-bit PNG!)
  m_lbl <- matrix(0L, nrow = 20, ncol = 30)
  m_lbl[5:10, 8:15] <- 100001L
  m_lbl[12:18, 18:25] <- 200002L
  lbl <- fia_labels_from_matrix(m_lbl)
  tif_lbl <- tempfile(fileext = ".tif")
  png_lbl <- tempfile(fileext = ".png")
  on.exit(unlink(c(tif_lbl, png_lbl)), add = TRUE)
  fia_write_image(lbl, tif_lbl)
  fia_write_image(lbl, png_lbl) # colorized transparent PNG preview
  expect_true(file.exists(png_lbl) && file.info(png_lbl)$size > 50)
  lbl_back <- fia_read_labels(tif_lbl)
  expect_s3_class(lbl_back, "fia_labels")
  expect_equal(as.matrix(lbl_back)[7, 10], 100001)
  expect_equal(as.matrix(lbl_back)[15, 20], 200002)

  fia_release(img_f32, img_back, lbl, lbl_back)
})

test_that("Core fia::tools filters, signal ALS/Warrick, edge/blob snap, and LfaComputer work", {
  # 1D signal: baselineALS + Warrick window AUC
  x <- seq(0, 199)
  bg <- 20 + 0.05 * x
  sig <- bg + 80 * exp(-0.5 * ((x - 100) / 5)^2)
  als <- fia_baseline_als(sig, lambda = 1e5, p = 0.002)
  expect_true(is.list(als))
  expect_gt(max(als$corrected), 65)
  pks <- fia_find_peaks_window_auc(als$corrected, win_width = 25)
  expect_true(data.table::is.data.table(pks))
  expect_gte(nrow(pks), 1L)
  expect_true(abs(pks$peak_index[1] - 100) <= 2)

  # 2D image + GradientField + Circle blob snap + Rectangle snap
  w <- 120; h <- 100
  mat <- matrix(220, nrow = h, ncol = w)
  for (y in 0:(h - 1)) {
    for (x in 0:(w - 1)) {
      if ((x - 60)^2 + (y - 50)^2 <= 22^2) mat[y + 1, x + 1] <- 60
    }
  }
  img <- as_fia_image(mat)
  grad <- fia_compute_gradient_field_2d(img, sigma = 1.1)
  expect_s3_class(grad$gx, "fia_image")
  blob <- fia_snap_circle(img, center = c(58, 51), radius = 15, outward = TRUE,
                          cfg = list(polarity = "start_dark"), precomputed_grad = grad)
  expect_true(isTRUE(blob$valid))
  expect_equal(blob$circle_radius, 22, tolerance = 1.5)
  expect_true(data.table::is.data.table(blob$contour_img))

  # IntegralImage
  sat <- fia_integral_image(img)
  expect_equal(fia_integral_rect_mean(sat, 0, 0, 10, 10), 220, tolerance = 1e-4)

  # LfaComputer smoke test
  comp <- fia_lfa_create()
  expect_true(fia_lfa_configure(comp, '{"channel":"G"}'))
  pkt <- fia_lfa_compute(comp, img, frame_index = 1L, timestamp_ms = 0.0)
  expect_s3_class(pkt, "fia_result_packet")
  expect_s3_class(pkt$overlays, "fia_roi_set")
  expect_true(is.list(pkt$status))

  fia_release(img, grad, sat, comp)
})

test_that("Morphology, LabelImageI32, Vector ROIs, composable fia_features() & parallel parity", {
  w <- 180; h <- 150
  r_mat <- outer(seq_len(h) - 1, seq_len(w) - 1, function(y, x) x + 2 * y)
  g_mat <- outer(seq_len(h) - 1, seq_len(w) - 1, function(y, x) 200 - 0.5 * x)
  b_mat <- matrix(42, nrow = h, ncol = w)
  rgb <- fia_combine(r = as_fia_image(r_mat), g = as_fia_image(g_mat), b = as_fia_image(b_mat))

  # Create 80 circular Vector ROIs and rasterize into LabelImageI32
  rois <- fia_roi_set(lapply(seq_len(80), function(i) {
    fia_roi_circle(cx = 10 + ((i - 1) %% 10) * 16, cy = 10 + ((i - 1) %/% 10) * 16, radius = 5, id = i)
  }))
  labels <- fia_rois_to_labels(rois, w, h)
  expect_s3_class(labels, "fia_labels")
  expect_equal(fia_meta(labels)$num_labels, 80L)

  # Composable + feature spec with custom R function
  feats <- fia_features() +
    fia_feat_shape(c("area", "centroid_x", "centroid_y", "circularity", "solidity")) +
    fia_feat_intensity(c("mean", "sd", "median", "q90")) +
    fia_feat_moments() +
    fia_feat_custom("p50_plus1", function(px) stats::median(px) + 1)

  # Multi-channel fia_image auto-prefixes r_, g_, b_!
  dt1 <- fia_measure_regions(rgb, labels, features = feats, threads = 1L)
  dt4 <- fia_measure_regions(rgb, labels, features = feats, threads = 4L)
  expect_true(data.table::is.data.table(dt1))
  expect_equal(nrow(dt1), 80L)
  expect_true(all(c("label_id", "area", "r_mean", "g_mean", "b_mean", "r_p50_plus1") %in% names(dt1)))
  expect_equal(dt1$b_mean, rep(42, 80), tolerance = 1e-4)
  expect_equal(dt1$r_mean, dt4$r_mean, tolerance = 1e-5)
  expect_equal(dt1$r_median, dt4$r_median, tolerance = 1e-5)
  expect_equal(dt1$circularity, dt4$circularity, tolerance = 1e-5)

  # Standalone quick helpers + morphology round-trip
  mask <- fia_labels_to_mask(labels, 1L)
  expect_equal(fia_region_mean(rgb$b, mask), 42, tolerance = 1e-4)
  expect_equal(fia_region_mean(rgb$b, NULL), 42, tolerance = 1e-4)
  px1 <- fia_masked_pixels(rgb$b, labels, id = 1L)
  expect_equal(length(px1), dt1$area[1])

  # Watershed splits two touching circles
  m_touch <- matrix(0, nrow = 80, ncol = 100)
  for (y in 0:79) for (x in 0:99) {
    if (hypot <- sqrt((x - 30)^2 + (y - 40)^2) <= 12 || sqrt((x - 50)^2 + (y - 40)^2) <= 12) {
      m_touch[y + 1, x + 1] <- 1
    }
  }
  mk_t <- fia_mask_from_matrix(m_touch)
  ws <- fia_watershed_distance_labels(mk_t, min_peak_distance = 8L, min_peak_height = 5)
  expect_equal(fia_meta(ws)$num_labels, 2L)
  traced <- fia_labels_to_rois(ws, simplify = TRUE)
  expect_s3_class(traced, "fia_roi_set")
  expect_equal(length(traced), 2L)

  fia_release(rgb, labels, mask, mk_t, ws)
})

test_that("DAG fia_workflow(): cross-step refs, R math, cached prev_run, disk storage, fia_run_table", {
  # Synthetic 2-blob image
  mat <- matrix(15, nrow = 80, ncol = 100)
  mat[15:35, 15:35] <- 200
  mat[45:65, 55:75] <- 180
  raw_img <- as_fia_image(mat)

  wf <- fia_workflow("demo") +
    fia_step("blur",   fia_gaussian_blur_2d(input, sigma_x = 1.0)) +
    fia_step("thresh", fia_compute_otsu_threshold(blur) * 0.9) +
    fia_step("mask",   fia_threshold_mask(blur, thresh) |> fia_fill_holes_mask()) +
    fia_step("labels", fia_label_connected_components(mask, min_area = 20L)) +
    fia_step("tbl",    fia_measure_regions(input, labels)) +
    fia_step("rois",   fia_labels_to_rois(labels))

  res1 <- fia_run(wf, raw_img)
  expect_s3_class(res1, "fia_run_result")
  expect_equal(nrow(res1$tbl), 2L)
  expect_equal(length(res1$rois), 2L)

  # Swap ONLY "tbl" step and verify upstream steps are reused from cache!
  wf2 <- wf + fia_replace("tbl", fia_measure_regions(input, labels, features = fia_features() + fia_feat_shape("area")))
  res2 <- fia_run(wf2, prev_run = res1)
  expect_true(isTRUE(attr(res2, "cached")[["blur"]]))
  expect_true(isTRUE(attr(res2, "cached")[["mask"]]))
  expect_true(isTRUE(attr(res2, "cached")[["labels"]]))
  expect_false(isTRUE(attr(res2, "cached")[["tbl"]]))
  expect_equal(names(res2$tbl), c("label_id", "area"))

  # Disk-backed storage + lazy fia_file_ref reload + zero residual C++ RAM
  fia_release(res1, res2, raw_img)
  gc(FALSE)
  before_handles <- fia_mem_stats()$live_handles

  img_file <- tempfile(fileext = ".png")
  out_dir <- tempfile("fia_disk_")
  on.exit(unlink(c(img_file, out_dir), recursive = TRUE), add = TRUE)
  tmp_im <- as_fia_image(mat)
  fia_write_image(tmp_im, img_file)
  fia_release(tmp_im)

  res_disk <- fia_run(wf, img_file, storage = "disk", out_dir = out_dir, sample_id = "S01", preview = TRUE)
  expect_s3_class(res_disk$mask, "fia_file_ref")
  expect_s3_class(res_disk$labels, "fia_file_ref")
  expect_true(file.exists(res_disk$mask$path))
  expect_true(file.exists(res_disk$labels$path))
  expect_true(file.exists(file.path(out_dir, "workflow.json")))
  # Verify named image/label handles were deterministically released immediately (without GC),
  # and total handles drop to 0 after GC frees the unnamed pipe intermediate!
  bc <- fia_mem_stats()$by_class
  expect_null(bc$fia_channel_f32)
  expect_null(bc$fia_labels)
  gc(FALSE)
  expect_equal(fia_mem_stats()$live_handles, before_handles)

  # Reload lazily from fia_file_ref
  reloaded_lbl <- fia_load(res_disk$labels)
  expect_s3_class(reloaded_lbl, "fia_labels")
  expect_equal(fia_meta(reloaded_lbl)$num_labels, 2L)
  fia_release(reloaded_lbl)

  # N-dimensional data.table batch run + unified fia_inspect() HTML generation
  exp_dt <- data.table::data.table(
    sample_id = c("S1", "S2"),
    condition = c("ctrl", "drug"),
    z_depth   = c(1L, 2L),
    img_path  = c(img_file, img_file)
  )
  res_dt <- fia_run_table(wf, exp_dt, input_col = "img_path", extract = c("tbl", "rois"),
                          id_col = "sample_id", storage = "disk", out_dir = out_dir)
  expect_true(data.table::is.data.table(res_dt))
  expect_true(all(c("run", "tbl", "rois") %in% names(res_dt)))

  # Native data.table by= and := assignment via fia_run_dt() with unquoted keep = .(...)
  # Build cleanly using wf_sub$prof$signal (RStudio autocomplete form!)
  wf_sub <- wf +
    fia_step("prof", fia_extract_line_profile(blur, p1 = c(10, 25), p2 = c(90, 25), band_width = 5))
  wf_sub <- wf_sub +
    fia_step("als",  fia_baseline_als(wf_sub$prof$signal, lambda = 1e3, p = 0.01)) +
    fia_step("stats", list(
      mean = fia_region_mean(blur, NULL),
      n_obj = nrow(tbl),
      qc = list(pass = TRUE, tag = "ok")
    ))

  # Static RStudio $ tab-completion BEFORE running workflow!
  expect_true(all(c("blur", "prof", "als", "stats") %in% utils::.DollarNames(wf_sub, "")))
  expect_true(all(c("signal", "x", "y") %in% utils::.DollarNames(wf_sub$prof, "")))
  expect_true(all(c("baseline", "corrected") %in% utils::.DollarNames(wf_sub$als, "")))
  expect_true(all(c("mean", "n_obj", "qc") %in% utils::.DollarNames(wf_sub$stats, "")))

  # 5-currency tool catalog & wiring discovery
  t_wf <- fia_list_tools()
  t_all <- fia_list_tools(type = "all")
  expect_true(nrow(t_all) > nrow(t_wf))
  expect_true(all(t_wf$type == "workflow"))
  t_vec <- fia_list_tools(accepts = wf_sub$prof$signal)
  expect_true("fia_baseline_als" %in% t_vec$r_name)
  expect_true("fia_find_peaks_window_auc" %in% t_vec$r_name)
  expect_s3_class(fia_schema(wf_sub), "data.table")

  # Case A: Unquoted keep = .(blur, prof$signal, als) -> unnamed `als` auto-unpacks!
  dt_unpacked <- exp_dt[, fia_run_dt(wf_sub, img_path, keep = .(blur, prof$signal, als)),
                        by = .(sample_id, condition, z_depth)]
  expect_true(all(c("blur", "prof.signal", "als.baseline", "als.corrected", "als.iterations") %in% names(dt_unpacked)))
  expect_s3_class(dt_unpacked$blur[[1]], "fia_image")
  expect_true(is.numeric(dt_unpacked$prof.signal[[1]]) && length(dt_unpacked$prof.signal[[1]]) > 10L)
  expect_true(is.integer(dt_unpacked$als.iterations))
  fia_release(dt_unpacked$blur)

  # Case B: Named unquoted keep = .(blur = blur, myprof = prof$signal, alsObject = als) -> `alsObject` stays packaged!
  dt_pkg <- exp_dt[, fia_run_dt(wf_sub, img_path, keep = .(blur = blur, myprof = prof$signal, alsObject = als)),
                   by = .(sample_id, condition, z_depth)]
  expect_equal(names(dt_pkg), c("sample_id", "condition", "z_depth", "blur", "myprof", "alsObject"))
  expect_s3_class(dt_pkg$alsObject[[1]], "fia_result")
  expect_true("corrected" %in% names(dt_pkg$alsObject[[1]]))
  fia_release(dt_pkg$blur)

  # Case C: Quoted strings inside .() + I() packaging + wf$ prefix + arbitrary R expression!
  dt_q <- exp_dt[, fia_run_dt(wf_sub, img_path, keep = .(myprof = "prof$signal", alsObject = "als", n_cells = nrow(tbl), I(stats))),
                 by = .(sample_id, condition, z_depth)]
  expect_equal(names(dt_q), c("sample_id", "condition", "z_depth", "myprof", "alsObject", "n_cells", "stats"))
  expect_equal(dt_q$n_cells, c(2L, 2L))
  expect_true(is.list(dt_q$stats[[1]]) && isTRUE(dt_q$stats[[1]]$qc$pass))

  # Case D: In-place := assignment + deterministic C++ handle cleanup (only kept blur handles survive!)
  dt_cols <- data.table::copy(exp_dt)
  gc(FALSE)
  h_before <- fia_mem_stats()$live_handles
  dt_cols[, c("mean_val", "tbl", "filteredImg", "rois") :=
            fia_run_dt(wf_sub, img_path, keep = .(stats$mean, tbl, blur, rois)),
          by = .(sample_id, condition, z_depth)]
  gc(FALSE) # collects the unnamed |> intermediate inside step "mask"
  expect_equal(fia_mem_stats()$live_handles - h_before, 2L) # Only 2 kept blur handles!
  expect_true(is.numeric(dt_cols$mean_val) && length(dt_cols$mean_val) == 2L)
  expect_s3_class(dt_cols$filteredImg[[1]], "fia_image")
  expect_true(data.table::is.data.table(dt_cols$tbl[[1]]))
  expect_s3_class(dt_cols$rois[[1]], "fia_roi_set")
  fia_release(dt_cols$filteredImg)
  expect_equal(fia_mem_stats()$live_handles, h_before)

  # Case E: unpack = "all" recursively expands nested JSON-like maps (stats.qc.pass, stats.qc.tag) + include_run
  dt_flat <- exp_dt[, fia_run_dt(wf_sub, img_path, keep = .(thresh, stats, tbl),
                                 unpack = "all", include_run = TRUE),
                    by = .(sample_id, condition, z_depth)]
  expect_true(all(c("run", "thresh", "stats.mean", "stats.n_obj", "stats.qc.pass", "stats.qc.tag", "tbl") %in% names(dt_flat)))
  expect_true(is.numeric(dt_flat$stats.mean) && is.integer(dt_flat$stats.n_obj))
  expect_true(is.logical(dt_flat$stats.qc.pass) && all(dt_flat$stats.qc.pass))
  expect_equal(dt_flat$stats.qc.tag, c("ok", "ok"))
  expect_equal(dt_flat$stats.n_obj, c(2L, 2L))

  # Static fia_view() + overlays to temp PNG device
  view_png <- tempfile(fileext = ".png")
  on.exit(unlink(view_png), add = TRUE)
  grDevices::png(view_png, width = 300, height = 240)
  v <- fia_view(res_disk$blur) + fia_layer_labels(res_disk$labels) + fia_layer_rois(res_disk$rois)
  print(v)
  grDevices::dev.off()
  expect_true(file.exists(view_png) && file.info(view_png)$size > 500)

  # Interactive fia_inspect() across all 3 levels (view, run, n-D data.table)
  h1 <- fia_inspect(v, open = FALSE)
  h2 <- fia_inspect(res_disk, open = FALSE)
  h3 <- fia_inspect(res_dt, open = FALSE)
  on.exit(unlink(c(h1, h2, h3)), add = TRUE)
  expect_true(file.exists(h1) && file.info(h1)$size > 5000)
  expect_true(file.exists(h2) && file.info(h2)$size > 5000)
  expect_true(file.exists(h3) && file.info(h3)$size > 5000)

  # Verify embedded JavaScript parses cleanly in Node (catches any JS syntax errors!)
  if (nzchar(Sys.which("node"))) {
    js_ok <- system2("node", c("-e", shQuote(paste0(
      'const fs=require("fs"); const html=fs.readFileSync(', jsonlite::toJSON(h3, auto_unbox = TRUE), ',"utf8");',
      'const m=html.match(/<script>([\\s\\S]*?)<\\/script>/); if(!m) process.exit(2); new Function(m[1]);'
    ))))
    expect_equal(js_ok, 0L)
  }
})

test_that("4-layer memory safety: released handle error, fia_with_scope, and auto-GC watermark", {
  img <- as_fia_image(matrix(1, nrow = 100, ncol = 100))
  fia_release(img)
  expect_error(fia_sample_bilinear(img, 5, 5), "Null or released")

  # fia_with_scope releases temporary intermediates not returned
  gc(FALSE)
  base_h <- fia_mem_stats()$live_handles
  mean_val <- fia_with_scope({
    a <- as_fia_image(matrix(42, nrow = 100, ncol = 100))
    b <- fia_gaussian_blur_2d(a, sigma_x = 1.0)
    fia_region_mean(b, NULL)
  })
  expect_equal(mean_val, 42, tolerance = 1e-4)
  expect_equal(fia_mem_stats()$live_handles, base_h)

  # Auto-GC watermark keeps naive for-loop bounded without manual fia_release()!
  old_lim <- fia_mem_limit()
  on.exit(fia_mem_limit(old_lim), add = TRUE)
  fia_mem_limit(4.0) # 4 MB watermark
  before_gcs <- fia_mem_stats()$auto_gc_runs
  for (i in seq_len(40)) {
    # Each 512x512 float32 image is 1 MB -> 40 MB total without GC
    tmp <- as_fia_image(matrix(as.numeric(i), nrow = 512, ncol = 512))
  }
  rm(tmp)
  st <- fia_mem_stats()
  expect_gt(st$auto_gc_runs, before_gcs)
  expect_lt(st$live_mb, 12.0)
  gc(FALSE)
})

test_that("Real image from test_data loads, splits channels, runs workflow & inspect cleanly", {
  real_img_path <- "/Users/jaywarrick/Documents/GitHub/C-Library-FastImageAnalysis/test_data/public/wikimedia_lfa/NHS_COVID-19_Rapid_Antigen_Test_Kit_1.jpg"
  skip_if_not(file.exists(real_img_path), "Real test_data image not found")

  img <- fia_read_image(real_img_path)
  expect_s3_class(img, "fia_image")
  expect_equal(fia_channels(img), c("r", "g", "b"))
  expect_gt(fia_meta(img)$width, 100L)
  expect_gt(fia_meta(img)$height, 100L)

  # Downsample & inspect color composite + individual channels
  ds_g <- fia_downsample_to_max_dim(img$g, 400L)$image
  m <- fia_threshold_otsu_mask(ds_g) |> fia_morph_close_mask(2L) |> fia_fill_holes_mask()
  lbl <- fia_label_connected_components(m, min_area = 50L)
  dt <- fia_measure_regions(ds_g, lbl)
  expect_true(data.table::is.data.table(dt))
  expect_gte(nrow(dt), 1L)

  h_real <- fia_inspect(img, max_dim = 400L, open = FALSE)
  on.exit(unlink(h_real), add = TRUE)
  expect_true(file.exists(h_real) && file.info(h_real)$size > 10000)

  fia_release(img, ds_g, m, lbl)
})
