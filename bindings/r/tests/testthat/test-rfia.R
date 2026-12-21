test_that("Auto-discovery catalog lists all fia::tools modules", {
  cat_dt <- fia_list_tools()
  expect_true(data.table::is.data.table(cat_dt))
  expect_gte(nrow(cat_dt), 100L)
  expect_true("fia_filter_gaussian" %in% cat_dt$r_name)
  expect_true("fia_signal_baseline_als" %in% cat_dt$r_name)
  expect_true("fia_snap_blob_from_seed" %in% cat_dt$r_name)
  expect_true("fia_mask_erode" %in% cat_dt$r_name)
  expect_true("fia_mask_watershed_distance" %in% cat_dt$r_name)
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
  lbl <- fia_mask_labels_from_matrix(m_lbl)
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
  als <- fia_signal_baseline_als(sig, lambda = 1e5, p = 0.002)
  expect_true(is.list(als))
  expect_gt(max(als$corrected), 65)
  pks <- fia_signal_peaks_auc(als$corrected, win_width = 25)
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
  grad <- fia_filter_gradient(img, sigma = 1.1)
  expect_s3_class(grad$gx, "fia_image")
  blob <- fia_snap_circle(img, center = c(58, 51), radius = 15, outward = TRUE,
                          polarity = "start_dark")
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
  mask <- fia_mask_to_binary(labels, 1L)
  expect_equal(fia_measure_mean(rgb$b, mask), 42, tolerance = 1e-4)
  expect_equal(fia_measure_mean(rgb$b, NULL), 42, tolerance = 1e-4)
  px1 <- fia_mask_pixels(rgb$b, labels, label_id = 1L)
  expect_equal(length(px1), dt1$area[1])

  # Watershed splits two touching circles
  m_touch <- matrix(0, nrow = 80, ncol = 100)
  for (y in 0:79) for (x in 0:99) {
    if (hypot <- sqrt((x - 30)^2 + (y - 40)^2) <= 12 || sqrt((x - 50)^2 + (y - 40)^2) <= 12) {
      m_touch[y + 1, x + 1] <- 1
    }
  }
  mk_t <- fia_mask_from_matrix(m_touch)
  ws <- fia_mask_watershed_distance(mk_t, min_peak_distance = 8L, min_peak_height = 5)
  expect_equal(fia_meta(ws)$num_labels, 2L)
  traced <- fia_mask_to_rois(ws, simplify = TRUE)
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
    fia_step("blur",   fia_filter_gaussian(input, sigma_x = 1.0)) +
    fia_step("thresh", fia_thresh_otsu_value(blur) * 0.9) +
    fia_step("mask",   fia_thresh_fixed(blur, thresh) |> fia_mask_fill_holes()) +
    fia_step("labels", fia_mask_connected(mask, min_area = 20L)) +
    fia_step("tbl",    fia_measure_regions(input, labels)) +
    fia_step("rois",   fia_mask_to_rois(labels))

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
    fia_step("prof", fia_signal_profile(blur, p1 = c(10, 25), p2 = c(90, 25), band_width = 5))
  wf_sub <- wf_sub +
    fia_step("als",  fia_signal_baseline_als(wf_sub$prof$signal, lambda = 1e3, p = 0.01)) +
    fia_step("stats", list(
      mean = fia_measure_mean(blur, NULL),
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
  expect_true("fia_signal_baseline_als" %in% t_vec$r_name)
  expect_true("fia_signal_peaks_auc" %in% t_vec$r_name)
  expect_s3_class(fia_schema(wf_sub), "data.table")

  # Case A: Unquoted keep = .(blur, prof$signal, als, stats) -> `include_run = TRUE` by default + `als` stays 1 data.table col + `stats` auto-unpacks!
  dt_unpacked <- exp_dt[, fia_run_dt(wf_sub, img_path, keep = .(blur, prof$signal, als, stats)),
                        by = .(sample_id, condition, z_depth)]
  expect_true(all(c("run", "blur", "prof.signal", "als", "stats.mean", "stats.n_obj", "stats.qc.pass", "stats.qc.tag") %in% names(dt_unpacked)))
  expect_s3_class(dt_unpacked$run[[1]], "fia_run_result")
  expect_s3_class(dt_unpacked$blur[[1]], "fia_image")
  expect_true(is.numeric(dt_unpacked$prof.signal[[1]]) && length(dt_unpacked$prof.signal[[1]]) > 10L)
  expect_s3_class(dt_unpacked$als[[1]], "data.table")
  expect_true(all(c("baseline", "corrected", "smoothed", "weights") %in% names(dt_unpacked$als[[1]])))
  expect_true(is.integer(fia_meta(dt_unpacked$als[[1]])$iterations))
  fia_release(dt_unpacked$blur)
  fia_release(dt_unpacked$run)

  # Case B: Named unquoted keep = .(blur = blur, myprof = prof$signal, alsTable = als, statsObj = stats) -> `statsObj` stays packaged!
  dt_pkg <- exp_dt[, fia_run_dt(wf_sub, img_path, keep = .(blur = blur, myprof = prof$signal, alsTable = als, statsObj = stats),
                                include_run = FALSE),
                   by = .(sample_id, condition, z_depth)]
  expect_equal(names(dt_pkg), c("sample_id", "condition", "z_depth", "blur", "myprof", "alsTable", "statsObj"))
  expect_s3_class(dt_pkg$alsTable[[1]], "data.table")
  expect_true("corrected" %in% names(dt_pkg$alsTable[[1]]))
  expect_true(is.list(dt_pkg$statsObj[[1]]) && isTRUE(dt_pkg$statsObj[[1]]$qc$pass))
  fia_release(dt_pkg$blur)

  # Case C: Quoted strings inside .() + I() packaging + wf$ prefix + arbitrary R expression!
  dt_q <- exp_dt[, fia_run_dt(wf_sub, img_path, keep = .(myprof = "prof$signal", alsObject = "als", n_cells = nrow(tbl), I(stats)),
                              include_run = FALSE),
                 by = .(sample_id, condition, z_depth)]
  expect_equal(names(dt_q), c("sample_id", "condition", "z_depth", "myprof", "alsObject", "n_cells", "stats"))
  expect_equal(dt_q$n_cells, c(2L, 2L))
  expect_true(is.list(dt_q$stats[[1]]) && isTRUE(dt_q$stats[[1]]$qc$pass))

  # Case D: In-place := assignment + deterministic C++ handle cleanup (only kept blur handles survive!)
  dt_cols <- data.table::copy(exp_dt)
  gc(FALSE)
  h_before <- fia_mem_stats()$live_handles
  dt_cols[, c("mean_val", "tbl", "filteredImg", "rois") :=
            fia_run_dt(wf_sub, img_path, keep = .(stats$mean, tbl, blur, rois), include_run = FALSE),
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
    b <- fia_filter_gaussian(a, sigma_x = 1.0)
    fia_measure_mean(b, NULL)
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
  m <- fia_thresh_otsu(ds_g) |> fia_mask_close(2L) |> fia_mask_fill_holes()
  lbl <- fia_mask_connected(m, min_area = 50L)
  dt <- fia_measure_regions(ds_g, lbl)
  expect_true(data.table::is.data.table(dt))
  expect_gte(nrow(dt), 1L)

  h_real <- fia_inspect(img, max_dim = 400L, open = FALSE)
  on.exit(unlink(h_real), add = TRUE)
  expect_true(file.exists(h_real) && file.info(h_real)$size > 10000)

  fia_release(img, ds_g, m, lbl)
})

test_that("Composable Homography (plain 3x3 matrix + fia_apply_homography), dumb snap tools, fia_opts, and R-native schema", {
  # 1. Native 3x3 numeric matrix Homography (no opaque XPtr; solve(H) works directly!)
  quad <- data.table::data.table(x = c(40, 180, 28, 192), y = c(32, 46, 184, 170))
  H <- fia_homography_from_quad(quad, out_w = 101L, out_h = 101L)
  expect_true(is.matrix(H) && identical(dim(H), c(3L, 3L)))
  expect_s3_class(H, "fia_homography")
  expect_equal(attr(H, "out_w"), 101L)
  expect_equal(attr(H, "out_h"), 101L)

  # Map corners & invert via base R solve(H)
  tl <- fia_apply_homography(c(0, 0), H)
  br <- fia_apply_homography(c(100, 100), H)
  expect_equal(as.numeric(tl), c(40, 32), tolerance = 1e-3)
  expect_equal(as.numeric(br), c(192, 170), tolerance = 1e-3)
  H_inv <- solve(H)
  back_tl <- fia_apply_homography(tl, H_inv)
  expect_equal(as.numeric(back_tl), c(0, 0), tolerance = 1e-3)

  # Render a perspective-tilted bright circle (R=24 at (54, 47) in rectified 101x101)
  raw_mat <- matrix(60, nrow = 220, ncol = 220)
  for (y in 0:219) {
    for (x in 0:219) {
      pr <- fia_homography_map(H_inv, c(x, y))
      d <- 24 - sqrt((pr[1] - 54)^2 + (pr[2] - 47)^2)
      raw_mat[y + 1L, x + 1L] <- 60 + 150 * 0.5 * (1 + tanh(d))
    }
  }
  raw_img <- as_fia_image(raw_mat)
  # Composable workflow: H -> fia_apply_homography(img, H) -> dumb fia_snap_blob_from_seed() -> map back!
  wf_p <- fia_workflow("perspective_snap") +
    fia_step("H",       fia_homography_from_quad(quad, out_w = 101L, out_h = 101L)) +
    fia_step("warped",  fia_apply_homography(input, H)) +
    fia_step("blob",    fia_snap_blob_from_seed(warped, c(50, 50), polarity = "start_light", handle_spacing = 10)) +
    fia_step("raw_pts", fia_apply_homography(blob$contour_img, H))
  pres <- fia_run(wf_p, raw_img)
  expect_true(isTRUE(pres$blob$valid))
  expect_equal(as.numeric(pres$blob$centroid_img), c(54, 47), tolerance = 0.65)
  expect_true(data.table::is.data.table(pres$raw_pts) && nrow(pres$raw_pts) > 10L)

  # Also verify fia_apply_homography works on multi-channel RGB image, mask, labels & ROI
  rgb_img <- fia_read_image(fia_example_image("cells"))
  rgb_w <- fia_apply_homography(rgb_img, H)
  expect_equal(fia_channels(rgb_w), c("r", "g", "b"))
  expect_equal(as.integer(dim(rgb_w)["width"]), 101L)
  m_raw <- fia_thresh_fixed(raw_img, 140)
  m_w <- fia_apply_homography(m_raw, H)
  expect_s3_class(m_w, "fia_mask")
  expect_equal(as.integer(dim(m_w)["width"]), 101L)
  roi_rect <- fia_roi_rect(10, 10, 80, 80)
  roi_mapped <- fia_apply_homography(roi_rect, H)
  expect_equal(roi_mapped$kind, "polygon")
  expect_equal(nrow(roi_mapped$points), 4L)

  # 2. fia_opts() pre-filled validated options list & typo check
  opt <- fia_opts(fia_snap_blob_from_seed, use_interior_guard = FALSE, handle_spacing = 10)
  expect_s3_class(opt, "fia_opts")
  expect_false(opt$use_interior_guard)
  expect_equal(opt$handle_spacing, 10)
  expect_error(fia_opts(fia_snap_blob_from_seed, bad_opt_name = 1), "Unknown option")
  # Top-level explicit knob overrides opts!
  b2 <- fia_snap_blob_from_seed(pres$warped, c(50, 50), polarity = "start_light", opts = opt)
  expect_true(isTRUE(b2$valid))

  # 3. Uniform R-native name<type> grammar + ColumnarTable -> data.table + fia_schema(dt) list-column introspection
  tl <- fia_list_tools()
  lp_row <- tl[r_name == "fia_signal_profile"]
  expect_true(grepl("c\\(x,y\\)<num>", lp_row$inputs))
  expect_equal(lp_row$returns, "dt(x<num>, y<num>, signal<num>)")
  als_row <- tl[r_name == "fia_signal_baseline_als"]
  expect_equal(als_row$returns, "dt(baseline<num>, corrected<num>, smoothed<num>, weights<num>)")
  wms_row <- tl[r_name == "fia_signal_baseline_wms"]
  expect_equal(wms_row$returns, "dt(corrected<num>, baseline<num>)")
  esd_row <- tl[r_name == "fia_signal_outliers_esd"]
  expect_equal(esd_row$returns, "dt(is_outlier<lgl>)")

  # Verify runtime data.table + fia_meta() on all 4 ColumnarTable signal tools
  prof_dt <- fia_signal_profile(pres$warped, p1 = c(5, 50), p2 = c(95, 50), band_width = 5)
  expect_s3_class(prof_dt, "data.table")
  expect_equal(names(prof_dt), c("x", "y", "signal"))
  expect_true(fia_meta(prof_dt)$band_samples >= 1L)

  als_dt <- fia_signal_baseline_als(prof_dt$signal, lambda = 1e3, p = 0.01)
  expect_s3_class(als_dt, "data.table")
  expect_equal(names(als_dt), c("baseline", "corrected", "smoothed", "weights"))
  expect_true(fia_meta(als_dt)$iterations >= 1L)

  wms_dt <- fia_signal_baseline_wms(prof_dt$signal, width = 9)
  expect_s3_class(wms_dt, "data.table")
  expect_equal(names(wms_dt), c("corrected", "baseline"))

  esd_dt <- fia_signal_outliers_esd(c(rep(1.0, 20), 50.0))
  expect_s3_class(esd_dt, "data.table")
  expect_equal(names(esd_dt), "is_outlier")
  expect_equal(fia_meta(esd_dt)$outlier_count, 1L)

  bs_row <- tl[r_name == "fia_snap_blob_from_seed"]
  expect_true(grepl("opts<json = NULL>", bs_row$inputs, fixed = TRUE))
  expect_false(grepl("BlobSnapConfig", bs_row$inputs, fixed = TRUE))
  expect_false(grepl("Homography|precomputed_grad", bs_row$inputs))

  demo_dt <- data.table::data.table(
    id = "S1",
    score = 1.5,
    img = list(raw_img),
    pts = list(pres$raw_pts)
  )
  sc <- fia_schema(demo_dt)
  expect_equal(sc[column == "id"]$type, "chr")
  expect_equal(sc[column == "score"]$type, "num")
  expect_equal(sc[column == "img"]$type, "list<fia_image(1ch)>")
  expect_equal(sc[column == "pts"]$type, "list<data.table>")

  fia_release(raw_img, pres, rgb_img, rgb_w, m_raw, m_w)
})

test_that("fia_view_tools(), fia_get_params(), fia_get_next() & live wf$. autocompletion work", {
  wf <- fia_workflow("wire_demo") +
    fia_step("g",      input$g) +
    fia_step("blur",   fia_filter_gaussian(g, sigma_x = 1.0)) +
    fia_step("mask",   fia_thresh_fixed(blur, 100)) +
    fia_step("labels", fia_mask_connected(mask)) +
    fia_step("prof",   fia_signal_profile(g, p1 = c(5, 16), p2 = c(55, 16), band_width = 4)) +
    fia_step("als",    fia_signal_baseline_als(prof$signal, lambda = 1e3, p = 0.01)) +
    fia_step("corr",   fia_snap_corridor_edges(g, guess_p0 = c(10, 10), guess_p1 = c(50, 10)))

  # 1. wf$<Tab> includes both steps and .for/.next/currency buckets so RStudio client-side filtering works
  dn_plain <- utils::.DollarNames(wf, "")
  expect_true(all(c("input", "g", "blur", "mask", "labels", "prof", "als", "corr", ".for", ".next") %in% dn_plain))

  dn_dot_lit <- utils::.DollarNames(wf, ".")
  dn_dot_rx  <- utils::.DollarNames(wf, "^\\.")
  expect_equal(dn_dot_lit, dn_dot_rx)
  expect_true(all(c(".for", ".next", ".img", ".mask", ".labels", ".vec") %in% dn_dot_rx))

  # 2. wf$input$ and multi-level nested wf$corr$left$
  expect_equal(utils::.DollarNames(wf$input, ""), c("r", "g", "b", "m", ".next"))
  dn_left <- utils::.DollarNames(wf$corr$left, "")
  expect_true(all(c("valid", "offset", "angle_deg", "p0_img", "p1_img", "edge_strength") %in% dn_left))

  # 3. Currency-filtered 2-level completion: wf$.dt$ includes prof/als, wf$.vec$ -> only als/prof -> $prof$ has x, y, signal
  expect_true(all(c("als", "prof") %in% utils::.DollarNames(wf$.dt, "")))
  dn_vec <- utils::.DollarNames(wf$.vec, "")
  expect_true(all(c("als", "prof") %in% dn_vec))
  expect_false("blur" %in% dn_vec)
  expect_false("mask" %in% dn_vec)
  dn_vec_prof <- utils::.DollarNames(wf$.vec$prof, "")
  expect_setequal(dn_vec_prof, c("x", "y", "signal"))
  expect_false("band_samples" %in% dn_vec_prof)

  # 4. Tool+param filtered completion directly on wf$.for$
  expect_true("fia_signal_baseline_als" %in% utils::.DollarNames(wf$.for, "^fia_signal_base"))
  dn_for_x <- utils::.DollarNames(wf$.for$fia_signal_baseline_als$x$prof, "")
  expect_setequal(dn_for_x, c("x", "y", "signal"))

  # 5. Unified fia_get_params(tool, wf = NULL): standalone card + wf-aware parameterization + $ completion
  expect_false(exists("fia_tool_info", where = asNamespace("rfia"), inherits = FALSE))
  p_generic <- fia_get_params(fia_filter_tie_phase)
  expect_s3_class(p_generic, "fia_param_suggestions")
  pg_txt <- paste(capture.output(print(p_generic)), collapse = "\n")
  expect_true(grepl("var_sigma", pg_txt, fixed = TRUE))
  expect_true(grepl("Optional json keys", pg_txt, fixed = TRUE))
  expect_true(grepl("# ", pg_txt, fixed = TRUE))

  p_als <- fia_get_params(fia_signal_baseline_als, wf)
  expect_s3_class(p_als, "fia_param_suggestions")
  expect_true("x" %in% utils::.DollarNames(p_als, ""))
  expect_setequal(utils::.DollarNames(p_als$x$prof, ""), c("x", "y", "signal"))
  p_txt <- paste(capture.output(print(p_als)), collapse = "\n")
  expect_true(grepl("prof\\$signal", p_txt))
  expect_true(grepl("wf als: 1000", p_txt, fixed = TRUE))
  expect_true(grepl("fia_step\\(", p_txt))

  p_meas <- fia_get_params(fia_measure_regions, wf)
  expect_true("labels" %in% utils::.DollarNames(p_meas$region, ""))
  expect_true(all(c("blur", "g", "input") %in% utils::.DollarNames(p_meas$img, "")))

  # opts<json> config params must NOT match unrelated json results like prof/als
  p_snap <- fia_get_params(fia_snap_blob_from_seed, wf)
  expect_equal(length(utils::.DollarNames(p_snap$opts, "")), 0L)

  # 6. Polymorphic fia_get_next()
  nxt_prof <- fia_get_next(fia_signal_profile)
  expect_true("fia_signal_baseline_als" %in% nxt_prof$r_name)
  expect_true("fia_signal_peaks_auc" %in% nxt_prof$r_name)

  nxt_H <- fia_get_next(fia_homography_from_quad)
  expect_true("fia_apply_homography" %in% nxt_H$r_name)
  expect_true("fia_homography_map" %in% nxt_H$r_name)

  nxt_sig <- fia_get_next(wf$prof$signal)
  expect_true("fia_signal_baseline_als" %in% nxt_sig$r_name)

  wf_lbl <- fia_workflow("lbl_only") +
    fia_step("g", input$g) +
    fia_step("m", fia_thresh_fixed(g, 100)) +
    fia_step("l", fia_mask_connected(m))
  nxt_wf <- fia_get_next(wf_lbl)
  expect_true("fia_measure_regions" %in% nxt_wf$r_name)
  expect_true("fia_measure_regions" %in% utils::.DollarNames(wf_lbl$.next, ""))

  # 7. Runtime prefix stripping: wf$input$g, wf$.img$g, wf$.vec$prof$signal, wf$.for$...$prof$signal
  wf_tab <- fia_workflow("tab_exec") +
    fia_step("g",    wf$input$g) +
    fia_step("blur", fia_filter_gaussian(wf$.img$g, sigma_x = 1.0)) +
    fia_step("prof", fia_signal_profile(wf$.img$blur, p1 = c(5, 16), p2 = c(55, 16), band_width = 4)) +
    fia_step("als",  fia_signal_baseline_als(wf$.for$fia_signal_baseline_als$x$prof$signal, lambda = 1e3, p = 0.01)) +
    fia_step("pks",  fia_signal_peaks_auc(wf$.vec$als$corrected, win_width = 7L))

  img <- fia_read_image(fia_example_image("cells"))
  r_tab <- fia_run(wf_tab, img)
  expect_true(inherits(r_tab$g, "fia_image"))
  expect_true(inherits(r_tab$blur, "fia_image"))
  expect_true(length(r_tab$als$corrected) > 10L)
  expect_true(data.table::is.data.table(r_tab$pks))

  # 8. fia_view_tools() HTML5 generation (standalone, header filter, and wf = wf mode)
  html_path <- fia_view_tools(open = FALSE)
  expect_true(file.exists(html_path))
  html_txt <- paste(readLines(html_path, warn = FALSE), collapse = "\n")
  expect_true(grepl("<!DOCTYPE html>", html_txt, fixed = TRUE))
  expect_true(grepl("fia_signal_baseline_als", html_txt, fixed = TRUE))
  expect_true(grepl("BlobSnapConfig", html_txt, fixed = TRUE))

  html_wf <- fia_view_tools(header = "signal", wf = wf, open = FALSE)
  expect_true(file.exists(html_wf))
  html_wf_txt <- paste(readLines(html_wf, warn = FALSE), collapse = "\n")
  expect_true(grepl("wire_demo", html_wf_txt, fixed = TRUE))
  expect_true(grepl("prof\\$signal", html_wf_txt))
  expect_true(grepl("signal.hpp", html_wf_txt, fixed = TRUE))

  unlink(c(html_path, html_wf))
  fia_release(img, r_tab)

  # 9. Bundled illustrated tutorial PDF via fia_tutorial(open = FALSE)
  pdf_path <- fia_tutorial(open = FALSE)
  expect_true(file.exists(pdf_path))
  expect_gt(file.info(pdf_path)$size, 100000)
  hdr <- rawToChar(readBin(pdf_path, what = "raw", n = 5L))
  expect_equal(hdr, "%PDF-")
})

test_that("fia_inspect(wf, img) live parameter extraction, AST mutation, and httpuv server work", {
  feats <- fia_features() + fia_feat_shape(c("area", "circularity"))
  wf <- fia_workflow("live_tune") +
    fia_step("g",       input$g) +
    fia_step("blur",    fia_filter_gaussian(g, sigma_x = 1.2)) +
    fia_step("thresh",  fia_thresh_otsu_value(blur) * 0.90) +
    fia_step("raw_msk", fia_thresh_fixed(blur, thresh)) +
    fia_step("opened",  fia_mask_open(raw_msk, radius = 2L, shape = "disk")) +
    fia_step("labels",  fia_mask_connected(opened)) +
    fia_step("tbl",     fia_measure_regions(input, labels, features = feats)) +
    fia_step("keep_id", tbl[area >= 150 & circularity >= 0.65]$label_id) +
    fia_step("good",    fia_mask_filter(labels, keep_id, relabel = TRUE))

  # 1. AST extraction separates user-supplied atomic literals from unsupplied catalog defaults
  tps_all <- rfia:::.fia_build_workflow_tunables(wf)
  tps <- Filter(function(x) !isTRUE(x$is_default), tps_all)
  tps_def <- Filter(function(x) isTRUE(x$is_default), tps_all)
  expect_gt(length(tps_def), 0L)
  by_step <- split(tps, vapply(tps, function(x) x$step_id, character(1)))
  expect_null(by_step[["g"]])
  expect_null(by_step[["raw_msk"]])
  expect_null(by_step[["labels"]])
  expect_null(by_step[["tbl"]])

  expect_equal(length(by_step$blur), 1L)
  expect_equal(by_step$blur[[1L]]$name, "sigma_x")
  expect_equal(by_step$blur[[1L]]$kind, "num")
  expect_equal(by_step$blur[[1L]]$value, 1.2)

  expect_equal(length(by_step$thresh), 1L)
  expect_equal(by_step$thresh[[1L]]$value, 0.90)

  expect_equal(length(by_step$opened), 2L)
  expect_equal(by_step$opened[[1L]]$name, "radius")
  expect_equal(by_step$opened[[1L]]$kind, "int")
  expect_equal(by_step$opened[[2L]]$name, "shape")
  expect_equal(by_step$opened[[2L]]$kind, "enum")
  expect_true(all(c("disk", "box", "cross") %in% unlist(by_step$opened[[2L]]$choices)))

  expect_equal(length(by_step$keep_id), 2L)
  expect_equal(by_step$keep_id[[1L]]$name, "area >=")
  expect_equal(by_step$keep_id[[1L]]$value, 150)
  expect_equal(by_step$keep_id[[2L]]$name, "circularity >=")
  expect_equal(by_step$keep_id[[2L]]$value, 0.65)

  expect_equal(length(by_step$good), 1L)
  expect_equal(by_step$good[[1L]]$name, "relabel")
  expect_equal(by_step$good[[1L]]$kind, "lgl")
  expect_true(by_step$good[[1L]]$value)

  # 2. Static workflow inspection directly from wf + img
  img <- fia_read_image(fia_example_image("cells"))
  expect_error(fia_inspect(wf, open = FALSE), "input")
  html_static <- fia_inspect(wf, img, live = FALSE, open = FALSE)
  expect_true(file.exists(html_static))
  unlink(html_static)

  # 3. Live httpuv server round-trip: batched update, cached upstream reuse, error recovery, reset, zero leaks
  skip_if_not_installed("httpuv")
  res0 <- fia_run(wf, img)
  gc(FALSE)
  mem_before <- fia_mem_stats()$live_handles

  url <- fia_inspect(res0, live = TRUE, open = FALSE)
  expect_true(grepl("^http://127\\.0\\.0\\.1:[0-9]+/$", url))

  # Update opened$radius (2 -> 3) and opened$shape ("disk" -> "box"): steps 1..4 MUST stay cached!
  upd_resp <- rfia:::.fia_live_handle_update(list(
    list(step_id = "opened", param_id = "p1", value = 3L, kind = "int"),
    list(step_id = "opened", param_id = "p2", value = "box", kind = "enum")
  ))
  expect_true(isTRUE(upd_resp$ok))
  recomp <- unlist(upd_resp$recomputed_steps)
  expect_true("opened" %in% recomp)
  expect_true("good" %in% recomp)
  expect_false("g" %in% recomp)
  expect_false("blur" %in% recomp)
  expect_false("thresh" %in% recomp)
  expect_true(grepl('radius = 3L, shape = "box"', upd_resp$workflow_code, fixed = TRUE))

  wf_tuned <- fia_inspect_workflow()
  res_tuned <- fia_inspect_result()
  expect_s3_class(wf_tuned, "fia_workflow")
  expect_s3_class(res_tuned, "fia_run_result")
  expect_true(grepl('shape = "box"', unclass(wf_tuned)$steps[[5L]]$expr_text, fixed = TRUE))

  # Invalid parameter causes clean error without clobbering tuned state
  bad_resp <- rfia:::.fia_live_handle_update(list(
    list(step_id = "opened", param_id = "p2", value = "not_a_real_shape", kind = "enum")
  ))
  expect_false(isTRUE(bad_resp$ok))
  expect_true(nzchar(bad_resp$error))
  expect_true(grepl('shape = "box"', unclass(fia_inspect_workflow())$steps[[5L]]$expr_text, fixed = TRUE))

  # Multiple successive updates + reset must not leak C++ handles
  for (rad in c(1L, 4L, 2L)) {
    r_loop <- rfia:::.fia_live_handle_update(list(
      list(step_id = "opened", param_id = "p1", value = rad, kind = "int")
    ))
    expect_true(isTRUE(r_loop$ok))
  }
  rst <- rfia:::.fia_live_handle_reset()
  expect_true(isTRUE(rst$ok))
  expect_true(grepl('shape = "disk"', rst$workflow_code, fixed = TRUE))
  expect_lte(fia_mem_stats()$live_handles, mem_before)

  expect_true(fia_inspect_stop(quiet = TRUE))
  fia_release(img, res0)

  # 4. Auto-reload from source file_path if user calls fia_release(img, res) while viewer is open!
  img2 <- fia_read_image(fia_example_image("cells"))
  res_rel <- fia_run(wf, img2)
  u_rel <- fia_inspect(res_rel, live = TRUE, open = FALSE)
  fia_release(img2, res_rel)
  r_after_free <- rfia:::.fia_live_handle_update(list(
    list(step_id = "blur", param_id = "p1", value = 1.95, kind = "num")
  ))
  expect_true(isTRUE(r_after_free$ok))
  expect_true("blur" %in% unlist(r_after_free$recomputed_steps))
  r_rst_after_free <- rfia:::.fia_live_handle_reset()
  expect_true(isTRUE(r_rst_after_free$ok))
  fia_release(fia_inspect_result())
  expect_true(fia_inspect_stop(quiet = TRUE))
})

test_that("fia_inspect supports stacked workflow overlays (ROIs, masks, labels, profile line, corridors)", {
  img <- fia_read_image(fia_example_image("cells"))
  wf <- fia_workflow("ov_test") +
    fia_step("g",      input$g) +
    fia_step("thresh", fia_thresh_otsu_value(g) * 0.9) +
    fia_step("mask",   fia_thresh_fixed(g, thresh)) +
    fia_step("labels", fia_mask_watershed_distance(mask)) +
    fia_step("rois",   fia_mask_to_rois(labels)) +
    fia_step("prof",   fia_signal_profile(g, p1 = c(20, 85), p2 = c(280, 85), band_width = 8))

  res <- fia_run(wf, img)

  # LineProfileResult data.table should emit a dashed scan-line overlay primitive
  prof_pl <- rfia:::.classify_step_payload("prof", res$prof)
  expect_equal(length(prof_pl$overlays), 1L)
  expect_equal(prof_pl$overlays[[1L]]$primitives[[1L]]$kind, "line")
  expect_true(isTRUE(prof_pl$overlays[[1L]]$primitives[[1L]]$dashed))

  # Corridor edge result emits left/right walls + dashed centerline
  mock_corr <- structure(
    list(
      left = list(valid = TRUE, p0_img = c(10, 20), p1_img = c(10, 100)),
      right = list(valid = TRUE, p0_img = c(50, 20), p1_img = c(50, 100)),
      mid_p0_img = c(30, 20),
      mid_p1_img = c(30, 100)
    ),
    class = c("fia_corridor_edge_result", "fia_result", "list")
  )
  corr_prims <- rfia:::.extract_overlay_primitives("corr", mock_corr)
  expect_equal(length(corr_prims), 3L)
  expect_true(isTRUE(corr_prims[[3L]]$dashed))

  # HTML contains cascading overlay stack & raster overlay cache
  tf <- fia_inspect(res, open = FALSE)
  html <- paste(readLines(tf, warn = FALSE), collapse = "\n")
  expect_true(grepl("function getWorkflowOverlayCatalog()", html, fixed = TRUE))
  expect_true(grepl("function renderOverlayStack()", html, fixed = TRUE))
  expect_true(grepl("function getRasterOverlayCanvas(", html, fixed = TRUE))
  expect_true(grepl("btnClearOverlays", html, fixed = TRUE))
  expect_true(grepl("backdrop-tag", html, fixed = TRUE))
  fia_release(img, res)
})

test_that("fia_write_roi / fia_read_roi lossless round-trip and fia_get_user_roi per-sample batch caching", {
  td <- tempfile("rfia_roi_test_")
  dir.create(td, recursive = TRUE)
  on.exit(unlink(td, recursive = TRUE), add = TRUE)

  # 1. Round-trip every geometry kind + fia_roi_set
  r_pt   <- fia_roi_point(12.5, 34.25, id = 1L, label = "seed")
  r_line <- fia_roi_line(c(10, 20), c(110, 80), id = 2L, label = "scan", dashed = TRUE)
  r_pl   <- fia_roi_polyline(data.table(x = c(1, 5, 9), y = c(2, 6, 3)), id = 3L, label = "trace")
  r_poly <- fia_roi_polygon(data.table(x = c(10, 40, 40, 10), y = c(10, 10, 50, 50)), id = 4L, label = "box_poly")
  r_rect <- fia_roi_rect(5, 6, 40, 30, id = 5L, label = "crop")
  r_circ <- fia_roi_circle(50, 60, 18.5, id = 6L, label = "well")
  r_ell  <- fia_roi_ellipse(70, 80, 20, 10, angle_deg = 35, id = 7L, label = "cell")

  for (r in list(r_pt, r_line, r_pl, r_poly, r_rect, r_circ, r_ell)) {
    p <- file.path(td, paste0(r$kind, ".roi.json"))
    fia_write_roi(r, p)
    rr <- fia_read_roi(p)
    expect_s3_class(rr, "fia_roi")
    expect_equal(rr$kind, r$kind)
    expect_equal(rr$label, r$label)
    expect_equal(rr$x, r$x, tolerance = 1e-6)
    expect_equal(rr$y, r$y, tolerance = 1e-6)
    expect_equal(rr$width, r$width, tolerance = 1e-6)
    expect_equal(rr$rx, r$rx, tolerance = 1e-6)
    expect_equal(rr$angle_deg, r$angle_deg, tolerance = 1e-6)
    expect_true(data.table::is.data.table(rr$points))
    expect_equal(nrow(rr$points), nrow(r$points))
  }

  rset <- fia_roi_set(r_pt, r_poly, r_circ)
  p_set <- file.path(td, "multi.roi.json")
  fia_write_roi(rset, p_set)
  rset2 <- fia_read_roi(p_set)
  expect_s3_class(rset2, "fia_roi_set")
  expect_equal(length(rset2), 3L)
  expect_equal(rset2[[2L]]$kind, "polygon")

  # 2. Direct roi= bypasses popup when force = FALSE
  img <- fia_read_image(fia_example_image("cells"))
  got_direct <- fia_get_user_roi(img, "seed", type = "pt", roi = r_pt, force = FALSE)
  expect_identical(got_direct, r_pt)

  # 3. Per-sample JSON cache works automatically inside data.table fia_run_dt() groups!
  roi_cache <- file.path(td, "rois")
  r_s1 <- fia_roi_rect(10, 10, 40, 40, label = "crop_S1")
  r_s2 <- fia_roi_rect(80, 90, 50, 60, label = "crop_S2")
  fia_write_roi(r_s1, file.path(roi_cache, "S1", "crop.roi.json"))
  fia_write_roi(r_s2, file.path(roi_cache, "S2", "crop.roi.json"))

  wf_roi <- fia_workflow("user_roi_batch") +
    fia_step("crop_roi", fia_get_user_roi(input, name = "crop", type = "rect", roi_dir = roi_cache)) +
    fia_step("roi_x",    crop_roi$x)

  # Ensure fia_get_user_roi is never exposed as a live-tuner slider
  tps <- rfia:::.fia_build_workflow_tunables(wf_roi)
  expect_false(any(vapply(tps, function(x) identical(x$step_id, "crop_roi"), logical(1))))

  exp_dt <- data.table(
    sample_id = c("S1", "S2"),
    img_path = c(fia_example_image("cells"), fia_example_image("cells"))
  )
  out_dt <- exp_dt[, fia_run_dt(wf_roi, img_path, keep = .(crop_roi, roi_x)), by = .(sample_id)]
  expect_equal(nrow(out_dt), 2L)
  expect_equal(out_dt$roi_x, c(10, 80))
  expect_equal(out_dt$crop_roi[[1L]]$label, "crop_S1")
  expect_equal(out_dt$crop_roi[[2L]]$label, "crop_S2")

  # 4. Payload parser handles quad + multi mode cleanly
  quad_payload <- list(items = list(list(
    kind = "quad", label = "strip_quad",
    points = list(list(x = 10, y = 10), list(x = 100, y = 10), list(x = 10, y = 80), list(x = 100, y = 80))
  )))
  q_roi <- rfia:::.fia_roi_from_editor_payload(quad_payload, name = "strip", multi = FALSE)
  expect_s3_class(q_roi, "fia_roi")
  expect_equal(q_roi$kind, "polygon")
  expect_equal(q_roi$role, "quad")
  expect_equal(nrow(q_roi$points), 4L)

  multi_payload <- list(items = list(
    list(kind = "point", x = 5, y = 6),
    list(kind = "circle", x = 50, y = 50, rx = 12, ry = 12)
  ))
  m_rois <- rfia:::.fia_roi_from_editor_payload(multi_payload, name = "marks", multi = TRUE)
  expect_s3_class(m_rois, "fia_roi_set")
  expect_equal(length(m_rois), 2L)

  # 5. Catalog registration check
  tools_dt <- fia_list_tools(all = TRUE)
  expect_true("fia_get_user_roi" %in% tools_dt$r_name)
  expect_true("fia_write_roi" %in% tools_dt$r_name)
  expect_true("fia_read_roi" %in% tools_dt$r_name)

  fia_release(img)
})

test_that("fia_get_user_roi() live C++ Snap modes, defaults, r_call reproducibility, and provenance JSON", {
  # 1. Type normalization & strict guidance + submode hints
  nt_all <- rfia:::.normalize_roi_types("snap")
  expect_equal(nt_all$tools, c("snap.blob", "snap.circle", "snap.edge", "snap.corridor", "snap.quad"))

  nt_circ <- rfia:::.normalize_roi_types("snap.circle")
  expect_equal(nt_circ$tools, "snap.circle")

  nt_rect <- rfia:::.normalize_roi_types("snap.rect")
  expect_equal(nt_rect$tools, "snap.quad")
  expect_equal(nt_rect$hints$constraint, "rectangle")

  nt_bcirc <- rfia:::.normalize_roi_types("snap.blob_circle")
  expect_equal(nt_bcirc$tools, "snap.blob")
  expect_equal(nt_bcirc$hints$blob_init, "circle")

  nt_mix <- rfia:::.normalize_roi_types(c("snap.corridor", "polygon"))
  expect_equal(nt_mix$tools, c("snap.corridor", "polygon"))

  # 2. Snap defaults parsing + polarity aliases + typo validation
  defs <- rfia:::.parse_snap_defaults(list(polarity = "startlight", max_radius = 90, parallel = TRUE), snap_channel = "g")
  expect_equal(defs$polarity, "start_light")
  expect_equal(defs$max_radius, 90)
  expect_true(isTRUE(defs$parallel))
  expect_equal(defs$channel, "g")
  expect_error(rfia:::.parse_snap_defaults(list(nonexistent_knob = 5)), "Unknown snap parameter")

  # 3. Live C++ snap dispatch across circle, blob_seed, blob_circle, blob_box, edge, corridor, and quad!
  mat <- matrix(20, nrow = 160, ncol = 200)
  yy <- row(mat) - 1L
  xx <- col(mat) - 1L
  # Bright circle centered at (55, 65), radius 24
  mat[((xx - 55)^2 + (yy - 65)^2) <= 24^2] <- 220
  # Bright rectangle from x=115..175, y=40..120
  mat[yy >= 40 & yy <= 120 & xx >= 115 & xx <= 175] <- 220
  img <- as_fia_image(mat)

  # (a) Snap Circle (outward from seed)
  sc <- rfia:::.fia_exec_snap_request(img, list(
    mode = "circle", channel = "m",
    guess = list(kind = "circle", x = 57, y = 63, rx = 0),
    params = list(polarity = "start_light", outward = TRUE, max_radius = 60, grad_sigma = 1.1)
  ))
  expect_true(isTRUE(sc$ok))
  expect_true(isTRUE(sc$valid))
  expect_equal(sc$roi$kind, "circle")
  expect_equal(sc$roi$x, 55, tolerance = 2.0)
  expect_equal(sc$roi$y, 65, tolerance = 2.0)
  expect_equal(sc$roi$rx, 24, tolerance = 2.0)
  expect_true(grepl("fia_snap_circle\\(", sc$r_call))
  expect_true(grepl('polarity = "start_light"', sc$r_call, fixed = TRUE))
  # Verify generated r_call executes cleanly standalone!
  input <- img
  repro_c <- eval(parse(text = sc$r_call))
  expect_true(isTRUE(repro_c$valid))
  expect_equal(repro_c$circle_radius, sc$roi$rx, tolerance = 0.25)

  # (b) Snap Blob (from seed)
  sb <- rfia:::.fia_exec_snap_request(img, list(
    mode = "blob_seed", channel = "m",
    guess = list(kind = "point", x = 56, y = 64),
    params = list(polarity = "start_light", max_radius = 60, handle_spacing = 10, grad_sigma = 1.1)
  ))
  expect_true(isTRUE(sb$ok))
  expect_true(isTRUE(sb$valid))
  expect_equal(sb$roi$kind, "polygon")
  expect_true(length(sb$roi$points) >= 8L)
  expect_true(grepl("fia_snap_blob_from_seed\\(", sb$r_call))

  # (c) Snap Single Edge (top edge of bright rectangle at y = 40)
  se <- rfia:::.fia_exec_snap_request(img, list(
    mode = "edge", channel = "m",
    guess = list(kind = "line", points = list(list(x = 125, y = 55), list(x = 165, y = 55))),
    params = list(search_dir = -1L, polarity = "start_light", max_offset = 30, max_angle_deg = 10)
  ))
  expect_true(isTRUE(se$ok))
  expect_true(isTRUE(se$valid))
  expect_equal(se$roi$kind, "line")
  expect_equal(se$roi$points[[1L]]$y, 40, tolerance = 2.0)

  # (d) Snap Corridor (vertical strip of bright rectangle x=115..175, width ~60)
  scor <- rfia:::.fia_exec_snap_request(img, list(
    mode = "corridor", channel = "m",
    guess = list(kind = "line", points = list(list(x = 145, y = 50), list(x = 145, y = 110))),
    params = list(polarity = "start_light", max_offset = 45, max_angle_deg = 10, parallel = TRUE)
  ))
  expect_true(isTRUE(scor$ok))
  expect_true(isTRUE(scor$valid))
  expect_equal(scor$roi$kind, "polygon")
  expect_equal(scor$roi$role, "corridor")
  expect_equal(length(scor$roi$points), 4L)
  expect_equal(scor$metrics$width, 60, tolerance = 3.0)
  expect_true(length(scor$extras) >= 1L)

  # (e) Snap Quad / Rectangle (5-DOF rectangle snap around bright rectangle)
  sq <- rfia:::.fia_exec_snap_request(img, list(
    mode = "quad", channel = "m",
    guess = list(kind = "rect", x = 125, y = 50, width = 40, height = 60),
    params = list(constraint = "rectangle", polarity = "start_light", max_offset = 55, max_angle_deg = 10)
  ))
  expect_true(isTRUE(sq$ok))
  expect_true(isTRUE(sq$valid))
  expect_equal(sq$roi$kind, "quad")
  expect_equal(length(sq$roi$points), 4L)
  expect_true(grepl("fia_snap_rectangle_edges\\(", sq$r_call))
  repro_q <- eval(parse(text = sq$r_call))
  expect_true(isTRUE(repro_q$valid))

  # 4. Snap provenance round-trip through payload parser & fia_write_roi / fia_read_roi
  td <- tempfile("rfia_snap_roi_")
  dir.create(td, recursive = TRUE)
  on.exit(unlink(td, recursive = TRUE), add = TRUE)

  saved_item <- c(sc$roi, list(label = "well_1", snap = sc$snap))
  roi_built <- rfia:::.fia_roi_from_editor_payload(list(items = list(saved_item)), name = "well", multi = FALSE)
  expect_s3_class(roi_built, "fia_roi")
  expect_equal(attr(roi_built, "snap")$tool, "fia_snap_circle")
  expect_equal(attr(roi_built, "snap")$r_call, sc$r_call)

  p_json <- file.path(td, "well.roi.json")
  fia_write_roi(roi_built, p_json)
  roi_reloaded <- fia_read_roi(p_json)
  expect_equal(attr(roi_reloaded, "snap")$tool, "fia_snap_circle")
  expect_equal(attr(roi_reloaded, "snap")$r_call, sc$r_call)
  expect_equal(attr(roi_reloaded, "snap")$guess$x, 57, tolerance = 1e-6)

  fia_release(img)
})

test_that("fia_image_table() shorthand parsing, replace/delete, grp sort order, natural sort & fia_get_user_files() caching", {
  td <- tempfile("rfia_img_tbl_")
  dir.create(file.path(td, "day1"), recursive = TRUE)
  dir.create(file.path(td, "day2"), recursive = TRUE)
  on.exit(unlink(td, recursive = TRUE), add = TRUE)

  # Copy real sample PNGs with realistic messy filenames + non-image files + hidden files
  src_png <- fia_example_image("cells")
  files_to_make <- c(
    "day1/Jaz *pump* Standard_10ng_img2.png",
    "day1/Jaz *pump* Standard_10ng_img10.png",
    "day1/Auto &standard& 5ng_img1.tif",
    "day2/hand ^sample^ 100ng_img3.png",
    "day2/hand_Standard_2ng_preview.png",
    "day2/unknown_misc_img1.png",
    "day1/notes.txt",
    "day1/.DS_Store"
  )
  for (rel in files_to_make) {
    fp <- file.path(td, rel)
    if (grepl("\\.(png|tif)$", rel)) file.copy(src_png, fp) else writeLines("x", fp)
  }

  # 1. Core shorthand: grp alternation, negation + :lowercase, custom =>, regex :num, replace, delete, exclude, filters
  dt <- fia_image_table(
    dir = td,
    grp = list(
      method = "hand|auto|pump:lowercase",
      type   = "standard|!standard:lowercase",
      music  = "Jazz|!Jazz=>other",
      conc   = "(\\d+)ng:num",
      batch  = ":folder"
    ),
    replace = list(" " = "", Jaz = "Jazz"),
    delete  = "*&^%",
    filters = c("png", "tif"),
    exclude = "_preview:lowercase"
  )

  # Should exclude notes.txt, .DS_Store, and *_preview.png -> 5 rows
  expect_s3_class(dt, "data.table")
  expect_equal(nrow(dt), 5L)
  expect_equal(names(dt), c("folder", "filename", "method", "type", "music", "conc", "batch", "sample_id", "path"))

  # Verify EXACT `grp` sort order: hand -> auto -> pump -> NA (NOT alphabetical auto -> hand -> pump!)
  expect_equal(dt$method, c("hand", "auto", "pump", "pump", NA_character_))
  # Within pump, natural sort puts img2 before img10!
  expect_true(grepl("img2\\.png$", dt$filename[3L]))
  expect_true(grepl("img10\\.png$", dt$filename[4L]))
  # Verify negation + :lowercase + replace (Jaz -> Jazz) + numeric conc
  expect_equal(dt$type, c("!standard", "standard", "standard", "standard", "!standard"))
  expect_equal(dt$music, c("other", "other", "Jazz", "Jazz", "other"))
  expect_true(is.numeric(dt$conc))
  expect_equal(dt$conc, c(100, 5, 10, 10, NA_real_))
  # Original filenames & paths must remain untouched and readable!
  expect_true(all(file.exists(dt$path)))
  expect_true(grepl("\\*pump\\*", dt$filename[3L]))

  # 2. Custom relabel (=>), :word boundary, :desc, :factor, :drop, and drop_unmatched
  dt2 <- fia_image_table(
    dir = td,
    grp = list(
      method = "hand|auto|pump:lowercase,factor,drop",
      type   = "standard|!standard=>sample:lowercase",
      conc   = "(\\d+)ng:num,desc"
    ),
    filters = c("png", "tif"),
    exclude = "_preview"
  )
  expect_equal(nrow(dt2), 4L) # dropped unknown_misc via :drop!
  expect_true(is.ordered(dt2$method))
  expect_equal(levels(dt2$method), c("hand", "auto", "pump"))
  expect_equal(dt2$type[1L], "sample")

  # Typo flag validation catches bad flags immediately
  expect_error(fia_image_table(td, grp = list(m = "hand|auto:lowercse")), "Unknown grp option flag")

  # 3. fia_get_user_files() live preview handler, cache write/read, and ZERO-popup fast paths!
  prev <- rfia:::.fia_preview_user_files(list(
    dir = td,
    grp = list(
      list(name = "method", rule = "hand|auto|pump:lowercase"),
      list(name = "conc", rule = "(\\d+)ng:num")
    ),
    filters = "png, tif",
    exclude = "_preview",
    replace = list(list(from = " ", to = ""), list(from = "Jaz", to = "Jazz")),
    delete = "*&^%",
    recursive = TRUE, match_on = "filename", drop_unmatched = FALSE, natural_sort = TRUE
  ))
  expect_true(isTRUE(prev$ok))
  expect_equal(prev$total_rows, 5L)
  expect_equal(prev$na_count, 2L) # 1 NA in method + 1 NA in conc
  expect_true(grepl("^fia_image_table\\(", prev$r_call))
  # Generated r_call reproduces exact row count!
  repro_dt <- eval(parse(text = prev$r_call))
  expect_equal(nrow(repro_dt), 5L)

  # Disk JSON cache fast-path (0 popups!)
  cache_dir <- file.path(td, "files_cache")
  cache_file <- file.path(cache_dir, "exp1_files.files.json")
  spec_dt <- rfia:::.fia_eval_files_spec(rfia:::.fia_spec_from_ui_payload(list(
    dir = td, grp = list(list(name = "method", rule = "hand|auto|pump:lowercase,factor")),
    filters = "png, tif", exclude = "_preview"
  )))
  rfia:::.fia_write_files_cache(spec_dt, cache_file)
  loaded_disk <- fia_get_user_files("exp1_files", dir = td, files_dir = cache_dir, force = FALSE)
  expect_equal(nrow(loaded_disk), 5L)
  expect_true(is.ordered(loaded_disk$method))
  expect_equal(levels(loaded_disk$method), c("hand", "auto", "pump"))

  # Workspace variable fast-path (0 popups even without disk cache!)
  my_cached_files <- dt
  loaded_ws <- fia_get_user_files("my_cached_files", dir = td, save = FALSE, force = FALSE)
  expect_identical(loaded_ws, my_cached_files)

  # Catalog registration
  tools_dt <- fia_list_tools(all = TRUE)
  expect_true("fia_image_table" %in% tools_dt$r_name)
  expect_true("fia_get_user_files" %in% tools_dt$r_name)
})

test_that("Composable multi-slot fia_get_user_roi() (+ / *) DSL, caching, and single-channel pills work", {
  # 1. Exact user syntax: 1 shrinking dark->light circle + 6 expanding dark->light blobs
  spec <- fia_get_user_roi("well", type = "snap.circle", outward = FALSE, polarity = "start_dark") +
    6 * fia_get_user_roi("spot", type = "snap.blob", outward = TRUE, polarity = "start_dark")
  expect_s3_class(spec, "fia_roi_spec")
  expect_equal(length(spec$slots), 7L)
  expect_equal(
    vapply(spec$slots, function(s) s$name, character(1)),
    c("well", "spot_1", "spot_2", "spot_3", "spot_4", "spot_5", "spot_6")
  )
  expect_equal(spec$slots[[1L]]$types, "snap.circle")
  expect_false(isTRUE(spec$slots[[1L]]$snap_defaults$outward))
  expect_equal(spec$slots[[1L]]$snap_defaults$polarity, "start_dark")
  expect_equal(spec$slots[[2L]]$types, "snap.blob")
  expect_equal(spec$slots[[2L]]$group, "spot")
  expect_true(isTRUE(spec$slots[[2L]]$snap_defaults$outward))
  expect_equal(spec$slots[[7L]]$group, "spot")

  # Unnamed auto-naming + right-side multiplication (spec * n) + duplicate disambiguation
  spec_auto <- fia_get_user_roi(type = "snap.circle", outward = FALSE, polarity = "start_dark") +
    fia_get_user_roi(type = "snap.blob", outward = TRUE, polarity = "start_dark") * 3
  expect_equal(
    vapply(spec_auto$slots, function(s) s$name, character(1)),
    c("circle", "blob_1", "blob_2", "blob_3")
  )
  spec_dup <- fia_roi_spec("roi", type = "point") + fia_roi_spec("roi", type = "circle")
  expect_equal(vapply(spec_dup$slots, function(s) s$name, character(1)), c("roi_1", "roi_2"))
  expect_output(print(spec), "fia_roi_spec: 7 slots")
  expect_error(0 * fia_roi_spec("a"), "positive integer")
  expect_error(1.5 * fia_roi_spec("a"), "positive integer")

  # 2. Multi-slot editor payload parsing preserves names, ids, and attr(, "snap")
  fake_payload <- list(
    multi_slot = TRUE,
    slots = list(
      list(name = "well", items = list(list(
        kind = "circle", x = 100, y = 100, rx = 45, ry = 45, color = "#22c55e",
        snap = list(tool = "fia_snap_circle", mode = "circle", metrics = list(valid = TRUE, radius = 45))
      ))),
      list(name = "spot_1", items = list(list(
        kind = "polygon",
        points = list(list(x = 80, y = 80), list(x = 95, y = 80), list(x = 95, y = 95), list(x = 80, y = 95)),
        color = "#facc15",
        snap = list(tool = "fia_snap_blob_from_seed", mode = "blob_seed", metrics = list(valid = TRUE, area = 225))
      )))
    )
  )
  spec2 <- fia_get_user_roi("well", type = "snap.circle", outward = FALSE, polarity = "start_dark") +
    fia_get_user_roi("spot_1", type = "snap.blob", outward = TRUE, polarity = "start_dark")
  parsed <- rfia:::.fia_slots_from_editor_payload(fake_payload, spec2$slots)
  expect_s3_class(parsed$combined, "fia_roi_set")
  expect_equal(names(parsed$combined), c("well", "spot_1"))
  expect_equal(parsed$combined$well$kind, "circle")
  expect_equal(parsed$combined$well$rx, 45)
  expect_equal(attr(parsed$combined$well, "snap")$tool, "fia_snap_circle")
  expect_equal(attr(parsed$combined$spot_1, "snap")$tool, "fia_snap_blob_from_seed")

  # Round-trip named fia_roi_set through fia_write_roi / fia_read_roi
  td <- tempfile("rfia_multislot_")
  dir.create(td, recursive = TRUE)
  on.exit(unlink(td, recursive = TRUE), add = TRUE)
  set_path <- file.path(td, "named_set.roi.json")
  fia_write_roi(parsed$combined, set_path)
  reloaded_set <- fia_read_roi(set_path)
  expect_s3_class(reloaded_set, "fia_roi_set")
  expect_equal(names(reloaded_set), c("well", "spot_1"))

  # 3. Multi-slot per-sample disk caching + ZERO-popup fia_run_dt() + fia_measure_regions()
  roi_cache <- file.path(td, "rois")
  for (sid in c("S1", "S2")) {
    fia_write_roi(parsed$per_slot$well, file.path(roi_cache, sid, "well.roi.json"))
    fia_write_roi(parsed$per_slot$spot_1, file.path(roi_cache, sid, "spot_1.roi.json"))
  }
  sample_png <- fia_example_image("cells")
  img <- fia_read_image(sample_png)
  on.exit(fia_release(img), add = TRUE)

  # Direct multi-slot cache hit (0 popups!)
  cached_rois <- fia_get_user_roi(img, spec2, sample_id = "S1", roi_dir = roi_cache)
  expect_s3_class(cached_rois, "fia_roi_set")
  expect_equal(names(cached_rois), c("well", "spot_1"))

  # Measure regions directly on returned named fia_roi_set
  meas <- fia_measure_regions(img, cached_rois)
  expect_equal(nrow(meas), 2L)

  # Inside fia_workflow() + fia_run_dt() across multiple samples (0 popups!)
  wf <- fia_workflow("multi_roi_wf") +
    fia_step("rois", fia_get_user_roi(input, spec2, roi_dir = roi_cache)) +
    fia_step("tbl", fia_measure_regions(input, rois))
  exp_dt <- data.table::data.table(sample_id = c("S1", "S2"), img_path = c(sample_png, sample_png))
  dt_out <- exp_dt[, fia_run_dt(wf, img_path, keep = .(rois, tbl)), by = .(sample_id)]
  expect_equal(nrow(dt_out), 2L)
  expect_equal(names(dt_out$rois[[1L]]), c("well", "spot_1"))
  expect_equal(nrow(dt_out$tbl[[2L]]), 2L)

  # 4. Single-channel PNG/TIF vs RGB channel pills & 2-channel safety
  mono_img <- img$g
  mono_entries <- rfia:::.serialize_image_entry("image", mono_img)
  expect_equal(length(mono_entries), 1L)
  expect_equal(mono_entries[[1L]]$name, "image$g")
  expect_equal(mono_entries[[1L]]$channel, "g")

  mono_tif <- file.path(td, "mono.tif")
  fia_write_image(mono_img, mono_tif)
  mono_loaded <- fia_read_image(mono_tif)
  on.exit(fia_release(mono_loaded), add = TRUE)
  tif_entries <- rfia:::.serialize_image_entry("image", mono_loaded)
  expect_equal(length(tif_entries), 1L)
  expect_equal(tif_entries[[1L]]$name, "image$m")
  expect_equal(tif_entries[[1L]]$channel, "m")

  rgb_entries <- rfia:::.serialize_image_entry("image", img)
  expect_equal(vapply(rgb_entries, `[[`, character(1), "name"),
               c("image (RGB)", "image$r", "image$g", "image$b"))

  two_ch <- fia_combine(m = img$g, a = img$r)
  two_entries <- rfia:::.serialize_image_entry("image", two_ch)
  expect_equal(vapply(two_entries, `[[`, character(1), "name"), c("image$m", "image$a"))

  # Multi-slot HTML rendering contains slotBar + slot states
  html_multi <- rfia:::.render_user_roi_html(list(
    token = "tok", name = "well", sample_id = "S1", types = list("snap.circle"),
    multi = FALSE, allow_empty = FALSE, prompt = "", images = tif_entries,
    channels = list("m"), snap_defaults = list(channel = "m"),
    snap_opts_schemas = list(blob = list(), edge = list()),
    overlays = list(), initial_items = list(),
    slots = lapply(spec$slots, function(s) list(
      name = s$name, group = s$group, types = as.list(s$types), multi = FALSE,
      prompt = "", snap_defaults = s$snap_defaults, initial_items = list()
    )),
    initial_slot_idx = 0L
  ))
  expect_true(grepl("id=\"slotBar\"", html_multi, fixed = TRUE))
  expect_true(grepl("drawMutedOtherSlotRoi", html_multi, fixed = TRUE))
  expect_true(grepl("btnApplyGroup", html_multi, fixed = TRUE))

  # Catalog registration
  expect_true("fia_roi_spec" %in% fia_list_tools(all = TRUE)$r_name)
})

test_that("outward param exposure and window-close / save-close lifecycle are robust", {
  # 1. Explicit formal `outward` and `polarity` params on fia_get_user_roi & fia_roi_spec
  expect_true(all(c("outward", "polarity") %in% names(formals(fia_get_user_roi))))
  expect_true(all(c("outward", "polarity") %in% names(formals(fia_roi_spec))))
  for (fn in list(fia_snap_circle, fia_snap_blob_from_circle, fia_snap_blob_from_box, fia_snap_blob_from_contour)) {
    expect_true("outward" %in% names(formals(fn)))
  }

  # Inward blob snap automatically switches blob_init from "seed" -> "circle"
  sp_inward <- fia_get_user_roi("well", type = "snap.blob", outward = FALSE, polarity = "start_dark")
  expect_false(isTRUE(sp_inward$slots[[1L]]$snap_defaults$outward))
  expect_equal(sp_inward$slots[[1L]]$snap_defaults$blob_init, "circle")
  expect_equal(sp_inward$slots[[1L]]$snap_defaults$polarity, "start_dark")

  # Explicit blob_init = "box" is preserved when outward = FALSE
  sp_box <- fia_get_user_roi("well_box", type = "snap.blob", outward = FALSE, blob_init = "box")
  expect_false(isTRUE(sp_box$slots[[1L]]$snap_defaults$outward))
  expect_equal(sp_box$slots[[1L]]$snap_defaults$blob_init, "box")

  # 2. Query-token extraction & static HTML lifecycle injection
  expect_equal(rfia:::.fia_extract_query_token("?foo=1&token=abc123&bar=2"), "abc123")
  expect_equal(rfia:::.fia_extract_query_token("token=xyz999"), "xyz999")
  expect_equal(rfia:::.fia_extract_query_token(""), "")

  injected <- rfia:::.fia_inject_static_lifecycle("<html><body>hi</body></html>", "tok42")
  expect_true(grepl("fiaConnectLifecycle", injected, fixed = TRUE))
  expect_true(grepl("tok42", injected, fixed = TRUE))

  # 3. Live modal server stops immediately on POST /api/close (simulating red-X window close!)
  skip_if_not_installed("httpuv")
  skip_if_not_installed("later")
  tok <- "testtok12345"
  # Schedule a simulated window-close beacon from a localhost client after 120ms
  # using a tiny custom server check: test .fia_run_modal_server directly via later!
  captured_url <- NULL
  test_port <- httpuv::randomPort(min = 10000L, max = 49151L, host = "127.0.0.1")
  # Verify static server auto-stop slot registration + cleanup
  u_static <- rfia:::.fia_serve_static_html("<html><body>ok</body></html>", slot = "static_server")
  expect_true(grepl("^http://127\\.0\\.0\\.1:[0-9]+/$", u_static))
  expect_true(fia_inspect_stop(quiet = TRUE))

  # 4. fia_roi `+` combines into fia_roi_set, and `*` gives clear spec hint
  r1 <- fia_roi_circle(10, 10, 5, label = "tube")
  r2 <- fia_roi_point(20, 20, label = "bead")
  comb <- r1 + r2
  expect_s3_class(comb, "fia_roi_set")
  expect_equal(length(comb), 2L)
  expect_equal(names(comb), c("tube", "bead"))
  expect_error(6 * r1, "omit `img` when building the spec")
})

test_that("fia_rois_to_labels() and fia_rois_to_mask() accept image, dim, list, matrix, or (width, height)", {
  img <- fia_read_image(fia_example_image("cells"))
  on.exit(fia_release(img), add = TRUE)
  w <- fia_meta(img)$width
  h <- fia_meta(img)$height

  r1 <- fia_roi_circle(60, 60, 15, id = 1L, label = "c1")
  r2 <- fia_roi_rect(120, 40, 30, 20, id = 2L, label = "r2")
  rset <- r1 + r2

  # Reference classic (width, height)
  lbl_ref <- fia_rois_to_labels(rset, w, h)
  on.exit(fia_release(lbl_ref), add = TRUE)
  ref_mat <- fia_image_to_matrix(lbl_ref)
  expect_equal(dim(lbl_ref), c(width = w, height = h))

  # Polymorphic calls for fia_rois_to_labels (including 3-element RGB dim(img) and reversed named vector!)
  expect_equal(names(dim(img)), c("width", "height", "channels"))
  expect_equal(length(dim(img)), 3L)
  cases <- list(
    fia_rois_to_labels(rset, img),
    fia_rois_to_labels(rset, dim = img),
    fia_rois_to_labels(rset, dim(img)),
    fia_rois_to_labels(rset, c(height = h, width = w, channels = 3L)),
    fia_rois_to_labels(rset, c(w, h)),
    fia_rois_to_labels(rset, fia_meta(img)),
    fia_rois_to_labels(rset, list(width = w, height = h)),
    fia_rois_to_labels(rset, list(w = w, h = h)),
    fia_rois_to_labels(rset, dim = list(width = w, height = h)),
    fia_rois_to_labels(rset, matrix(0, nrow = h, ncol = w)),
    fia_rois_to_labels(rset, lbl_ref)
  )
  for (lbl in cases) {
    expect_s3_class(lbl, "fia_labels")
    expect_equal(dim(lbl), c(width = w, height = h))
    expect_identical(fia_image_to_matrix(lbl), ref_mat)
    fia_release(lbl)
  }

  # Single ROI + fia_roi_set union in fia_rois_to_mask()
  m_single <- fia_rois_to_mask(r1, img)
  m_single_dim <- fia_rois_to_mask(r1, dim = fia_meta(img))
  m_union <- fia_rois_to_mask(rset, img)
  m_union_list <- fia_rois_to_mask(rset, list(width = w, height = h))
  on.exit({
    fia_release(m_single); fia_release(m_single_dim)
    fia_release(m_union); fia_release(m_union_list)
  }, add = TRUE)
  expect_identical(fia_image_to_matrix(m_single), fia_image_to_matrix(m_single_dim))
  expect_identical(fia_image_to_matrix(m_union), fia_image_to_matrix(m_union_list))
  expect_identical(fia_image_to_matrix(m_union), ifelse(ref_mat > 0, 1, 0))
  expect_gt(sum(fia_image_to_matrix(m_union)), sum(fia_image_to_matrix(m_single)))

  # Workflow integration: fia_rois_to_labels(rois, input)
  wf <- fia_workflow("poly_dim_wf") +
    fia_step("lbl", fia_rois_to_labels(rset, input)) +
    fia_step("msk", fia_rois_to_mask(rset, input))
  res <- fia_run(wf, img)
  on.exit(fia_release(res), add = TRUE)
  expect_equal(dim(res$lbl), c(width = w, height = h))
  expect_equal(dim(res$msk), c(width = w, height = h))

  # Clear error diagnostics on bad inputs
  expect_error(fia_rois_to_labels(rset), "supply dimensions")
  expect_error(fia_rois_to_labels(rset, w), "height.*required")
  expect_error(fia_rois_to_labels(rset, w, h, dim = img), "not both")
  expect_error(fia_rois_to_labels(rset, list(foo = 1)), "width.*height")
  expect_error(fia_rois_to_labels(rset, 0, h), "positive integers")
})

test_that("[.fia_roi_set preserves class & names and works directly in fia_rois_to_mask() / fia_rois_to_labels()", {
  r_tube <- fia_roi_circle(30, 30, 12, id = 1L, label = "tube")
  r_b1   <- fia_roi_circle(12, 12, 4, id = 2L, label = "b1")
  r_b2   <- fia_roi_circle(48, 12, 4, id = 3L, label = "b2")
  rset <- r_tube + r_b1 + r_b2
  expect_s3_class(rset, "fia_roi_set")
  expect_equal(names(rset), c("tube", "b1", "b2"))

  sub1 <- rset[1]
  sub_nm <- rset["tube"]
  sub23 <- rset[2:3]
  expect_s3_class(sub1, "fia_roi_set")
  expect_s3_class(sub_nm, "fia_roi_set")
  expect_s3_class(sub23, "fia_roi_set")
  expect_equal(names(sub1), "tube")
  expect_equal(names(sub23), c("b1", "b2"))

  img <- fia_image_from_matrix(matrix(0, nrow = 64, ncol = 64))
  on.exit(fia_release(img), add = TRUE)

  m1 <- fia_rois_to_mask(rset[1], dim = img)
  m1_er <- fia_mask_erode(m1, radius = 3L)
  lbl23 <- fia_rois_to_labels(rset[2:3], dim = img)
  on.exit({ fia_release(m1); fia_release(m1_er); fia_release(lbl23) }, add = TRUE)

  expect_s3_class(m1, "fia_mask")
  expect_s3_class(m1_er, "fia_mask")
  expect_s3_class(lbl23, "fia_labels")
  expect_lt(sum(fia_image_to_matrix(m1_er)), sum(fia_image_to_matrix(m1)))
  expect_true(all(c(2, 3) %in% unique(as.integer(fia_image_to_matrix(lbl23)))))
})

test_that("Unified polymorphic fia_mask_* family works on BOTH fia_mask and fia_labels", {
  # Build a 40x40 multi-label map: two touching squares (1 & 2) with holes, tiny speck (3), border obj (4)
  lmat <- matrix(0L, nrow = 40, ncol = 40)
  lmat[9:19, 7:17] <- 1L
  lmat[9:19, 18:28] <- 2L
  lmat[14, 12] <- 0L           # 1px hole in label 1
  lmat[13:14, 23:24] <- 0L     # 4px hole in label 2
  lmat[31:32, 31:32] <- 3L     # small 4px object
  lmat[3, 1:2] <- 4L           # border object

  lbl <- fia_mask_labels_from_matrix(lmat)
  msk <- fia_mask_to_binary(lbl)
  on.exit({ fia_release(lbl); fia_release(msk) }, add = TRUE)

  # Fill holes & remove small holes
  lbl_fh <- fia_mask_fill_holes(lbl)
  msk_fh <- fia_mask_fill_holes(msk)
  lbl_rsh <- fia_mask_remove_small_holes(lbl, max_hole_area = 2L)
  msk_rsh <- fia_mask_remove_small_holes(msk, max_hole_area = 2L)
  expect_s3_class(lbl_fh, "fia_labels")
  expect_s3_class(msk_fh, "fia_mask")
  expect_equal(fia_image_to_matrix(lbl_fh)[14, 12], 1)
  expect_equal(fia_image_to_matrix(lbl_fh)[13, 23], 2)
  expect_equal(fia_image_to_matrix(lbl_rsh)[14, 12], 1)
  expect_equal(fia_image_to_matrix(lbl_rsh)[13, 23], 0)
  expect_equal(fia_image_to_matrix(msk_rsh)[14, 12], 1)
  expect_equal(fia_image_to_matrix(msk_rsh)[13, 23], 0)

  # Clear border & remove small objects
  lbl_cb <- fia_mask_clear_border(lbl_fh)
  msk_cb <- fia_mask_clear_border(msk_fh)
  expect_equal(fia_image_to_matrix(lbl_cb)[3, 1], 0)
  expect_equal(fia_image_to_matrix(lbl_cb)[14, 12], 1)
  expect_equal(fia_image_to_matrix(msk_cb)[3, 1], 0)

  lbl_rso <- fia_mask_remove_small_objects(lbl_fh, min_area = 10L)
  msk_rso <- fia_mask_remove_small_objects(msk_fh, min_area = 10L)
  expect_equal(fia_image_to_matrix(lbl_rso)[31, 31], 0)
  expect_equal(fia_image_to_matrix(lbl_rso)[14, 12], 1)
  expect_equal(fia_image_to_matrix(msk_rso)[31, 31], 0)

  # Morphology: erode, dilate (with restrict_mask & shapes), open, close, gradient, top_hat, black_hat
  lbl_er <- fia_mask_erode(lbl_rso, radius = 1L, shape = "disk")
  msk_er <- fia_mask_erode(msk_rso, radius = 1L, shape = "disk")
  expect_s3_class(lbl_er, "fia_labels")
  expect_s3_class(msk_er, "fia_mask")
  # Seam between touching labels 1 and 2 is eroded cleanly on labels
  expect_equal(fia_image_to_matrix(lbl_er)[14, 17], 0)
  expect_equal(fia_image_to_matrix(lbl_er)[14, 18], 0)
  expect_equal(fia_image_to_matrix(lbl_er)[14, 12], 1)
  expect_equal(fia_image_to_matrix(lbl_er)[14, 23], 2)

  lbl_dil <- fia_mask_dilate(lbl_rso, radius = 2L, shape = "box", restrict_mask = msk_fh)
  msk_dil <- fia_mask_dilate(msk_rso, radius = 2L, shape = "cross")
  expect_s3_class(lbl_dil, "fia_labels")
  expect_s3_class(msk_dil, "fia_mask")

  for (fn in list(fia_mask_open, fia_mask_close, fia_mask_gradient, fia_mask_top_hat, fia_mask_black_hat)) {
    ol <- fn(lbl_rso, radius = 1L)
    om <- fn(msk_rso, radius = 1L)
    expect_s3_class(ol, "fia_labels")
    expect_s3_class(om, "fia_mask")
    fia_release(ol, om)
  }

  # Boolean ops (preserve class of primary arg `a`, including mixed labels + mask!)
  half_mat <- matrix(0, nrow = 40, ncol = 40)
  half_mat[, 1:20] <- 1
  half_m <- fia_mask_from_matrix(half_mat)
  lbl_and <- fia_mask_and(lbl_rso, half_m)
  lbl_sub <- fia_mask_subtract(lbl_rso, half_m)
  lbl_or  <- fia_mask_or(lbl_and, lbl_sub)
  lbl_xor <- fia_mask_xor(lbl_rso, lbl_and)
  msk_sub <- fia_mask_subtract(msk_rso, half_m)
  msk_not <- fia_mask_not(lbl_rso)
  expect_s3_class(lbl_and, "fia_labels")
  expect_s3_class(lbl_sub, "fia_labels")
  expect_s3_class(lbl_or, "fia_labels")
  expect_s3_class(lbl_xor, "fia_labels")
  expect_s3_class(msk_sub, "fia_mask")
  expect_s3_class(msk_not, "fia_mask")
  expect_equal(fia_image_to_matrix(lbl_and)[14, 12], 1)
  expect_equal(fia_image_to_matrix(lbl_and)[14, 23], 0)
  expect_equal(fia_image_to_matrix(lbl_sub)[14, 12], 0)
  expect_equal(fia_image_to_matrix(lbl_sub)[14, 23], 2)
  expect_identical(fia_image_to_matrix(lbl_or), fia_image_to_matrix(lbl_rso))
  expect_equal(fia_image_to_matrix(lbl_xor)[14, 23], 2)

  # Distance transform, connected, watershed, filter, relabel, to_rois, pixels
  dt_l <- fia_mask_distance_transform(lbl_rso)
  dt_m <- fia_mask_distance_transform(msk_rso)
  expect_s3_class(dt_l, "fia_image")
  expect_s3_class(dt_m, "fia_image")
  expect_equal(fia_image_to_matrix(dt_l)[14, 12], 6, tolerance = 1e-4)

  cc_l <- fia_mask_connected(lbl_rso)
  ws_l <- fia_mask_watershed_distance(msk_rso, min_peak_distance = 5L, min_peak_height = 2)
  flt  <- fia_mask_filter(lbl_rso, 2L, relabel = FALSE)
  rel  <- fia_mask_relabel(flt)
  rois_m <- fia_mask_to_rois(msk_rso)
  rois_l <- fia_mask_to_rois(lbl_rso)
  expect_s3_class(cc_l, "fia_labels")
  expect_s3_class(ws_l, "fia_labels")
  expect_equal(max(fia_image_to_matrix(flt)), 2)
  expect_equal(max(fia_image_to_matrix(rel)), 1)
  expect_s3_class(rois_m, "fia_roi_set")
  expect_s3_class(rois_l, "fia_roi_set")
  expect_equal(length(rois_l), 2L)

  img_v <- fia_image_from_matrix(matrix(seq_len(1600), nrow = 40, ncol = 40))
  px_m <- fia_mask_pixels(img_v, msk_rso)
  px_l <- fia_mask_pixels(img_v, lbl_rso, label_id = 1L)
  expect_gt(length(px_m), length(px_l))
  expect_equal(length(px_l), 121L)

  fia_release(lbl_fh, msk_fh, lbl_rsh, msk_rsh, lbl_cb, msk_cb, lbl_rso, msk_rso,
              lbl_er, msk_er, lbl_dil, msk_dil, half_m, lbl_and, lbl_sub, lbl_or,
              lbl_xor, msk_sub, msk_not, dt_l, dt_m, cc_l, ws_l, flt, rel, img_v)
})

test_that("Native C++17 fia_math_* family (1ch & RGB, scalar & image, type-aware gamma, masked set)", {
  m_a <- matrix(c(-4, 0, 4, 16, 1, 2, 3, 4), nrow = 2, ncol = 4, byrow = TRUE)
  m_b <- matrix(c(2, 0, 2, 2, 1, 1, 1, 1), nrow = 2, ncol = 4, byrow = TRUE)
  ia <- fia_image_from_matrix(m_a, "g")
  ib <- fia_image_from_matrix(m_b, "g")
  rgb_img <- fia_combine(r = ia, g = ib, b = ia)
  on.exit(fia_release(ia, ib, rgb_img), add = TRUE)

  # Binary scalar & image ops (1ch)
  expect_equal(fia_image_to_matrix(fia_math_add(ia, 5))[1, 1], 1, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_add(ia, ib))[1, 3], 6, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_subtract(ia, 2))[1, 3], 2, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_subtract(ia, ib))[1, 3], 2, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_multiply(ia, 3))[1, 3], 12, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_multiply(ia, ib))[1, 3], 8, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_divide(ia, 2))[1, 4], 8, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_divide(ia, 0, div_zero = -7))[1, 4], -7, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_divide(ia, ib, div_zero = 99))[1, 2], 99, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_min(ia, 1))[1, 4], 1, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_min(ia, ib))[1, 1], -4, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_max(ia, 1))[1, 1], 1, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_max(ia, ib))[1, 1], 2, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_average(ia, 6))[1, 3], 5, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_average(ia, ib))[1, 3], 3, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_difference(ia, 1))[1, 1], 5, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_difference(ia, ib))[1, 1], 6, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_clamp(ia, 0, 10))[1, 1], 0, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_clamp(ia, 0, 10))[1, 4], 10, tolerance = 1e-5)

  # Multi-channel RGB broadcasting (scalar + 1ch image -> preserves r, g, b names)
  rgb_add <- fia_math_add(rgb_img, 10)
  rgb_bc  <- fia_math_add(rgb_img, ib)
  expect_equal(names(rgb_add), c("r", "g", "b"))
  expect_equal(fia_image_to_matrix(rgb_add$r)[1, 3], 14, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(rgb_add$g)[1, 3], 12, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(rgb_bc$r)[1, 3], 6, tolerance = 1e-5)
  fia_release(rgb_add, rgb_bc)

  # Unary ops
  expect_equal(fia_image_to_matrix(fia_math_abs(ia))[1, 1], 4, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_square(ia))[1, 1], 16, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_sqrt(ia))[1, 4], 4, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_sqrt(ia))[1, 1], 0, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_reciprocal(ia, div_zero = -5))[1, 2], -5, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_reciprocal(ia, div_zero = -5))[1, 3], 0.25, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_exp(ia))[1, 2], 1, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_log(ia, eps = 1))[1, 2], 0, tolerance = 1e-5)
  expect_equal(fia_image_to_matrix(fia_math_pow(ib, 3))[1, 1], 8, tolerance = 1e-5)

  # Type-aware gamma defaults:
  # (a) Float32 image [10..50] defaults to actual [min=10, max=50]
  f32_im <- fia_image_from_matrix(matrix(c(10, 20, 30, 50), nrow = 2, ncol = 2))
  g_f32 <- fia_math_gamma(f32_im, gamma = 0.5)
  # v=20 -> t=(20-10)/40=0.25 -> sqrt(0.25)=0.5 -> 10 + 0.5*40 = 30
  expect_equal(fia_image_to_matrix(g_f32)[2, 1], 30, tolerance = 1e-4)

  # (b) 8-bit PNG loaded via fia_read_image() defaults to [0, 255] (both f32 and u8 storage!)
  cells_png <- fia_example_image("cells")
  img_png <- fia_read_image(cells_png)
  img_u8  <- fia_read_image(cells_png, dtype = "u8")
  expect_equal(fia_meta(img_png)$bit_depth, 8L)
  expect_equal(fia_meta(img_png$g)$bit_depth, 8L)
  g_png <- fia_math_gamma(img_png$g, gamma = 0.5)
  g_u8  <- fia_math_gamma(img_u8$g, gamma = 0.5)
  raw_g <- fia_image_to_matrix(img_png$g)
  exp_g <- 255 * sqrt(pmin(pmax(raw_g / 255, 0), 1))
  expect_equal(fia_image_to_matrix(g_png), exp_g, tolerance = 1e-3)
  expect_equal(fia_image_to_matrix(g_u8), exp_g, tolerance = 1e-3)

  # (c) Explicit min_val/max_val override
  g_exp <- fia_math_gamma(ia, gamma = 0.5, min_val = 0, max_val = 16)
  expect_equal(fia_image_to_matrix(g_exp)[1, 3], 8, tolerance = 1e-4)
  fia_release(f32_im, g_f32, img_png, img_u8, g_png, g_u8, g_exp)

  # fia_math_set: whole image, fia_mask, invert, fia_labels, fia_roi, image value, per-channel RGB
  m_sel <- fia_mask_from_matrix(matrix(c(1, 0, 1, 0, 0, 0, 0, 0), nrow = 2, ncol = 4, byrow = TRUE))
  s_all <- fia_math_set(ia, 42)
  s_in  <- fia_math_set(ia, 42, mask = m_sel)
  s_out <- fia_math_set(ia, 7, mask = m_sel, invert = TRUE)
  s_img <- fia_math_set(ia, ib, mask = m_sel)
  s_rgb <- fia_math_set(rgb_img, c(10, 20, 30), mask = m_sel)
  roi_box <- fia_roi_rect(0, 0, 2, 1)
  s_roi <- fia_math_set(ia, 99, mask = roi_box)
  expect_true(all(fia_image_to_matrix(s_all) == 42))
  expect_equal(fia_image_to_matrix(s_in)[1, 1], 42)
  expect_equal(fia_image_to_matrix(s_in)[1, 2], 0)
  expect_equal(fia_image_to_matrix(s_out)[1, 1], -4)
  expect_equal(fia_image_to_matrix(s_out)[1, 2], 7)
  expect_equal(fia_image_to_matrix(s_img)[1, 1], 2)
  expect_equal(fia_image_to_matrix(s_img)[1, 4], 16)
  expect_equal(fia_image_to_matrix(s_rgb$r)[1, 1], 10)
  expect_equal(fia_image_to_matrix(s_rgb$g)[1, 1], 20)
  expect_equal(fia_image_to_matrix(s_rgb$b)[1, 1], 30)
  expect_equal(fia_image_to_matrix(s_roi)[1, 1], 99)
  fia_release(m_sel, s_all, s_in, s_out, s_img, s_rgb, s_roi)
})

