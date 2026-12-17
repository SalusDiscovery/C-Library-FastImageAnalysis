# Non-Blocking Live Workflow Parameter Tuning Server (`httpuv`) for `fia_inspect()`
# Keeps the RStudio console 100% free while letting users tweak user-supplied atomic
# workflow parameters and re-run ONLY affected downstream steps via `fia_run(prev_run = ...)`.

.fia_live_state <- new.env(parent = emptyenv())

.fia_collect_handle_addrs <- function(obj) {
  addrs <- character(0)
  walk <- function(z) {
    if (is.null(z)) return()
    if (typeof(z) == "externalptr" && inherits(z, "fia_handle")) {
      addrs <<- c(addrs, format(z))
    } else if (is.list(z)) {
      if (inherits(z, "fia_run_result")) walk(attr(z, "inputs"))
      for (el in unclass(z)) walk(el)
    }
  }
  walk(obj)
  unique(addrs)
}

.fia_release_handles_except <- function(obj, keep_addrs) {
  freed <- 0L
  walk <- function(z) {
    if (is.null(z)) return()
    if (typeof(z) == "externalptr" && inherits(z, "fia_handle")) {
      if (!(format(z) %in% keep_addrs)) {
        freed <<- freed + fia_release_handle_cpp(z)
      }
    } else if (is.list(z)) {
      if (inherits(z, "fia_run_result")) walk(attr(z, "inputs"))
      for (el in unclass(z)) walk(el)
    }
  }
  walk(obj)
  freed
}

.fia_random_token <- function() {
  paste(sample(c(0:9, letters[1:6]), 24L, replace = TRUE), collapse = "")
}

#' Stop the Active Live `fia_inspect()` Background Server
#'
#' Cleanly stops the non-blocking `httpuv` server launched by `fia_inspect()` without
#' invalidating any results already retrieved via `fia_inspect_result()`.
#'
#' @param quiet Logical; if `TRUE`, suppresses status messages.
#' @return Invisibly returns `TRUE` if a server was stopped, `FALSE` otherwise.
#' @export
fia_inspect_stop <- function(quiet = FALSE) {
  stopped <- FALSE
  for (slot in c("server", "static_server", "tools_server")) {
    srv <- if (exists(slot, envir = .fia_live_state, inherits = FALSE)) {
      get(slot, envir = .fia_live_state, inherits = FALSE)
    } else NULL
    if (!is.null(srv)) {
      tryCatch(httpuv::stopServer(srv), error = function(e) NULL)
      stopped <- TRUE
    }
    assign(slot, NULL, envir = .fia_live_state)
  }
  assign("url", NULL, envir = .fia_live_state)
  if (stopped && !isTRUE(quiet)) {
    message("Stopped live fia_inspect() server.")
  }
  invisible(stopped)
}

# Serve a single static HTML string on a managed localhost httpuv slot so RStudio's
# internal pop-up window (`getOption("shiny.launch.browser")`) opens without ever
# jumping out to Chrome/Firefox or blocking the R console.
.fia_serve_static_html <- function(html_str, slot = "static_server") {
  prev <- if (exists(slot, envir = .fia_live_state, inherits = FALSE)) {
    get(slot, envir = .fia_live_state, inherits = FALSE)
  } else NULL
  if (!is.null(prev)) {
    tryCatch(httpuv::stopServer(prev), error = function(e) NULL)
    assign(slot, NULL, envir = .fia_live_state)
  }
  html_key <- paste0(slot, "_html")
  assign(html_key, html_str, envir = .fia_live_state)
  app <- list(
    call = function(req) {
      list(
        status = 200L,
        headers = list("Content-Type" = "text/html; charset=utf-8", "Cache-Control" = "no-store"),
        body = get(html_key, envir = .fia_live_state, inherits = FALSE)
      )
    }
  )
  port <- httpuv::randomPort(min = 10000L, max = 49151L, host = "127.0.0.1")
  srv <- httpuv::startServer("127.0.0.1", port, app)
  assign(slot, srv, envir = .fia_live_state)
  sprintf("http://127.0.0.1:%d/", port)
}

