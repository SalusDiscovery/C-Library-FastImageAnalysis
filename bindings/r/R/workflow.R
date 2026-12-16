# Composable Environment-Scoped DAG Workflow Engine (`fia_workflow() + fia_step()`)
# Supports arbitrary cross-step references, sub-outputs (`step$field`), mid-workflow R math,
# cached incremental re-runs (`prev_run`), 3-mode storage (`memory`/`disk`/`keep`), and n-D `data.table` batching.

# ============================================================================
# Workflow Construction & Immutable Editing
# ============================================================================

#' Create an Empty Composable Image Analysis Workflow
#' @export
fia_workflow <- function(name = "workflow") {
  structure(
    list(name = name, steps = list()),
    class = "fia_workflow"
  )
}

.extract_scalar_params <- function(expr) {
  out <- list()
  if (!is.call(expr)) return(out)
  args <- as.list(expr)[-1]
  nms <- names(args)
  for (i in seq_along(args)) {
    a <- args[[i]]
    nm <- if (!is.null(nms) && nzchar(nms[i])) nms[i] else paste0("arg", i)
    if (is.numeric(a) || is.character(a) || is.logical(a)) {
      if (length(a) <= 4L) out[[nm]] <- a
    } else if (is.call(a) && identical(a[[1]], quote(c))) {
      vals <- as.list(a)[-1]
      if (length(vals) <= 4L && all(vapply(vals, function(v) is.numeric(v) || is.character(v) || is.logical(v), logical(1)))) {
        out[[nm]] <- unlist(vals)
      }
    }
  }
  out
}

#' Define a Named Workflow Step (Evaluated Inside the Workflow Namespace)
#'
#' Inside `expr`, refer to the workflow's input as `input` (or named inputs like `img1`, `img2`),
#' any earlier step by its bare name (`green`, `mask`, `fid`), any sub-output via `$` (`fid$corners_img`,
#' `prof$signal`, `als$corrected`), or the immediately preceding step via `.`.
#'
#' @param id Unique character name for this step (e.g., `"green"`, `"mask"`, `"tbl"`).
#' @param expr Any R expression (calling any `fia_*()` tool or arbitrary R calculation).
#' @export
fia_step <- function(id, expr) {
  if (!is.character(id) || length(id) != 1L || !nzchar(id)) {
    stop("Step `id` must be a non-empty character string")
  }
  q_expr <- substitute(expr)
  structure(
    list(
      op = "add",
      id = id,
      expr = q_expr,
      expr_text = paste(deparse(q_expr, width.cutoff = 100L), collapse = " "),
      deps = setdiff(all.vars(q_expr), "."),
      scalar_params = .extract_scalar_params(q_expr)
    ),
    class = "fia_workflow_op"
  )
}

#' Replace an Existing Step in a Workflow (Immutable)
#' @export
fia_replace <- function(id, expr) {
  op <- fia_step(id, expr)
  op$expr <- substitute(expr)
  op$expr_text <- paste(deparse(op$expr, width.cutoff = 100L), collapse = " ")
  op$deps <- setdiff(all.vars(op$expr), ".")
  op$scalar_params <- .extract_scalar_params(op$expr)
  op$op <- "replace"
  op
}

#' Insert a New Step Immediately After `after_id` (Immutable)
#' @export
fia_insert_after <- function(after_id, id, expr) {
  op <- fia_step(id, expr)
  op$expr <- substitute(expr)
  op$expr_text <- paste(deparse(op$expr, width.cutoff = 100L), collapse = " ")
  op$deps <- setdiff(all.vars(op$expr), ".")
  op$scalar_params <- .extract_scalar_params(op$expr)
  op$op <- "insert_after"
  op$after_id <- after_id
  op
}

#' Remove a Step from a Workflow (Immutable)
#' @export
fia_drop <- function(id) {
  structure(list(op = "drop", id = id), class = "fia_workflow_op")
}

#' @export
`+.fia_workflow` <- function(e1, e2) {
  if (!inherits(e2, "fia_workflow_op")) {
    stop("Can only add fia_step(), fia_replace(), fia_insert_after(), or fia_drop() to a fia_workflow()")
  }
  wf <- e1
  existing_ids <- vapply(wf$steps, function(s) s$id, character(1))

  if (e2$op == "add") {
    idx <- match(e2$id, existing_ids)
    if (!is.na(idx)) {
      wf$steps[[idx]] <- e2
    } else {
      wf$steps[[length(wf$steps) + 1L]] <- e2
    }
  } else if (e2$op == "replace") {
    idx <- match(e2$id, existing_ids)
    if (is.na(idx)) stop("Cannot replace step '", e2$id, "': not found in workflow")
    wf$steps[[idx]] <- e2
  } else if (e2$op == "insert_after") {
    idx <- match(e2$after_id, existing_ids)
    if (is.na(idx)) stop("Cannot insert after '", e2$after_id, "': not found in workflow")
    wf$steps <- append(wf$steps, list(e2), after = idx)
  } else if (e2$op == "drop") {
    idx <- match(e2$id, existing_ids)
    if (is.na(idx)) stop("Cannot drop step '", e2$id, "': not found in workflow")
    wf$steps <- wf$steps[-idx]
  }
  wf
}