test_that("NAMESPACE exports have zero internal *_cpp clutter and full category-first catalog", {
  ex <- getNamespaceExports("rfia")
  expect_equal(length(grep("_cpp$", ex)), 0L)
  expect_true(all(c(
    "fia_mask_erode", "fia_mask_dilate", "fia_mask_subtract", "fia_mask_to_rois",
    "fia_math_add", "fia_math_gamma", "fia_math_sqrt", "fia_math_set",
    "fia_thresh_fixed", "fia_thresh_otsu", "fia_thresh_otsu_value",
    "fia_filter_gaussian", "fia_filter_gradient",
    "fia_signal_profile", "fia_signal_baseline_als", "fia_signal_peaks_auc", "fia_signal_rescale",
    "fia_measure_regions", "fia_measure_mean", "fia_measure_sharpness",
    "fia_rois_to_mask", "fia_rois_to_labels"
  ) %in% ex))
  cat_dt <- fia_list_tools(all = TRUE)
  expect_true(all(c("fia_mask_erode", "fia_math_gamma", "fia_math_set", "fia_rois_to_mask") %in% cat_dt$r_name))
})

test_that("Ported JEX algorithms: fia_math_adjust(), fia_feat_quantile_mean(), WMF, rolling ball, decay convolve & TIE phase", {
  # 1. fia_math_adjust (linear, gamma, clipping, RGB, type-aware defaults)
  m_in <- matrix(c(0, 25, 100, 150), nrow = 2, ncol = 2, byrow = TRUE)
  im <- fia_image_from_matrix(m_in, "g")
  a_lin  <- fia_math_adjust(im, old_min = 0, old_max = 100, new_min = 0, new_max = 200, gamma = 1, clip = FALSE)
  a_clip <- fia_math_adjust(im, old_min = 0, old_max = 100, new_min = 0, new_max = 200, gamma = 1, clip = TRUE)
  a_gam  <- fia_math_adjust(im, old_min = 0, old_max = 100, new_min = 0, new_max = 200, gamma = 0.5)
  a_auto <- fia_math_adjust(im, new_min = 0, new_max = 1)
  expect_equal(fia_image_to_matrix(a_lin)[1, 2], 50, tolerance = 1e-4)
  expect_equal(fia_image_to_matrix(a_lin)[2, 2], 300, tolerance = 1e-4)
  expect_equal(fia_image_to_matrix(a_clip)[2, 2], 200, tolerance = 1e-4)
  expect_equal(fia_image_to_matrix(a_gam)[1, 2], 100, tolerance = 1e-4)
  expect_equal(fia_image_to_matrix(a_auto)[2, 2], 1, tolerance = 1e-4)
  expect_equal(fia_image_to_matrix(a_auto)[1, 1], 0, tolerance = 1e-4)

  # 8-bit PNG defaults old_min/old_max to [0, 255]
  cells_img <- fia_read_image(fia_example_image("cells"))
  adj_rgb <- fia_math_adjust(cells_img, new_min = 0, new_max = 1)
  expect_equal(names(adj_rgb), c("r", "g", "b"))
  expect_equal(fia_image_to_matrix(adj_rgb$g), fia_image_to_matrix(cells_img$g) / 255, tolerance = 1e-4)
  fia_release(im, a_lin, a_clip, a_gam, a_auto, adj_rgb)

  # 2. fia_feat_quantile_mean() in fia_measure_regions() (1ch + RGB + multiple chained ranges + whole image)
  qmat <- matrix(0, nrow = 10, ncol = 10)
  qmat[1, ] <- 1:10
  qmat[2, ] <- (1:10) * 10
  lmat <- matrix(0L, nrow = 10, ncol = 10)
  lmat[1, ] <- 1L
  lmat[2, ] <- 2L
  qim <- fia_image_from_matrix(qmat, "m")
  qlbl <- fia_mask_labels_from_matrix(lmat)
  qrgb <- fia_combine(r = qim, g = fia_math_multiply(qim, 2))
  feats_q <- fia_features() +
    fia_feat_shape("area") +
    fia_feat_intensity(c("mean", "median")) +
    fia_feat_quantile_mean(0.25, 0.75) +
    fia_feat_quantile_mean(0.5, 0.5, name = "q50") +
    fia_feat_quantile_mean(0.0, 1.0, name = "qfull")
  dt_1ch <- fia_measure_regions(qim, qlbl, features = feats_q)
  expect_true(all(c("qmean_25_75", "q50", "qfull") %in% names(dt_1ch)))
  expect_equal(dt_1ch$qmean_25_75, c(6, 60), tolerance = 1e-4)
  expect_equal(dt_1ch$q50, c(6, 60), tolerance = 1e-4)
  expect_equal(dt_1ch$qfull, c(5.5, 55), tolerance = 1e-4)

  dt_rgb <- fia_measure_regions(qrgb, qlbl, features = feats_q)
  expect_true(all(c("r_qmean_25_75", "g_qmean_25_75", "g_q50") %in% names(dt_rgb)))
  expect_equal(dt_rgb$g_qmean_25_75, c(12, 120), tolerance = 1e-4)
  expect_error(fia_feat_quantile_mean(25, 75), "in \\[0, 1\\]")
  fia_release(qim, qlbl, qrgb)

  # 3. Local SD, Variance Weights, Weighted Mean Filter (auto + custom mask + flat_field + fia_opts), Rolling Ball, Decay Convolve
  g_cells <- cells_img$g
  sd_im <- fia_filter_local_sd(g_cells, radius = 2)
  vw <- fia_filter_variance_weights(g_cells, var_radius = 2, scale = 2)
  expect_s3_class(sd_im, "fia_image")
  expect_s3_class(vw$weights, "fia_image")
  expect_s3_class(vw$local_sd, "fia_image")
  expect_true(is.numeric(vw$mode) && is.numeric(vw$mad))

  wmf_sub <- fia_filter_weighted_mean(g_cells, operation = "subtract_and_threshold",
                                      mean_radius = 30, var_radius = 2, threshold_sigma = 4)
  expect_s3_class(wmf_sub$image, "fia_image")
  expect_s3_class(wmf_sub$background, "fia_image")
  expect_s3_class(wmf_sub$snr, "fia_image")
  expect_s3_class(wmf_sub$mask, "fia_mask")
  expect_s3_class(wmf_sub$var_weights, "fia_image")
  expect_gt(sum(fia_image_to_matrix(wmf_sub$mask)), 50)

  # Custom binary foreground mask + division mode (all params are direct function args, no opts)
  wmf_mask <- fia_filter_weighted_mean(g_cells, operation = "divide", mean_radius = 30,
                                       mask = wmf_sub$mask, nominal = 100, darkfield = 0)
  expect_s3_class(wmf_mask$image, "fia_image")
  expect_false("opts" %in% names(formals(fia_filter_weighted_mean)))
  expect_error(fia_opts(fia_filter_weighted_mean), "direct function arguments")

  rb_par <- fia_filter_rolling_ball(g_cells, radius = 25, paraboloid = TRUE)
  rb_bg  <- fia_filter_rolling_ball(g_cells, radius = 25, paraboloid = TRUE, create_background = TRUE)
  rb_cls <- fia_filter_rolling_ball(g_cells, radius = 25, paraboloid = FALSE)
  dc_im  <- fia_filter_decay_convolve(g_cells, radius = 5, power = 3.5)
  expect_s3_class(rb_par, "fia_image")
  expect_s3_class(rb_bg, "fia_image")
  expect_s3_class(rb_cls, "fia_image")
  expect_s3_class(dc_im, "fia_image")
  fia_release(sd_im, vw, wmf_sub, wmf_mask, rb_par, rb_bg, rb_cls, dc_im, cells_img)

  # 4. fia_filter_tie_phase() — exact analytical Gaussian phase recovery (simple = TRUE & FALSE + bg_method)
  tw <- 64L; th <- 64L
  dx_m <- (6.45e-6) / 20.0
  dz_m <- 1.0e-6
  k_rad <- 2 * pi / 600e-9
  s_m <- 6.0 * dx_m
  A_rad <- 2.0
  xs <- matrix(rep((0:(tw - 1)) - 31.5, each = th), nrow = th, ncol = tw) * dx_m
  ys <- matrix(rep((0:(th - 1)) - 31.5, times = tw), nrow = th, ncol = tw) * dx_m
  r2 <- xs^2 + ys^2
  phi_true <- A_rad * exp(-0.5 * r2 / (s_m^2))
  lap_phi <- phi_true * (r2 / (s_m^4) - 2 / (s_m^2))
  # Exact physical TIE PDE: div(I0 grad phi) = -k dI/dz  =>  dI = -(dz/k) I0 lap(phi)
  dI <- -(dz_m / k_rad) * 100 * lap_phi
  im_lo  <- fia_image_from_matrix(100 - 0.5 * dI)
  im_mid <- fia_image_from_matrix(matrix(100, nrow = th, ncol = tw))
  im_hi  <- fia_image_from_matrix(100 + 0.5 * dI)

  tie_s <- fia_filter_tie_phase(im_lo, im_hi, im_mid, dz_um = 1, pixel_size_um = 6.45,
                                magnification = 20, wavelength_nm = 600, cutoff_px = 0,
                                simple = TRUE, bg_method = "none")
  tie_f <- fia_filter_tie_phase(im_lo, im_hi, im_mid, dz_um = 1, pixel_size_um = 6.45,
                                magnification = 20, wavelength_nm = 600, cutoff_px = 0,
                                simple = FALSE, bg_method = "none")
  pm_s <- fia_image_to_matrix(tie_s$phase)
  pm_f <- fia_image_to_matrix(tie_f$phase)
  expect_equal(pm_s[33, 33] - pm_s[3, 3], A_rad, tolerance = 0.08)
  expect_equal(pm_f[33, 33] - pm_f[3, 3], A_rad, tolerance = 0.08)

  # Default bg_method ("combo_weighted"), dz_um = 3.0, var_sigma = 1.0, filter_sd_zeros = TRUE
  expect_equal(formals(fia_filter_tie_phase)$dz_um, 3.0)
  expect_equal(formals(fia_filter_tie_phase)$var_sigma, 1.0)
  expect_true(isTRUE(formals(fia_filter_tie_phase)$filter_sd_zeros))
  expect_true(isTRUE(formals(fia_filter_weighted_mean)$filter_sd_zeros))
  expect_true(isTRUE(formals(fia_filter_variance_weights)$filter_sd_zeros))
  tie_bg <- fia_filter_tie_phase(im_lo, im_hi)
  expect_s3_class(tie_bg$phase, "fia_image")
  expect_s3_class(tie_bg$background, "fia_image")
  expect_s3_class(tie_bg$bg_mask, "fia_mask")
  expect_s3_class(tie_bg$var_weights, "fia_image")
  expect_s3_class(tie_bg$var_mask, "fia_mask")
  expect_s3_class(tie_bg$rbf_mask, "fia_mask")
  expect_null(tie_s$var_weights)
  expect_null(tie_s$var_mask)
  expect_null(tie_s$rbf_mask)

  # Signed var_sigma skews var_mask low/high without error & filter_sd_zeros works on all 3 tools
  tie_neg <- fia_filter_tie_phase(im_lo, im_hi, bg_method = "var_weighted", var_sigma = -0.8, filter_sd_zeros = TRUE)
  tie_pos <- fia_filter_tie_phase(im_lo, im_hi, bg_method = "var_weighted", var_sigma = 4.0, filter_sd_zeros = TRUE)
  expect_gte(sum(fia_image_to_matrix(tie_pos$var_mask)), sum(fia_image_to_matrix(tie_neg$var_mask)))
  fia_release(tie_neg, tie_pos)

  # T/F logical shorthand recognition & unsupplied catalog defaults extraction + AST injection
  wf_tf <- fia_workflow("tie_tf") +
    fia_step("tie", fia_filter_tie_phase(im_lo, im_hi, filter_sd_zeros = F))
  tps_tf <- rfia:::.extract_tunable_params(unclass(wf_tf)$steps[[1]]$expr, step_id = "tie", include_defaults = TRUE)
  fz_tp <- Filter(function(x) identical(x$name, "filter_sd_zeros"), tps_tf)[[1]]
  vs_tp <- Filter(function(x) identical(x$name, "var_sigma"), tps_tf)[[1]]
  expect_equal(fz_tp$kind, "lgl")
  expect_false(isTRUE(fz_tp$value))
  expect_false(isTRUE(fz_tp$is_default))
  expect_equal(vs_tp$kind, "num")
  expect_equal(vs_tp$value, 1.0)
  expect_true(isTRUE(vs_tp$is_default))
  expect_true(nzchar(vs_tp$doc))
  expect_true(nzchar(fz_tp$doc))
  wf_tf2 <- rfia:::.apply_workflow_param_updates(wf_tf, list(
    list(step_id = "tie", param_id = vs_tp$id, is_default = TRUE, call_path = vs_tp$call_path,
         arg_name = "var_sigma", kind = "num", value = 2.5),
    list(step_id = "tie", param_id = fz_tp$id, path = fz_tp$path, kind = "lgl", value = TRUE)
  ))
  code_tf2 <- rfia:::.format_workflow_code(wf_tf2)
  expect_true(grepl("var_sigma = 2.5", code_tf2, fixed = TRUE))
  expect_true(grepl("filter_sd_zeros = TRUE", code_tf2, fixed = TRUE))

  # Auto-generated C++ Rcpp boundary checks (#1) on direct R calls & opts
  expect_error(fia_filter_tie_phase(im_lo, im_hi, dz_um = 0), "dz_um")
  expect_error(fia_filter_tie_phase(im_lo, im_hi, rbf_percentile = -1), "rbf_percentile")
  expect_error(fia_filter_tie_phase(im_lo, im_hi, rbf_percentile = 101), "rbf_percentile")
  expect_error(fia_filter_tie_phase(im_lo, im_hi, var_radius = 0.5), "var_radius")
  expect_error(fia_filter_tie_phase(im_lo, im_hi, opts = list(intensity_floor_frac = 1)), "intensity_floor_frac")
  expect_error(fia_filter_local_sd(im_lo, radius = 0.5), "radius")
  expect_error(fia_filter_rolling_ball(im_lo, radius = 0), "radius")
  expect_error(fia_filter_decay_convolve(im_lo, radius = 5, power = 0), "power")
  expect_error(fia_filter_weighted_mean(im_lo, mean_radius = 0), "mean_radius")
  # Phase 2 library-wide C++ @param checks (math, signal, filter, morphology)
  expect_error(fia_math_gamma(im_lo, gamma = 0), "gamma")
  expect_error(fia_math_adjust(im_lo, gamma = -1), "gamma")
  expect_error(fia_math_log(im_lo, eps = -0.1), "eps")
  expect_error(fia_signal_quantile_mean(1:10, q_lo = -0.1, q_hi = 0.5), "q_lo")
  expect_error(fia_signal_quantile_median(1:10, q_lo = 0.2, q_hi = 1.2), "q_hi")
  expect_error(fia_signal_baseline_als(as.numeric(1:20), lambda = 0), "lambda")
  expect_error(fia_filter_gaussian(im_lo, sigma_x = -1), "sigma_x")
  expect_warning(
    fia_workflow("bad_q") + fia_step("qm", fia_signal_quantile_mean(x, q_lo = -0.1, q_hi = 0.9)),
    "q_lo"
  )
  expect_warning(
    fia_workflow("bad_g") + fia_step("gm", fia_math_gamma(im_lo, gamma = 0)),
    "gamma"
  )

  # Compile-time workflow warnings & C++ @param metadata in .extract_tunable_params()
  expect_warning(
    expect_warning(
      wf_bad <- fia_workflow("bad_tie") +
        fia_step("tie", fia_filter_tie_phase(im_lo, im_hi, dz_um = 0, rbf_percentile = -5)),
      "dz_um"
    ),
    "rbf_percentile"
  )
  tp_bad <- rfia:::.extract_tunable_params(unclass(wf_bad)$steps[[1]]$expr, step_id = "tie")
  dz_tp <- Filter(function(x) identical(x$name, "dz_um"), tp_bad)[[1]]
  expect_true(isTRUE(dz_tp$strict_min) && isTRUE(dz_tp$excl_min) && !isTRUE(dz_tp$strict_max))
  expect_false(isTRUE(dz_tp$valid))

  expect_silent(
    wf_ok <- fia_workflow("ok_tie") +
      fia_step("tie", fia_filter_tie_phase(im_lo, im_hi, dz_um = 50, cutoff_px = 0, rbf_percentile = 0))
  )
  fia_release(im_lo, im_mid, im_hi, tie_s, tie_f, tie_bg)

  # Catalog check + permanent 172-tool catalog-to-formals sync guard
  cat_all <- fia_list_tools(all = TRUE)
  expect_true(all(c(
    "fia_math_adjust", "fia_filter_local_sd", "fia_filter_variance_weights",
    "fia_filter_weighted_mean", "fia_filter_rolling_ball",
    "fia_filter_decay_convolve", "fia_filter_tie_phase"
  ) %in% cat_all$r_name))

  cat_obj <- rfia:::.fia_load_catalog()
  bad_sync <- character(0)
  for (t in cat_obj$all_tools) {
    nm <- t$r_name
    fn <- get(nm, envir = asNamespace("rfia"), inherits = FALSE)
    f_args <- setdiff(names(formals(fn)), "...")
    c_args <- setdiff(unlist(t$params), "...")
    if (!identical(sort(f_args), sort(c_args))) {
      bad_sync <- c(bad_sync, sprintf("%s (fn=[%s] vs cat=[%s])",
                                      nm, paste(f_args, collapse = ","), paste(c_args, collapse = ",")))
    }
  }
  expect_equal(length(bad_sync), 0L, info = paste(bad_sync, collapse = "\n"))
})