# Open an HTML string/file or live URL in RStudio's internal pop-up window (default),
# docked Viewer pane, internal dialog, or system browser.
.fia_open_viewer <- function(target,
                             viewer = getOption("rfia.viewer", "window"),
                             title = "rfia",
                             width = 1180L,
                             height = 780L,
                             is_url = FALSE,
                             html_str = NULL,
                             static_slot = "static_server") {
  viewer <- match.arg(as.character(viewer)[1L], c("window", "pane", "dialog", "browser"))
  in_rstudio <- requireNamespace("rstudioapi", quietly = TRUE) && isTRUE(tryCatch(rstudioapi::isAvailable(), error = function(e) FALSE))

  ensure_url <- function() {
    if (isTRUE(is_url)) return(target)
    if (!is.null(html_str) && requireNamespace("httpuv", quietly = TRUE)) {
      return(.fia_serve_static_html(html_str, slot = static_slot))
    }
    target
  }

  if (viewer == "window") {
    if (in_rstudio) {
      # Call RStudio's internal window viewer directly (ignores Shiny's "Run External" preference!)
      rs_win <- if ("tools:rstudio" %in% search() &&
                    exists(".rs.invokeShinyWindowViewer", envir = as.environment("tools:rstudio"), mode = "function")) {
        get(".rs.invokeShinyWindowViewer", envir = as.environment("tools:rstudio"), mode = "function")
      } else NULL
      u <- ensure_url()
      if (is.function(rs_win) && grepl("^https?://", u)) {
        rs_win(u)
        return(invisible(u))
      }
      # Never jump out to Chrome/Firefox when inside RStudio unless viewer == "browser"
      rstudioapi::viewer(u)
      return(invisible(u))
    }
    vfn <- getOption("viewer")
    if (is.function(vfn)) {
      vfn(target)
    } else {
      utils::browseURL(target)
    }
    return(invisible(target))
  }

  if (viewer == "dialog") {
    dlg <- getOption("shinygadgets.showdialog")
    if (in_rstudio && is.function(dlg)) {
      u <- ensure_url()
      dlg(title, u, width = as.integer(width), height = as.integer(height))
      return(invisible(u))
    }
    return(.fia_open_viewer(target, viewer = "window", title = title, is_url = is_url,
                            html_str = html_str, static_slot = static_slot))
  }

  if (viewer == "pane") {
    if (in_rstudio) {
      rstudioapi::viewer(target)
    } else {
      vfn <- getOption("viewer")
      if (is.function(vfn)) vfn(target) else utils::browseURL(target)
    }
    return(invisible(target))
  }

  # viewer == "browser"
  utils::browseURL(target)
  invisible(target)
}

#' Retrieve the Latest Tuned `fia_workflow` from `fia_inspect()`
#'
#' Returns the current tuned `fia_workflow` object reflecting all parameter edits
#' run inside the active (or most recent) live `fia_inspect()` Viewer session.
#'
#' @return A `fia_workflow` object, or `NULL` if no live inspector session has been started.
#' @export
fia_inspect_workflow <- function() {
  if (!exists("cur_wf", envir = .fia_live_state, inherits = FALSE)) return(NULL)
  get("cur_wf", envir = .fia_live_state, inherits = FALSE)
}

#' Retrieve the Latest Tuned `fia_run_result` from `fia_inspect()`
#'
#' Returns the current live `fia_run_result` produced by the active (or most recent)
#' live `fia_inspect()` Viewer session.
#'
#' @return A `fia_run_result` object, or `NULL` if no live inspector session has been started.
#' @export
fia_inspect_result <- function() {
  if (!exists("cur_res", envir = .fia_live_state, inherits = FALSE)) return(NULL)
  get("cur_res", envir = .fia_live_state, inherits = FALSE)
}

# Build tunable parameter specs for all steps of a fia_workflow
.fia_build_workflow_tunables <- function(wf) {
  wf_steps <- unclass(wf)$steps
  out <- list()
  for (i in seq_along(wf_steps)) {
    st <- wf_steps[[i]]
    tps <- .extract_tunable_params(st$expr, step_id = st$id)
    if (length(tps) > 0L) {
      for (tp in tps) {
        tp$step_index <- i
        out[[length(out) + 1L]] <- tp
      }
    }
  }
  out
}