#' @export
print.fia_workflow <- function(x, ...) {
  cat(sprintf("<fia_workflow '%s'> (%d steps)\n", x$name, length(x$steps)))
  step_ids <- vapply(x$steps, function(s) s$id, character(1))
  for (i in seq_along(x$steps)) {
    s <- x$steps[[i]]
    step_deps <- intersect(s$deps, c("input", step_ids[seq_len(i - 1L)]))
    dep_txt <- if (length(step_deps)) paste0("  [deps: ", paste(step_deps, collapse = ", "), "]") else ""
    cat(sprintf("  %2d. %-14s <- %s%s\n", i, s$id, s$expr_text, dep_txt))
  }
  invisible(x)
}

# ============================================================================
# Helper: Save Heavy Outputs to Disk & Determine C++ Handle Membership
# ============================================================================

.is_heavy_cpp_obj <- function(x) {
  inherits(x, "fia_image") || inherits(x, "fia_mask") || inherits(x, "fia_labels") ||
    inherits(x, "fia_grad_field") || inherits(x, "fia_integral_image") ||
    inherits(x, "fia_fiducial_model")
}

.is_saveable_image_obj <- function(x) {
  inherits(x, "fia_image") || inherits(x, "fia_mask") || inherits(x, "fia_labels")
}

.choose_ext <- function(x, format = "auto") {
  if (format == "png") return("png")
  if (format == "tif") return("tif")
  # Smart auto format: PNG for MaskU8 & 8-bit/color images; lossless baseline TIFF for float32 & int32 labels
  if (inherits(x, "fia_mask")) return("png")
  if (inherits(x, "fia_labels")) return("tif")
  if (inherits(x, "fia_image")) {
    m <- fia_meta(x)
    if (length(x) >= 3L || identical(m$dtype, "u8")) return("png")
    return("tif")
  }
  "tif"
}

.save_step_artifact <- function(obj, base_path, format = "auto", preview = FALSE) {
  dir.create(dirname(base_path), showWarnings = FALSE, recursive = TRUE)
  if (.is_saveable_image_obj(obj)) {
    ext <- .choose_ext(obj, format)
    fpath <- paste0(base_path, ".", ext)
    fia_write_image(obj, fpath)
    prev_path <- NULL
    if (isTRUE(preview) && ext == "tif") {
      prev_path <- paste0(base_path, "_preview.png")
      fia_write_image(obj, prev_path)
    }
    return(fia_make_file_ref(fpath, class(obj)[1], fia_meta(obj), preview_path = prev_path))
  }
  if (data.table::is.data.table(obj) || is.data.frame(obj)) {
    fpath <- paste0(base_path, ".csv")
    data.table::fwrite(obj, fpath)
    return(fpath)
  }
  if (is.list(obj)) {
    fpath <- paste0(base_path, ".json")
    tryCatch(fia_write_json(obj, fpath), error = function(e) NULL)
    return(fpath)
  }
  NULL
}

# ============================================================================
# Workflow Execution (`fia_run`, `fia_run_batch`, `fia_run_table`)
# ============================================================================