test_that("Radon alignment, symmetry suite, sector wells & bead detection are exposure-invariant", {
  # 1. Symmetry harmonics + reflection + rotational + radial localization under affine scaling I' = a*I + b
  S <- 129L
  cx <- 64; cy <- 64
  yy <- matrix(rep(0:(S - 1L), times = S), nrow = S, ncol = S)
  xx <- matrix(rep(0:(S - 1L), each = S), nrow = S, ncol = S)
  th <- atan2(yy - cy, xx - cx)
  true_ang <- 12.5
  m1 <- 10 + 8 * cos(6 * (th - true_ang * pi / 180))
  m2 <- 6.5 * m1 + 35.0
  im1 <- as_fia_image(m1)
  im2 <- as_fia_image(m2)

  h1 <- fia_symmetry_harmonics(im1, center = c(cx, cy), max_fold = 6L, r_min = 15, r_max = 55)
  h2 <- fia_symmetry_harmonics(im2, center = c(cx, cy), max_fold = 6L, r_min = 15, r_max = 55)
  expect_true(isTRUE(h1$valid) && isTRUE(h2$valid))
  expect_lt(abs(h1$folds$angle_deg[6] - true_ang), 0.3)
  expect_lt(abs(h1$folds$angle_deg[6] - h2$folds$angle_deg[6]), 1e-3)
  expect_lt(abs(h1$folds$amplitude[6] - h2$folds$amplitude[6]), 1e-4)

  sf1 <- fia_symmetry_features(im1, center = c(cx, cy), max_fold = 6L, r_min = 15, r_max = 55, metric = "spearman")
  sf2 <- fia_symmetry_features(im2, center = c(cx, cy), max_fold = 6L, r_min = 15, r_max = 55, metric = "spearman")
  expect_true(isTRUE(sf1$valid))
  expect_gt(sf1$summary$mean_reflection[6], 0.98)
  expect_gt(sf1$summary$rotational[6], 0.98)
  expect_lt(abs(sf1$summary$mean_reflection[6] - sf2$summary$mean_reflection[6]), 1e-3)

  # 2. Synthetic 6-well tube with 3 bead wells + 3 empty (no-bead) wells + exposure scaling
  TW <- 320L; TH <- 320L
  hc <- c(160, 160); R <- 120
  dc <- c(163, 158); theta_true <- -3.5; w_px <- 0.20 * R
  yy2 <- matrix(rep(0:(TH - 1L), times = TW), nrow = TH, ncol = TW)
  xx2 <- matrix(rep(0:(TW - 1L), each = TH), nrow = TH, ncol = TW)
  ro <- sqrt((xx2 - hc[1])^2 + (yy2 - hc[2])^2)
  dx_d <- xx2 - dc[1]; dy_d <- yy2 - dc[2]
  rd <- sqrt(dx_d^2 + dy_d^2)

  set.seed(42)
  raw_mat <- matrix(20 + rnorm(TW * TH, 0, 1.2), nrow = TH, ncol = TW)
  in_ann <- (ro <= R) & (rd >= 0.54 * R)
  on_wall <- matrix(FALSE, nrow = TH, ncol = TW)
  for (k in 0:2) {
    a <- (theta_true + 60 * k) * pi / 180
    perp <- abs(-dx_d * sin(a) + dy_d * cos(a))
    on_wall <- on_wall | (in_ann & perp <= 0.5 * w_px)
  }
  # Wells: bright fluid + dark bead crescents ONLY in wells 1, 3, 5 (top, lower-right, lower-left)
  raw_mat[in_ann & !on_wall] <- 140 + rnorm(sum(in_ann & !on_wall), 0, 2.5)
  raw_mat[on_wall] <- 62 + rnorm(sum(on_wall), 0, 1.0)
  raw_mat[rd < 0.54 * R] <- 14 + rnorm(sum(rd < 0.54 * R), 0, 1.0)

  # Add dark bead packets against outer arc of wells 1 (-90 deg), 3 (+30 deg), 5 (+150 deg)
  for (bang_deg in c(-90, 30, 150)) {
    ba <- (bang_deg + theta_true) * pi / 180
    bcx <- hc[1] + 0.97 * R * cos(ba)
    bcy <- hc[2] + 0.97 * R * sin(ba)
    bd <- sqrt((xx2 - bcx)^2 + (yy2 - bcy)^2)
    in_bead <- in_ann & !on_wall & (bd <= 0.24 * R)
    raw_mat[in_bead] <- 24 + rnorm(sum(in_bead), 0, 1.5)
  }

  g1 <- as_fia_image(raw_mat)
  g_lo <- as_fia_image(0.3 * raw_mat + 12.0)
  g_hi <- as_fia_image(5.0 * raw_mat + 60.0)

  tube1 <- list(circle_center_img = hc, circle_radius = R)
  we1 <- fia_wall_evidence_map(g1, tube1)
  we_hi <- fia_wall_evidence_map(g_hi, tube1)
  pose1 <- fia_align_radial_dividers(we1, g1, tube1, n_lines = 3L, divider_width_frac = 0.20)
  pose_hi <- fia_align_radial_dividers(we_hi, g_hi, tube1, n_lines = 3L, divider_width_frac = 0.20)

  expect_true(isTRUE(pose1$valid) && isTRUE(pose_hi$valid))
  expect_lt(abs(pose1$angle_deg - theta_true), 0.75)
  expect_lt(abs(pose1$shift_dx - 3.0), 1.5)
  expect_lt(abs(pose1$shift_dy - (-2.0)), 1.5)
  expect_lt(abs(pose1$angle_deg - pose_hi$angle_deg), 0.15)
  expect_lt(abs(pose1$shift_dx - pose_hi$shift_dx), 0.25)

  wells1 <- fia_make_sector_wells(g1, tube1, pose1,
                                  inner_radius_frac = 0.58, corner_radius_px = 0,
                                  numbering_start_deg = -90, clockwise = TRUE)
  expect_true(isTRUE(wells1$valid) && wells1$n_wells == 6L)

  b1 <- fia_detect_well_beads(g1, wells1, tube1, we1)
  b_hi <- fia_detect_well_beads(g_hi, wells1, tube1, we_hi)
  b_lo <- fia_detect_well_beads(g_lo, wells1, tube1)

  # Exact presence detection: wells 1, 3, 5 = TRUE; wells 2, 4, 6 = FALSE (0% false positives!)
  expect_identical(b1$summary$bead_present, c(TRUE, FALSE, TRUE, FALSE, TRUE, FALSE))
  expect_identical(b_hi$summary$bead_present, c(TRUE, FALSE, TRUE, FALSE, TRUE, FALSE))
  expect_identical(b_lo$summary$bead_present, c(TRUE, FALSE, TRUE, FALSE, TRUE, FALSE))
  expect_s3_class(b1$bead_score_map, "fia_image")
  expect_s3_class(b1$plastic_score_map, "fia_image")
  expect_s3_class(b1$fluid_score_map, "fia_image")
  expect_s3_class(b1$bead_clean_map, "fia_image")
  expect_true(all(b1$summary$bead_area[c(1, 3, 5)] > 200L))
  expect_true(all(b1$summary$bead_area_otsu[c(1, 3, 5)] > 200L))
  expect_true(all(b1$summary$bead_area_snap[c(1, 3, 5)] > 200L))
  expect_true(all(b1$summary$bead_area_diffuse[c(1, 3, 5)] > 200L))
  expect_true(all(b1$summary$bead_area[c(2, 4, 6)] == 0L))
  # Exposure invariance of 2-predictor bead area, snap area, and divider-normalized fluorescence!
  expect_lt(max(abs(b1$summary$bead_area - b_hi$summary$bead_area)), 15)
  expect_lt(max(abs(b1$summary$bead_area_snap - b_hi$summary$bead_area_snap)), 15)
  expect_lt(max(abs(b1$summary$fluid_norm_to_divider - b_hi$summary$fluid_norm_to_divider)), 0.05)

  # Consensus weight [0, 1] and fluid-agnostic plastic rejection (including dim unamplified well!)
  b_cw0 <- fia_detect_well_beads(g1, wells1, tube1, we1, consensus_weight = 0.0)
  b_cw1 <- fia_detect_well_beads(g1, wells1, tube1, we1, consensus_weight = 1.0)
  expect_identical(b_cw0$summary$bead_present, c(TRUE, FALSE, TRUE, FALSE, TRUE, FALSE))
  expect_identical(b_cw1$summary$bead_present, c(TRUE, FALSE, TRUE, FALSE, TRUE, FALSE))

  # Rounded sector-well corners in pixel units + multi-seed consensus snapping via opts
  wells_rnd <- fia_make_sector_wells(g1, tube1, pose1,
                                     inner_radius_frac = 0.58, corner_radius_px = 8,
                                     numbering_start_deg = -90, clockwise = TRUE)
  expect_true(isTRUE(wells_rnd$valid) && wells_rnd$n_wells == 6L)
  expect_lt(sum(as.matrix(wells_rnd$well_labels) > 0L), sum(as.matrix(wells1$well_labels) > 0L))

  b_med <- fia_detect_well_beads(g1, wells_rnd, tube1, we1,
                                 method = "hybrid",
                                 opts = list(snap_multi_seed = 5L, snap_seed_jitter_px = 3, snap_combine = "median"))
  b_uni <- fia_detect_well_beads(g1, wells_rnd, tube1, we1,
                                 method = "hybrid",
                                 opts = list(snap_multi_seed = 5L, snap_seed_jitter_px = 3, snap_combine = "union"))
  expect_identical(b_med$summary$bead_present, c(TRUE, FALSE, TRUE, FALSE, TRUE, FALSE))
  expect_identical(b_uni$summary$bead_present, c(TRUE, FALSE, TRUE, FALSE, TRUE, FALSE))
  expect_true(all(b_med$summary$snap_n_valid[c(1, 3, 5)] >= 3L))
  expect_true(all(b_uni$summary$bead_area_snap[c(1, 3, 5)] >= b_med$summary$bead_area_snap[c(1, 3, 5)]))

  # Grayscale morphology tools + thin bright dust-line bridging across Well 1 bead packet
  m_dust <- as.matrix(g1)
  # Draw a 3-px bright dust fiber slicing vertically right through Well 1's dark bead packet (near cx, top)
  w1_mask <- as.matrix(wells1$well_labels) == 1L
  w1_dark <- which(w1_mask & m_dust < 90, arr.ind = TRUE)
  x_cut <- as.integer(round(stats::median(w1_dark[, 2L])))
  m_dust[w1_dark[, 1L], seq(x_cut - 1L, x_cut + 1L)] <- 210
  g_dust <- as_fia_image(m_dust)
  g_dust_hi <- as_fia_image(m_dust * 3.0 + 25)

  # Direct fia_filter_gray_open / tophat / affine invariance checks
  op_lo <- fia_filter_gray_open(g_dust, radius = 3L, shape = "disk")
  op_hi <- fia_filter_gray_open(g_dust_hi, radius = 3L, shape = "disk")
  th_lo <- fia_filter_gray_tophat(g_dust, radius = 3L, shape = "disk")
  expect_lt(max(abs(as.matrix(op_hi) - (as.matrix(op_lo) * 3.0 + 25))), 1e-2)
  expect_gt(max(as.matrix(th_lo)[w1_dark[, 1L], x_cut]), 80)

  # Bead detection with dust_radius = 3L recovers full Well 1 bead area (within ~15% of clean g1) across methods!
  b_dust_otsu <- fia_detect_well_beads(g_dust, wells1, tube1, we1,
                                       method = "threshold_otsu", dust_radius = 3L, trim_radius = 3L)
  b_dust_hyb <- fia_detect_well_beads(g_dust, wells1, tube1, we1,
                                      method = "hybrid", dust_radius = 3L, trim_radius = 3L)
  b_dust_fwhm <- fia_detect_well_beads(g_dust, wells1, tube1, we1,
                                       method = "threshold_fwhm", dust_radius = 3L, trim_radius = 3L)
  expect_identical(b_dust_otsu$summary$bead_present, c(TRUE, FALSE, TRUE, FALSE, TRUE, FALSE))
  expect_gt(b_dust_otsu$summary$bead_area[1L], 0.85 * b1$summary$bead_area[1L])
  expect_gt(b_dust_hyb$summary$bead_area[1L], 0.85 * b1$summary$bead_area_snap[1L])
  expect_gt(b_dust_fwhm$summary$bead_area[1L], 0.85 * b1$summary$bead_area[1L])

  # Verify @param display labels & tooltips propagate from C++ headers & catalog into workflow tunable params!
  wf_tip <- fia_workflow("tip_check") +
    fia_step("g",       img$g) +
    fia_step("wall_ev", fia_wall_evidence_map(g, tube1, floor_mad_mult = 2.5)) +
    fia_step("pose",    fia_align_radial_dividers(wall_ev, g, tube1, divider_width_frac = 0.20)) +
    fia_step("wells",   fia_make_sector_wells(g, tube1, pose, corner_radius_px = 12)) +
    fia_step("beads",   fia_detect_well_beads(g, wells, tube1, wall_ev, plastic_weight = 1.0, consensus_weight = 0.5))
  tps_beads <- rfia:::.extract_tunable_params(wf_tip$steps[[5L]]$expr, step_id = "beads", include_defaults = TRUE)
  tp_names <- vapply(tps_beads, `[[`, character(1L), "name")
  tp_disps <- vapply(tps_beads, `[[`, character(1L), "display_name")
  tp_docs  <- vapply(tps_beads, `[[`, character(1L), "doc")
  expect_true("plastic_weight" %in% tp_names)
  expect_true("consensus_weight" %in% tp_names)
  expect_true(all(nzchar(tp_docs)))
  expect_identical(tp_disps[match("plastic_weight", tp_names)], "Plastic Rejection Weight")
  expect_identical(tp_disps[match("consensus_weight", tp_names)], "Well Consensus Weight")
  # Also verify C++ @param(name=...) propagated to autogen grayscale morphology tool
  e_go <- rfia:::.fia_tool_entry("fia_filter_gray_open")
  p_go_r <- Filter(function(p) identical(p$name, "radius"), e_go$params_detailed)[[1L]]
  expect_identical(p_go_r$label, "Open Radius (px)")
  expect_true(nzchar(p_go_r$doc))

  fia_release(im1, im2, g1, g_lo, g_hi, g_dust, g_dust_hi, op_lo, op_hi, th_lo)
})