# Record reloadable file paths for workflow inputs so live tuning still works
# even if the user called fia_release(img, res) in their R script afterward!
.fia_extract_input_paths <- function(res) {
  inps <- attr(res, "inputs") %||% list()
  paths <- list()
  for (nm in names(inps)) {
    obj <- inps[[nm]]
    fp <- NULL
    if (inherits(obj, "fia_file_ref") && !is.null(obj$path) && file.exists(obj$path)) {
      fp <- obj$path
    } else if (inherits(obj, "fia_image") || inherits(obj, "fia_mask") || inherits(obj, "fia_labels")) {
      m <- fia_meta(obj)
      if (!is.null(m$file_path) && nzchar(m$file_path) && file.exists(m$file_path)) {
        fp <- m$file_path
      }
    }
    if (!is.null(fp)) paths[[nm]] <- fp
  }
  paths
}

.fia_reload_inputs_from_paths <- function(input_paths) {
  if (length(input_paths) == 0L) return(NULL)
  out <- list()
  for (nm in names(input_paths)) {
    p <- input_paths[[nm]]
    if (!file.exists(p)) return(NULL)
    out[[nm]] <- fia_read_image(p)
  }
  out
}

# Core live update handler (used both by httpuv POST /api/update and unit tests)
.fia_live_handle_update <- function(updates) {
  cur_wf <- get("cur_wf", envir = .fia_live_state, inherits = FALSE)
  cur_res <- get("cur_res", envir = .fia_live_state, inherits = FALSE)
  orig_ptrs <- get("orig_ptrs", envir = .fia_live_state, inherits = FALSE)
  caller_env <- get("caller_env", envir = .fia_live_state, inherits = FALSE)
  max_dim <- get("max_dim", envir = .fia_live_state, inherits = FALSE)
  input_paths <- if (exists("input_paths", envir = .fia_live_state, inherits = FALSE)) {
    get("input_paths", envir = .fia_live_state, inherits = FALSE)
  } else list()

  t_start <- proc.time()[3]
  res_obj <- tryCatch({
    new_wf <- .apply_workflow_param_updates(cur_wf, updates)
    new_res <- fia_run(new_wf, prev_run = cur_res, .caller_env = caller_env)
    list(ok = TRUE, wf = new_wf, res = new_res, reloaded = FALSE)
  }, error = function(e) {
    msg <- conditionMessage(e)
    # If the user freed the original image/result via fia_release(), transparently reload from disk!
    if (grepl("Null or released", msg, fixed = TRUE) && length(input_paths) > 0L) {
      reloaded_inps <- tryCatch(.fia_reload_inputs_from_paths(input_paths), error = function(e2) NULL)
      if (!is.null(reloaded_inps)) {
        return(tryCatch({
          new_wf <- .apply_workflow_param_updates(cur_wf, updates)
          new_res <- if (length(reloaded_inps) == 1L && identical(names(reloaded_inps)[1L], "input")) {
            fia_run(new_wf, reloaded_inps[[1L]], .caller_env = caller_env)
          } else {
            do.call(fia_run, c(list(wf = new_wf, .caller_env = caller_env), reloaded_inps))
          }
          list(ok = TRUE, wf = new_wf, res = new_res, reloaded = TRUE)
        }, error = function(e3) {
          list(ok = FALSE, error = conditionMessage(e3))
        }))
      }
    }
    if (grepl("Null or released", msg, fixed = TRUE)) {
      msg <- "Input handles were freed via fia_release(); re-run fia_inspect(wf, img) with a live image."
    }
    list(ok = FALSE, error = msg)
  })

  if (!isTRUE(res_obj$ok)) {
    return(list(ok = FALSE, error = res_obj$error %||% "Unknown error during workflow re-run"))
  }

  new_wf <- res_obj$wf
  new_res <- res_obj$res
  total_ms <- round((proc.time()[3] - t_start) * 1000.0, 2)

  # Deterministically release replaced temporary C++ handles without touching orig_ptrs or new_res
  keep_addrs <- unique(c(orig_ptrs, .fia_collect_handle_addrs(new_res)))
  .fia_release_handles_except(cur_res, keep_addrs)

  assign("cur_wf", new_wf, envir = .fia_live_state)
  assign("cur_res", new_res, envir = .fia_live_state)

  # Serialize ONLY recomputed (non-cached) steps for blazingly fast UI patching
  cached_flags <- attr(new_res, "cached")
  tms <- attr(new_res, "timings_ms") %||% numeric(0)
  wf_steps <- unclass(new_wf)$steps
  updated_steps <- list()
  recomp_ids <- character(0)

  for (i in seq_along(new_res)) {
    sid <- names(new_res)[i]
    was_cached <- if (!isTRUE(res_obj$reloaded) && !is.null(cached_flags) && i <= length(cached_flags)) isTRUE(cached_flags[i]) else FALSE
    if (was_cached) next

    recomp_ids <- c(recomp_ids, sid)
    st_meta <- if (i <= length(wf_steps)) wf_steps[[i]] else list(expr_text = sid, scalar_params = list())
    pl <- .classify_step_payload(sid, new_res[[sid]], max_dim = max_dim)
    # Key by step index ("1".."N") matching rec.steps[idx] (where rec.steps[0] is input)
    updated_steps[[as.character(i)]] <- list(
      index = i,
      id = sid,
      expr = st_meta$expr_text %||% sid,
      params = st_meta$scalar_params %||% list(),
      elapsed_ms = round(as.numeric(tms[sid] %||% 0), 2),
      payload = pl
    )
  }

  list(
    ok = TRUE,
    elapsed_total_ms = total_ms,
    recomputed_steps = as.list(recomp_ids),
    steps = updated_steps,
    workflow_code = .format_workflow_code(new_wf)
  )
}