#' Execute a `fia_workflow()` on One Input (or Named Inputs)
#'
#' @param wf A `fia_workflow` built with `fia_workflow() + fia_step(...)`.
#' @param ... Positional single input (bound to `input`) or named inputs (e.g., `img1 = a, img2 = b`).
#'   String file paths are automatically loaded via `fia_read_image()`.
#' @param prev_run Optional previous `fia_run_result` to reuse unchanged upstream steps!
#' @param from Optional step name to force re-execution from (when `prev_run` is supplied).
#' @param storage `"memory"` (default) keeps outputs in C++ RAM; `"disk"` saves image/mask/label
#'   outputs to `out_dir`, immediately releases C++ RAM, and stores lightweight `fia_file_ref` handles.
#' @param keep `"all"` (default), `"results"` (keep all tables/lists/vectors/ROIs, release all heavy C++
#'   image/mask/label/field handles), or a character vector of step names to retain in memory.
#' @param save `"none"` (default in memory mode), `"all"` (default in disk mode), or character vector
#'   of step names to write to `out_dir`.
#' @param out_dir Output directory used when `storage == "disk"` or `save != "none"`.
#' @param sample_id Folder name for this run inside `out_dir` (default `"sample_001"`).
#' @param format `"auto"` (PNG for U8/Mask/RGB, lossless 32-bit TIFF for F32/Labels), `"png"`, or `"tif"`.
#' @param preview If TRUE, also writes a Finder-friendly `_preview.png` alongside `.tif` files.
#' @export
fia_run <- function(wf, ...,
                    prev_run = NULL,
                    from = NULL,
                    storage = c("memory", "disk"),
                    keep = "all",
                    save = NULL,
                    out_dir = NULL,
                    sample_id = "sample_001",
                    format = c("auto", "png", "tif"),
                    preview = FALSE) {
  if (!inherits(wf, "fia_workflow")) stop("Expected a fia_workflow")
  storage <- match.arg(storage)
  format <- match.arg(format)
  if (is.null(save)) save <- if (storage == "disk") "all" else "none"
  if ((storage == "disk" || !identical(save, "none")) && is.null(out_dir)) {
    out_dir <- file.path(tempdir(), paste0("fia_run_", format(Sys.time(), "%Y%m%d_%H%M%S")))
  }

  caller_env <- parent.frame()
  ctx <- new.env(parent = caller_env)

  inputs <- list(...)
  auto_loaded_inputs <- list()

  if (length(inputs) == 0L && !is.null(prev_run)) {
    inputs <- attr(prev_run, "inputs") %||% list()
  }

  in_nms <- names(inputs)
  if (length(inputs) == 1L && (is.null(in_nms) || !nzchar(in_nms[1]))) {
    val <- inputs[[1]]
    if (is.character(val) && length(val) == 1L && file.exists(val)) {
      val <- fia_read_image(val)
      auto_loaded_inputs[[1]] <- val
    } else if (inherits(val, "fia_file_ref")) {
      val <- fia_load(val)
      auto_loaded_inputs[[1]] <- val
    }
    ctx[["input"]] <- val
    ctx[["."]] <- val
    inputs_stored <- list(input = val)
  } else {
    inputs_stored <- list()
    for (i in seq_along(inputs)) {
      nm <- if (!is.null(in_nms) && nzchar(in_nms[i])) in_nms[i] else paste0("input", i)
      val <- inputs[[i]]
      if (is.character(val) && length(val) == 1L && file.exists(val)) {
        val <- fia_read_image(val)
        auto_loaded_inputs[[length(auto_loaded_inputs) + 1L]] <- val
      } else if (inherits(val, "fia_file_ref")) {
        val <- fia_load(val)
        auto_loaded_inputs[[length(auto_loaded_inputs) + 1L]] <- val
      }
      ctx[[nm]] <- val
      inputs_stored[[nm]] <- val
      if (i == 1L) ctx[["."]] <- val
    }
  }

  # Determine cache eligibility when prev_run is provided
  prev_steps <- if (!is.null(prev_run)) attr(prev_run, "workflow")$steps else NULL
  prev_map <- list()
  if (!is.null(prev_steps)) {
    for (ps in prev_steps) prev_map[[ps$id]] <- ps
  }
  dirty <- character(0)
  forced_from <- FALSE

  n_steps <- length(wf$steps)
  outputs <- vector("list", n_steps)
  names(outputs) <- vapply(wf$steps, function(s) s$id, character(1))
  timings_ms <- numeric(n_steps)
  cached_flags <- logical(n_steps)

  for (i in seq_len(n_steps)) {
    st <- wf$steps[[i]]
    sid <- st$id
    if (!is.null(from) && identical(sid, from)) forced_from <- TRUE

    can_reuse <- FALSE
    if (!is.null(prev_run) && !forced_from && !is.null(prev_map[[sid]]) && (sid %in% names(prev_run))) {
      same_expr <- identical(prev_map[[sid]]$expr_text, st$expr_text)
      uses_dot <- "." %in% all.vars(st$expr)
      prev_step_dirty <- if (i > 1L) wf$steps[[i - 1L]]$id %in% dirty else FALSE
      deps_clean <- !any(st$deps %in% dirty) && !(uses_dot && prev_step_dirty)
      if (same_expr && deps_clean) {
        can_reuse <- TRUE
      }
    }

    if (can_reuse) {
      val <- prev_run[[sid]]
      if (inherits(val, "fia_file_ref")) val <- fia_load(val)
      ctx[[sid]] <- val
      ctx[["."]] <- val
      outputs[[sid]] <- val
      timings_ms[i] <- 0.0
      cached_flags[i] <- TRUE
    } else {
      dirty <- c(dirty, sid)
      t0 <- proc.time()[3]
      val <- eval(st$expr, envir = ctx)
      timings_ms[i] <- (proc.time()[3] - t0) * 1000.0
      ctx[[sid]] <- val
      ctx[["."]] <- val
      outputs[[sid]] <- val
      cached_flags[i] <- FALSE
    }
  }

  # Save requested artifacts & enforce storage / keep memory policies
  step_ids <- names(outputs)
  sample_dir <- if (!is.null(out_dir)) file.path(out_dir, sample_id) else NULL

  # Also optionally save input image in disk mode
  saved_inputs <- inputs_stored
  if (storage == "disk" && !is.null(sample_dir)) {
    for (nm in names(inputs_stored)) {
      if (.is_saveable_image_obj(inputs_stored[[nm]])) {
        saved_inputs[[nm]] <- .save_step_artifact(
          inputs_stored[[nm]],
          file.path(sample_dir, paste0("00_", nm)),
          format = format, preview = preview
        )
      }
    }
  }

  # Track handles retained in final outputs so we only release dropped handles!
  retained_ptrs <- character(0)
  collect_ptrs <- function(obj) {
    if (is.null(obj)) return()
    if (typeof(obj) == "externalptr" && inherits(obj, "fia_handle")) {
      retained_ptrs <<- c(retained_ptrs, format(obj))
    } else if (is.list(obj)) {
      for (el in unclass(obj)) collect_ptrs(el)
    }
  }

  final_outputs <- outputs
  to_release <- list()

  for (i in seq_along(step_ids)) {
    sid <- step_ids[i]
    val <- outputs[[sid]]
    should_save <- identical(save, "all") || (is.character(save) && sid %in% save)
    file_ref <- NULL
    if (should_save && !is.null(sample_dir)) {
      if (.is_saveable_image_obj(val) || (is.character(save) && sid %in% save)) {
        prefix <- sprintf("%02d_%s", i, sid)
        file_ref <- .save_step_artifact(val, file.path(sample_dir, prefix), format = format, preview = preview)
      }
    }

    keep_this <- if (identical(keep, "all")) {
      TRUE
    } else if (identical(keep, "results")) {
      !.is_heavy_cpp_obj(val)
    } else {
      sid %in% keep
    }

    if (storage == "disk" && .is_saveable_image_obj(val) && !is.null(file_ref)) {
      final_outputs[[sid]] <- file_ref
      to_release[[length(to_release) + 1L]] <- val
    } else if (!keep_this) {
      final_outputs[[sid]] <- if (!is.null(file_ref)) file_ref else NULL
      if (.is_heavy_cpp_obj(val)) to_release[[length(to_release) + 1L]] <- val
    }
  }

  # Collect pointers still referenced in final_outputs (and kept inputs) before freeing dropped handles
  collect_ptrs(final_outputs)
  if (storage == "memory" && identical(keep, "all")) {
    collect_ptrs(inputs_stored)
  } else {
    # Release auto-loaded input images when keep != "all" or storage == "disk"
    for (ai in auto_loaded_inputs) to_release[[length(to_release) + 1L]] <- ai
  }

  release_if_unkept <- function(obj) {
    if (is.null(obj)) return()
    if (typeof(obj) == "externalptr" && inherits(obj, "fia_handle")) {
      if (!(format(obj) %in% retained_ptrs)) fia_release_handle_cpp(obj)
    } else if (is.list(obj)) {
      for (el in unclass(obj)) release_if_unkept(el)
    }
  }
  for (obj in to_release) release_if_unkept(obj)

  if (!is.null(out_dir) && (storage == "disk" || !identical(save, "none"))) {
    wf_meta <- list(
      name = wf$name,
      steps = lapply(wf$steps, function(s) list(id = s$id, expr = s$expr_text, params = s$scalar_params))
    )
    fia_write_json(wf_meta, file.path(out_dir, "workflow.json"))
  }

  structure(
    final_outputs,
    workflow = wf,
    inputs = if (storage == "disk") saved_inputs else inputs_stored,
    timings_ms = stats::setNames(timings_ms, step_ids),
    cached = stats::setNames(cached_flags, step_ids),
    sample_id = sample_id,
    out_dir = out_dir,
    class = c("fia_run_result", "list")
  )
}