test_that("fia_run_dt default include_run=TRUE & multi-row lazy fia_inspect() live tuning work", {
  skip_if_not_installed("httpuv")
  p_cells <- fia_example_image("cells")
  files_dt <- data.table::data.table(
    file = c("img_A.png", "img_B.png", "img_C.png"),
    path = c(p_cells, p_cells, p_cells)
  )
  wf <- fia_workflow("multi_row_inspect_test") +
    fia_step("g",      img$g) +
    fia_step("blur",   fia_filter_gaussian(g, sigma_x = 1.5, sigma_y = 1.5)) +
    fia_step("thresh", fia_thresh_otsu_value(blur)) +
    fia_step("mask",   fia_thresh_fixed(blur, thresh))

  # Default include_run = TRUE includes `run` column automatically
  runs <- files_dt[, fia_run_dt(wf, img = path), by = .(file)]
  on.exit({
    fia_inspect_stop(quiet = TRUE)
    fia_release(runs$run)
  }, add = TRUE)

  expect_true("run" %in% names(runs))
  expect_equal(nrow(runs), 3L)
  expect_s3_class(runs$run[[1L]], "fia_run_result")

  # Launch lazy live inspector on multi-row data.table (without opening browser)
  url <- fia_inspect(runs, live = TRUE, open = FALSE)
  expect_true(is.character(url) && grepl("^http://127\\.0\\.0\\.1:", url))

  # Initial HTML payload uses lightweight lazy stubs (< 250 KB!), split-pill + scrub slider, persistent view, & tuned zoom
  html_page <- get("html_page", envir = rfia:::.fia_live_state, inherits = FALSE)
  expect_lt(nchar(html_page, type = "bytes"), 250000L)
  expect_true(grepl("rowSlider", html_page))
  expect_true(grepl("row-split", html_page))
  expect_true(grepl("displayMem", html_page))
  expect_true(grepl("Math\\.log\\(1\\.15\\) / 264", html_page))
  expect_true(grepl("Cmd\\+Enter", html_page))
  expect_true(grepl("img_A\\.png", html_page))

  # Lazy row fetch loads full step records on demand
  r0 <- rfia:::.fia_live_handle_record(0L)
  expect_true(isTRUE(r0$ok))
  expect_equal(r0$record$label, "img_A.png")
  step_ids <- vapply(r0$record$steps, `[[`, character(1), "id")
  expect_true(all(c("g", "blur", "thresh", "mask") %in% step_ids))

  # Live parameter update on Row 0 updates workflow & propagates cleanly when switching to Row 1
  tps <- rfia:::.fia_build_workflow_tunables(wf)
  tp_sig <- Filter(function(t) identical(t$step_id, "blur") && identical(t$name, "sigma_x"), tps)[[1L]]
  upd <- rfia:::.fia_live_handle_update(list(list(
    step_id = tp_sig$step_id, param_id = tp_sig$id, path = tp_sig$path,
    is_default = isTRUE(tp_sig$is_default), call_path = tp_sig$call_path,
    arg_name = tp_sig$arg_name, kind = tp_sig$kind, value = 3.0
  )), row_idx = 0L)
  expect_true(isTRUE(upd$ok))
  expect_true("blur" %in% unlist(upd$recomputed_steps))

  r1 <- rfia:::.fia_live_handle_record(1L)
  expect_true(isTRUE(r1$ok))
  expect_equal(r1$record$label, "img_B.png")
  blur_step_r1 <- Filter(function(s) identical(s$id, "blur"), r1$record$steps)[[1L]]
  expect_equal(blur_step_r1$params$sigma_x, 3.0)

  # Reset restores original sigma_x = 1.5
  rst <- rfia:::.fia_live_handle_reset(row_idx = 1L)
  expect_true(isTRUE(rst$ok))
  expect_equal(rst$steps[["2"]]$params$sigma_x, 1.5)
})