# Core live reset handler (restores original workflow & result cleanly)
.fia_live_handle_reset <- function() {
  orig_wf <- get("orig_wf", envir = .fia_live_state, inherits = FALSE)
  orig_res <- get("orig_res", envir = .fia_live_state, inherits = FALSE)
  cur_res <- get("cur_res", envir = .fia_live_state, inherits = FALSE)
  orig_ptrs <- get("orig_ptrs", envir = .fia_live_state, inherits = FALSE)
  caller_env <- get("caller_env", envir = .fia_live_state, inherits = FALSE)
  max_dim <- get("max_dim", envir = .fia_live_state, inherits = FALSE)
  input_paths <- if (exists("input_paths", envir = .fia_live_state, inherits = FALSE)) {
    get("input_paths", envir = .fia_live_state, inherits = FALSE)
  } else list()

  rec <- tryCatch(
    .build_run_record(orig_res, row_label = attr(orig_res, "sample_id") %||% "Run 1", max_dim = max_dim),
    error = function(e) {
      if (grepl("Null or released", conditionMessage(e), fixed = TRUE) && length(input_paths) > 0L) {
        reloaded_inps <- .fia_reload_inputs_from_paths(input_paths)
        if (!is.null(reloaded_inps)) {
          orig_res <<- if (length(reloaded_inps) == 1L && identical(names(reloaded_inps)[1L], "input")) {
            fia_run(orig_wf, reloaded_inps[[1L]], .caller_env = caller_env)
          } else {
            do.call(fia_run, c(list(wf = orig_wf, .caller_env = caller_env), reloaded_inps))
          }
          assign("orig_res", orig_res, envir = .fia_live_state)
          assign("orig_ptrs", .fia_collect_handle_addrs(orig_res), envir = .fia_live_state)
          orig_ptrs <<- get("orig_ptrs", envir = .fia_live_state, inherits = FALSE)
          return(.build_run_record(orig_res, row_label = attr(orig_res, "sample_id") %||% "Run 1", max_dim = max_dim))
        }
      }
      stop(e)
    }
  )

  .fia_release_handles_except(cur_res, orig_ptrs)
  assign("cur_wf", orig_wf, envir = .fia_live_state)
  assign("cur_res", orig_res, envir = .fia_live_state)

  steps_map <- list()
  for (st in rec$steps) {
    if (st$index > 0L) steps_map[[as.character(st$index)]] <- st
  }

  list(
    ok = TRUE,
    elapsed_total_ms = 0,
    recomputed_steps = as.list(names(orig_res)),
    steps = steps_map,
    workflow_code = .format_workflow_code(orig_wf)
  )
}