#' @export
print.fia_run_result <- function(x, ...) {
  wf <- attr(x, "workflow")
  tms <- attr(x, "timings_ms")
  cch <- attr(x, "cached")
  cat(sprintf("<fia_run_result '%s'> sample='%s' | total=%.2f ms\n",
              wf$name %||% "workflow", attr(x, "sample_id") %||% "", sum(tms)))
  for (nm in names(x)) {
    obj <- x[[nm]]
    cls <- if (is.null(obj)) "dropped" else class(obj)[1]
    tag <- if (isTRUE(cch[[nm]])) " (cached)" else ""
    cat(sprintf("  %-14s : %-18s %7.2f ms%s\n", nm, cls, tms[[nm]] %||% 0, tag))
  }
  invisible(x)
}

#' Run a Workflow Across a Vector of Image Paths (Flat-RAM Batch Execution)
#' @export
fia_run_batch <- function(wf, inputs,
                          storage = c("memory", "disk"),
                          keep = "results",
                          save = NULL,
                          out_dir = NULL,
                          layout = c("by_input", "by_step"),
                          format = "auto",
                          preview = FALSE,
                          workers = 1L,
                          progress = interactive()) {
  storage <- match.arg(storage)
  layout <- match.arg(layout)
  n <- length(inputs)
  ids <- names(inputs)
  if (is.null(ids) || any(!nzchar(ids))) {
    if (is.character(inputs)) {
      ids <- tools::file_path_sans_ext(basename(inputs))
      if (anyDuplicated(ids)) ids <- sprintf("sample_%04d", seq_len(n))
    } else {
      ids <- sprintf("sample_%04d", seq_len(n))
    }
  }

  run_one <- function(i) {
    fia_run(wf, inputs[[i]], storage = storage, keep = keep, save = save,
            out_dir = out_dir, sample_id = ids[i], format = format, preview = preview)
  }

  if (workers > 1L && is.character(inputs) && .Platform$OS.type != "windows") {
    res <- parallel::mclapply(seq_len(n), run_one, mc.cores = as.integer(workers))
  } else {
    res <- vector("list", n)
    for (i in seq_len(n)) {
      res[[i]] <- run_one(i)
      if (isTRUE(progress) && (i == n || i %% max(1L, n %/% 10L) == 0L)) {
        message(sprintf("[fia_run_batch] %d / %d (%s)", i, n, ids[i]))
      }
    }
  }
  names(res) <- ids
  res
}

#' Apply a Workflow Across an N-Dimensional `data.table` of Inputs
#'
#' Runs `wf` for every row of `data`, attaching a list-column (`out_col`) containing each row's
#' `fia_run_result` and optionally promoting specific step outputs (`extract = c("tbl", "rois")`)
#' into adjacent columns -- ready for `fia_inspect(dt)`!
#'
#' @param wf A `fia_workflow`.
#' @param data A `data.table` (or `data.frame`) describing the n-dimensional image set.
#' @param input_col Single column name (character) OR named list mapping workflow input names to column names.
#' @param out_col Name of the new list-column holding each row's `fia_run_result` (set `NULL` to omit).
#' @param extract Optional character vector of step names to promote into adjacent columns in `data`.
#' @param id_col Optional column name used as `sample_id` for disk folders.
#' @param ... Additional arguments forwarded to `fia_run()` (`storage`, `keep`, `save`, `out_dir`, `format`, `preview`).
#' @export
fia_run_table <- function(wf, data, input_col, out_col = "run", extract = NULL, id_col = NULL, ...) {
  dt <- data.table::copy(data.table::as.data.table(data))
  n <- nrow(dt)
  runs <- vector("list", n)

  for (i in seq_len(n)) {
    sid <- if (!is.null(id_col) && id_col %in% names(dt)) {
      as.character(dt[[id_col]][i])
    } else {
      sprintf("row_%04d", i)
    }

    if (is.character(input_col) && length(input_col) == 1L) {
      inp <- dt[[input_col]][[i]]
      runs[[i]] <- fia_run(wf, inp, sample_id = sid, ...)
    } else if (is.list(input_col) && !is.null(names(input_col))) {
      named_args <- lapply(input_col, function(col_nm) dt[[col_nm]][[i]])
      runs[[i]] <- do.call(fia_run, c(list(wf = wf), named_args, list(sample_id = sid, ...)))
    } else {
      stop("input_col must be a column name string or a named list of column names")
    }
  }

  if (!is.null(out_col) && nzchar(out_col)) {
    dt[, (out_col) := runs]
  }
  if (!is.null(extract)) {
    for (ename in extract) {
      dt[, (ename) := lapply(runs, function(r) r[[ename]])]
    }
  }
  dt[]
}