# Launch a non-blocking localhost httpuv server serving the live fia_inspect() HTML5 app
.fia_start_live_inspector <- function(wf, res, viewer_data, max_dim = 1024L,
                                      caller_env = parent.frame(),
                                      viewer = getOption("rfia.viewer", "window"),
                                      open = interactive()) {
  if (!requireNamespace("httpuv", quietly = TRUE)) {
    stop("Package 'httpuv' is required for live workflow parameter tuning. Install with install.packages('httpuv') or pass live = FALSE.")
  }

  # Stop any prior live server cleanly
  fia_inspect_stop(quiet = TRUE)

  tok <- .fia_random_token()
  tunables <- .fia_build_workflow_tunables(wf)
  viewer_data$live <- list(
    enabled = TRUE,
    token = tok,
    workflow_name = unclass(wf)$name %||% "workflow",
    workflow_code = .format_workflow_code(wf),
    tunables = tunables
  )

  html_page <- .render_inspect_html(viewer_data)

  assign("orig_wf", wf, envir = .fia_live_state)
  assign("orig_res", res, envir = .fia_live_state)
  assign("orig_ptrs", .fia_collect_handle_addrs(res), envir = .fia_live_state)
  assign("input_paths", .fia_extract_input_paths(res), envir = .fia_live_state)
  assign("cur_wf", wf, envir = .fia_live_state)
  assign("cur_res", res, envir = .fia_live_state)
  assign("caller_env", caller_env, envir = .fia_live_state)
  assign("max_dim", as.integer(max_dim), envir = .fia_live_state)
  assign("token", tok, envir = .fia_live_state)
  assign("html_page", html_page, envir = .fia_live_state)

  json_resp <- function(obj, status = 200L) {
    list(
      status = status,
      headers = list("Content-Type" = "application/json; charset=utf-8", "Cache-Control" = "no-store"),
      body = as.character(jsonlite::toJSON(obj, auto_unbox = TRUE, null = "null", na = "null"))
    )
  }

  app <- list(
    call = function(req) {
      path <- req$PATH_INFO %||% "/"
      method <- toupper(req$REQUEST_METHOD %||% "GET")

      if (method == "GET" && (path == "/" || path == "/index.html")) {
        return(list(
          status = 200L,
          headers = list("Content-Type" = "text/html; charset=utf-8", "Cache-Control" = "no-store"),
          body = get("html_page", envir = .fia_live_state, inherits = FALSE)
        ))
      }

      if (method == "POST" && path %in% c("/api/update", "/api/reset")) {
        hdr_tok <- req$HTTP_X_FIA_TOKEN %||% ""
        if (!identical(hdr_tok, get("token", envir = .fia_live_state, inherits = FALSE))) {
          return(json_resp(list(ok = FALSE, error = "Invalid session token"), status = 403L))
        }
        if (path == "/api/reset") {
          return(json_resp(.fia_live_handle_reset()))
        }
        raw_body <- tryCatch(req$rook.input$read(), error = function(e) raw(0))
        body_txt <- if (length(raw_body) > 0L) rawToChar(raw_body) else "{}"
        parsed <- tryCatch(jsonlite::fromJSON(body_txt, simplifyVector = FALSE), error = function(e) list())
        updates <- parsed$updates %||% list()
        return(json_resp(.fia_live_handle_update(updates)))
      }

      list(status = 404L, headers = list("Content-Type" = "text/plain"), body = "Not found")
    }
  )

  port <- httpuv::randomPort(min = 10000L, max = 49151L, host = "127.0.0.1")
  srv <- httpuv::startServer("127.0.0.1", port, app)
  url <- sprintf("http://127.0.0.1:%d/", port)
  assign("server", srv, envir = .fia_live_state)
  assign("url", url, envir = .fia_live_state)

  if (isTRUE(open)) {
    .fia_open_viewer(url, viewer = viewer, title = paste0("rfia Inspector: ", unclass(wf)$name %||% "workflow"),
                     width = 1220L, height = 800L, is_url = TRUE)
  }
  invisible(url)
}
