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
        freed <<- freed + rfia_cpp_release_handle(z)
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

.fia_extract_query_param <- function(qs, key) {
  if (is.null(qs) || !nzchar(qs)) return("")
  pat <- paste0("(?:^|[?&])", key, "=([^&]+)")
  m <- regmatches(qs, regexpr(pat, qs, perl = TRUE))
  if (length(m) == 0L || !nzchar(m)) return("")
  utils::URLdecode(sub(paste0("^(?:[?&])?", key, "="), "", m))
}

.fia_extract_query_token <- function(qs) {
  .fia_extract_query_param(qs, "token")
}

.fia_inject_static_lifecycle <- function(html_str, token) {
  snip <- paste0(
    "<script>",
    .fia_window_lifecycle_js(),
    "fiaConnectLifecycle(",
    as.character(jsonlite::toJSON(token, auto_unbox = TRUE)),
    ");</script></body>"
  )
  if (grepl("</body>", html_str, fixed = TRUE)) {
    sub("</body>", snip, html_str, fixed = TRUE)
  } else {
    paste0(html_str, snip)
  }
}

.fia_schedule_server_autostop <- function(srv, slot, get_ws_count, delay = 2.0) {
  if (!requireNamespace("later", quietly = TRUE)) return(invisible(NULL))
  later::later(function() {
    if (get_ws_count() > 0L) return()
    cur <- if (exists(slot, envir = .fia_live_state, inherits = FALSE)) {
      get(slot, envir = .fia_live_state, inherits = FALSE)
    } else NULL
    if (identical(cur, srv)) {
      tryCatch(httpuv::stopServer(srv), error = function(e) NULL)
      assign(slot, NULL, envir = .fia_live_state)
      if (identical(slot, "server")) assign("url", NULL, envir = .fia_live_state)
    }
  }, delay = delay)
  invisible(NULL)
}

.fia_call_shiny_hooks <- function(hook_name, app_url) {
  hooks <- getHook(hook_name)
  if (is.null(hooks)) return(invisible(NULL))
  if (!is.list(hooks)) hooks <- list(hooks)
  for (fn in hooks) {
    if (is.function(fn)) {
      tryCatch(fn(app_url), error = function(e) NULL)
    }
  }
  invisible(NULL)
}

# Shared blocking modal httpuv server for interactive pickers (fia_get_user_roi(),
# fia_get_user_files()). Integrates with RStudio's official shiny.onAppStart /
# shiny.onAppStop hooks so RStudio automatically closes its internal window right
# after our brief "Saved!" banner AND cleanly opens sequential windows in batches.
# Also tracks WebSocket onClose + pagehide/beforeunload beacon so clicking the
# red X close button ALWAYS stops the blocking R loop (~0.55s reload grace).
.fia_run_modal_server <- function(html, token, title, wait_msg,
                                  viewer = getOption("rfia.viewer", "window"),
                                  width = 1220L, height = 800L,
                                  api_handler = NULL,
                                  disconnect_grace = 0.50,
                                  save_banner_sec = 0.55,
                                  hb_timeout = 2.8) {
  done <- FALSE
  res_status <- "cancelled"
  res_payload <- NULL
  active_ws <- list()
  ws_next_id <- 0L
  ever_connected <- FALSE
  disconnect_at <- NA_real_
  close_signal_at <- NA_real_
  last_hb_ack <- NA_real_
  last_hb_sent <- NA_real_

  check_req_token <- function(req) {
    hdr_tok <- req$HTTP_X_FIA_TOKEN %||% ""
    if (identical(hdr_tok, token)) return(TRUE)
    identical(.fia_extract_query_token(req$QUERY_STRING %||% ""), token)
  }

  app <- list(
    call = function(req) {
      method <- toupper(req$REQUEST_METHOD %||% "GET")
      path <- req$PATH_INFO %||% "/"
      if (method == "GET" && (path == "/" || path == "/index.html")) {
        # A fresh page load (e.g. Cmd+R reload) cancels any pending close signal!
        close_signal_at <<- NA_real_
        disconnect_at <<- NA_real_
        if (ever_connected) last_hb_ack <<- proc.time()[3]
        return(list(
          status = 200L,
          headers = list("Content-Type" = "text/html; charset=utf-8", "Cache-Control" = "no-store"),
          body = html
        ))
      }
      if (method == "POST" && path == "/api/close") {
        if (!check_req_token(req)) {
          return(list(status = 403L, headers = list("Content-Type" = "application/json"), body = '{"ok":false}'))
        }
        if (!done) {
          close_signal_at <<- proc.time()[3]
        }
        return(list(status = 200L, headers = list("Content-Type" = "application/json"), body = '{"ok":true}'))
      }
      if (method == "POST" && path %in% c("/api/save", "/api/cancel")) {
        if (!check_req_token(req)) {
          return(list(status = 403L, headers = list("Content-Type" = "application/json"), body = '{"ok":false}'))
        }
        if (path == "/api/save") {
          body_raw <- req$rook.input$read_lines()
          body_txt <- paste(body_raw, collapse = "\n")
          res_payload <<- jsonlite::fromJSON(body_txt, simplifyVector = FALSE)
          res_status <<- "saved"
        } else {
          res_status <<- "cancelled"
        }
        done <<- TRUE
        return(list(status = 200L, headers = list("Content-Type" = "application/json"), body = '{"ok":true}'))
      }
      if (method == "POST" && is.function(api_handler)) {
        if (!check_req_token(req)) {
          return(list(status = 403L, headers = list("Content-Type" = "application/json"), body = '{"ok":false}'))
        }
        last_hb_ack <<- proc.time()[3]
        resp <- api_handler(path, req)
        if (!is.null(resp)) return(resp)
      }
      list(status = 404L, headers = list("Content-Type" = "text/plain"), body = "Not found")
    },
    onWSOpen = function(ws) {
      qs_tok <- .fia_extract_query_token(ws$request$QUERY_STRING %||% "")
      if (!identical(qs_tok, token)) {
        tryCatch(ws$close(), error = function(e) NULL)
        return()
      }
      ws_next_id <<- ws_next_id + 1L
      wid <- as.character(ws_next_id)
      active_ws[[wid]] <<- ws
      now <- proc.time()[3]
      ever_connected <<- TRUE
      disconnect_at <<- NA_real_
      close_signal_at <<- NA_real_
      last_hb_ack <<- now
      last_hb_sent <<- now
      ws$onMessage(function(binary, message) {
        last_hb_ack <<- proc.time()[3]
        invisible(NULL)
      })
      ws$onClose(function() {
        active_ws[[wid]] <<- NULL
        if (length(active_ws) == 0L && !done) {
          disconnect_at <<- proc.time()[3]
        }
      })
    }
  )

  port <- httpuv::randomPort(min = 10000L, max = 49151L, host = "127.0.0.1")
  srv <- httpuv::startServer("127.0.0.1", port, app)
  # Match Shiny's exact URL shape (no trailing slash) so RStudio's onAppStart/onAppStop
  # hooks match and auto-close the internal RStudio window cleanly!
  url <- sprintf("http://127.0.0.1:%d", port)
  hooks_started <- FALSE
  hooks_stopped <- FALSE
  stop_app_and_server <- function() {
    if (hooks_started && !hooks_stopped) {
      hooks_stopped <<- TRUE
      .fia_call_shiny_hooks("shiny.onAppStop", url)
    }
    tryCatch(httpuv::stopServer(srv), error = function(e) NULL)
  }
  on.exit(stop_app_and_server(), add = TRUE)

  if (!is.null(wait_msg) && nzchar(wait_msg)) message(wait_msg)
  if (!is.null(viewer)) {
    .fia_open_viewer(url, viewer = viewer, title = title,
                     width = as.integer(width), height = as.integer(height), is_url = TRUE)
    hooks_started <- TRUE
    .fia_call_shiny_hooks("shiny.onAppStart", url)
  }

  while (!done) {
    httpuv::service(50L)
    now <- proc.time()[3]

    # Path 1: pagehide/beforeunload/unload beacon arrived and no reload followed
    if (!is.na(close_signal_at) && (now - close_signal_at) >= disconnect_grace) {
      res_status <- "closed"
      done <- TRUE
      break
    }

    # Path 2: all WebSockets closed and no reconnect followed
    if (!is.na(disconnect_at) && length(active_ws) == 0L && (now - disconnect_at) >= disconnect_grace) {
      res_status <- "closed"
      done <- TRUE
      break
    }

    # Path 3: server-initiated WebSocket heartbeat watchdog (WebSocket.onmessage is NEVER
    # throttled in background windows, so missing hb_ack guarantees the renderer died/closed!)
    if (ever_connected && length(active_ws) > 0L) {
      if (is.na(last_hb_sent) || (now - last_hb_sent) >= 0.75) {
        last_hb_sent <- now
        for (wid in names(active_ws)) {
          ws_obj <- active_ws[[wid]]
          ok_send <- tryCatch({ ws_obj$send("hb"); TRUE }, error = function(e) FALSE)
          if (!ok_send) active_ws[[wid]] <- NULL
        }
        if (length(active_ws) == 0L && is.na(disconnect_at)) {
          disconnect_at <- now
        }
      }
      if (!is.na(last_hb_ack) && (now - last_hb_ack) >= hb_timeout) {
        res_status <- "closed"
        done <- TRUE
        break
      }
    }
  }

  # Keep server alive briefly after save/cancel so the user clearly sees the
  # "Saved!" banner, then fire shiny.onAppStop so RStudio closes the window cleanly!
  if (identical(res_status, "saved") && save_banner_sec > 0) {
    t_end <- proc.time()[3] + save_banner_sec
    while (proc.time()[3] < t_end) {
      httpuv::service(25L)
      if (length(active_ws) == 0L && (proc.time()[3] > (t_end - save_banner_sec + 0.10))) break
    }
  } else if (identical(res_status, "cancelled")) {
    t_end <- proc.time()[3] + 0.22
    while (proc.time()[3] < t_end) {
      httpuv::service(25L)
      if (length(active_ws) == 0L && (proc.time()[3] > (t_end - 0.14))) break
    }
  } else {
    for (k in 1:2) httpuv::service(20L)
  }

  stop_app_and_server()
  if (hooks_started) Sys.sleep(0.12)

  list(status = res_status, payload = res_payload)
}

# Serve a single static HTML string on a managed localhost httpuv slot so RStudio's
# internal pop-up window (`getOption("shiny.launch.browser")`) opens without ever
# jumping out to Chrome/Firefox or blocking the R console. Auto-stops cleanly when
# the RStudio window is closed!
.fia_serve_static_html <- function(html_str, slot = "static_server") {
  prev <- if (exists(slot, envir = .fia_live_state, inherits = FALSE)) {
    get(slot, envir = .fia_live_state, inherits = FALSE)
  } else NULL
  if (!is.null(prev)) {
    tryCatch(httpuv::stopServer(prev), error = function(e) NULL)
    assign(slot, NULL, envir = .fia_live_state)
  }
  tok <- .fia_random_token()
  html_wrapped <- .fia_inject_static_lifecycle(html_str, tok)
  html_key <- paste0(slot, "_html")
  assign(html_key, html_wrapped, envir = .fia_live_state)
  ws_count <- 0L
  srv <- NULL
  app <- list(
    call = function(req) {
      method <- toupper(req$REQUEST_METHOD %||% "GET")
      path <- req$PATH_INFO %||% "/"
      if (method == "POST" && path == "/api/close") {
        if (identical(.fia_extract_query_token(req$QUERY_STRING %||% ""), tok)) {
          .fia_schedule_server_autostop(srv, slot, function() ws_count, delay = 1.2)
        }
        return(list(status = 200L, headers = list("Content-Type" = "application/json"), body = '{"ok":true}'))
      }
      list(
        status = 200L,
        headers = list("Content-Type" = "text/html; charset=utf-8", "Cache-Control" = "no-store"),
        body = get(html_key, envir = .fia_live_state, inherits = FALSE)
      )
    },
    onWSOpen = function(ws) {
      if (!identical(.fia_extract_query_token(ws$request$QUERY_STRING %||% ""), tok)) {
        tryCatch(ws$close(), error = function(e) NULL)
        return()
      }
      ws_count <<- ws_count + 1L
      ws$onMessage(function(binary, message) invisible(NULL))
      ws$onClose(function() {
        ws_count <<- max(0L, ws_count - 1L)
        if (ws_count == 0L) {
          .fia_schedule_server_autostop(srv, slot, function() ws_count, delay = 2.0)
        }
      })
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
    tps <- .extract_tunable_params(st$expr, step_id = st$id, include_defaults = TRUE)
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

.fia_live_collect_keep_addrs <- function(exclude_row = NULL, extra_obj = NULL) {
  keep <- if (exists("orig_ptrs", envir = .fia_live_state, inherits = FALSE)) {
    get("orig_ptrs", envir = .fia_live_state, inherits = FALSE)
  } else character(0)
  if (!is.null(extra_obj)) keep <- c(keep, .fia_collect_handle_addrs(extra_obj))
  row_runs <- if (exists("row_cur_runs", envir = .fia_live_state, inherits = FALSE)) {
    get("row_cur_runs", envir = .fia_live_state, inherits = FALSE)
  } else NULL
  if (is.list(row_runs)) {
    for (i in seq_along(row_runs)) {
      if (!is.null(exclude_row) && identical(as.integer(i), as.integer(exclude_row))) next
      keep <- c(keep, .fia_collect_handle_addrs(row_runs[[i]]))
    }
  }
  unique(keep)
}

# Lazy on-demand row loader (used by GET /api/record?row=<0-based> and unit tests)
.fia_live_handle_record <- function(row_idx = 0L) {
  r_idx <- suppressWarnings(as.integer(row_idx)) + 1L
  row_meta <- if (exists("row_meta", envir = .fia_live_state, inherits = FALSE)) {
    get("row_meta", envir = .fia_live_state, inherits = FALSE)
  } else NULL
  n_rows <- if (is.list(row_meta)) length(row_meta) else 1L
  if (is.na(r_idx) || r_idx < 1L || r_idx > n_rows) {
    return(list(ok = FALSE, error = sprintf("Row index %s out of range (0..%d)", as.character(row_idx), n_rows - 1L)))
  }

  assign("active_row", r_idx, envir = .fia_live_state)
  max_dim <- get("max_dim", envir = .fia_live_state, inherits = FALSE)
  caller_env <- get("caller_env", envir = .fia_live_state, inherits = FALSE)

  row_builder <- if (exists("row_builder", envir = .fia_live_state, inherits = FALSE)) {
    get("row_builder", envir = .fia_live_state, inherits = FALSE)
  } else NULL
  row_cur_runs <- if (exists("row_cur_runs", envir = .fia_live_state, inherits = FALSE)) {
    get("row_cur_runs", envir = .fia_live_state, inherits = FALSE)
  } else NULL

  if (!is.null(row_cur_runs)) {
    cur_wf <- get("cur_wf", envir = .fia_live_state, inherits = FALSE)
    cur_wf_ver <- get("cur_wf_ver", envir = .fia_live_state, inherits = FALSE)
    row_wf_ver <- get("row_wf_ver", envir = .fia_live_state, inherits = FALSE)
    row_input_paths <- get("row_input_paths", envir = .fia_live_state, inherits = FALSE)
    meta <- row_meta[[r_idx]]
    r_paths <- if (r_idx <= length(row_input_paths)) row_input_paths[[r_idx]] else list()
    target_res <- row_cur_runs[[r_idx]]

    # If workflow parameters were tuned on another row, bring this row up to date cleanly!
    if (!is.null(cur_wf) && !identical(row_wf_ver[r_idx], cur_wf_ver)) {
      upd <- tryCatch({
        new_res <- fia_run(cur_wf, prev_run = target_res, .caller_env = caller_env)
        list(ok = TRUE, res = new_res)
      }, error = function(e) {
        msg <- conditionMessage(e)
        if (grepl("Null or released", msg, fixed = TRUE) && length(r_paths) > 0L) {
          reloaded_inps <- tryCatch(.fia_reload_inputs_from_paths(r_paths), error = function(e2) NULL)
          if (!is.null(reloaded_inps)) {
            return(tryCatch({
              new_res <- if (length(reloaded_inps) == 1L && identical(names(reloaded_inps)[1L], "input")) {
                fia_run(cur_wf, reloaded_inps[[1L]], .caller_env = caller_env)
              } else {
                do.call(fia_run, c(list(wf = cur_wf, .caller_env = caller_env), reloaded_inps))
              }
              list(ok = TRUE, res = new_res)
            }, error = function(e3) list(ok = FALSE, error = conditionMessage(e3))))
          }
        }
        list(ok = FALSE, error = msg)
      })
      if (!isTRUE(upd$ok)) {
        return(list(ok = FALSE, error = upd$error %||% "Failed to apply tuned workflow to row"))
      }
      keep_addrs <- .fia_live_collect_keep_addrs(exclude_row = r_idx, extra_obj = upd$res)
      .fia_release_handles_except(target_res, keep_addrs)
      target_res <- upd$res
      row_cur_runs[[r_idx]] <- target_res
      row_wf_ver[r_idx] <- cur_wf_ver
      assign("row_cur_runs", row_cur_runs, envir = .fia_live_state)
      assign("row_wf_ver", row_wf_ver, envir = .fia_live_state)
    }

    assign("cur_res", target_res, envir = .fia_live_state)

    rec <- tryCatch(
      .build_run_record(target_res, row_label = meta$label, dims = meta$dims,
                        extra_overlays = meta$extra_overlays %||% list(), max_dim = max_dim),
      error = function(e) {
        if (grepl("Null or released", conditionMessage(e), fixed = TRUE) && length(r_paths) > 0L && !is.null(cur_wf)) {
          reloaded_inps <- .fia_reload_inputs_from_paths(r_paths)
          if (!is.null(reloaded_inps)) {
            re_res <- if (length(reloaded_inps) == 1L && identical(names(reloaded_inps)[1L], "input")) {
              fia_run(cur_wf, reloaded_inps[[1L]], .caller_env = caller_env)
            } else {
              do.call(fia_run, c(list(wf = cur_wf, .caller_env = caller_env), reloaded_inps))
            }
            row_cur_runs[[r_idx]] <<- re_res
            row_wf_ver[r_idx] <<- cur_wf_ver
            assign("row_cur_runs", row_cur_runs, envir = .fia_live_state)
            assign("row_wf_ver", row_wf_ver, envir = .fia_live_state)
            assign("cur_res", re_res, envir = .fia_live_state)
            return(.build_run_record(re_res, row_label = meta$label, dims = meta$dims,
                                     extra_overlays = meta$extra_overlays %||% list(), max_dim = max_dim))
          }
        }
        stop(e)
      }
    )
    return(list(ok = TRUE, row_idx = r_idx - 1L, record = rec))
  }

  if (is.function(row_builder)) {
    rec <- tryCatch(row_builder(r_idx), error = function(e) list(.err = conditionMessage(e)))
    if (is.list(rec) && !is.null(rec$.err)) {
      return(list(ok = FALSE, error = rec$.err))
    }
    return(list(ok = TRUE, row_idx = r_idx - 1L, record = rec))
  }

  list(ok = FALSE, error = "No lazy row source available")
}

# Core live update handler (used both by httpuv POST /api/update and unit tests)
.fia_live_handle_update <- function(updates, row_idx = NULL) {
  cur_wf <- get("cur_wf", envir = .fia_live_state, inherits = FALSE)
  row_cur_runs <- if (exists("row_cur_runs", envir = .fia_live_state, inherits = FALSE)) {
    get("row_cur_runs", envir = .fia_live_state, inherits = FALSE)
  } else NULL

  r_idx <- if (!is.null(row_idx)) {
    suppressWarnings(as.integer(row_idx)) + 1L
  } else if (exists("active_row", envir = .fia_live_state, inherits = FALSE)) {
    as.integer(get("active_row", envir = .fia_live_state, inherits = FALSE))
  } else 1L

  if (!is.null(row_cur_runs)) {
    if (is.na(r_idx) || r_idx < 1L || r_idx > length(row_cur_runs)) r_idx <- 1L
    assign("active_row", r_idx, envir = .fia_live_state)
    cur_res <- row_cur_runs[[r_idx]]
    row_input_paths <- get("row_input_paths", envir = .fia_live_state, inherits = FALSE)
    input_paths <- if (r_idx <= length(row_input_paths)) row_input_paths[[r_idx]] else list()
  } else {
    cur_res <- get("cur_res", envir = .fia_live_state, inherits = FALSE)
    input_paths <- if (exists("input_paths", envir = .fia_live_state, inherits = FALSE)) {
      get("input_paths", envir = .fia_live_state, inherits = FALSE)
    } else list()
  }

  caller_env <- get("caller_env", envir = .fia_live_state, inherits = FALSE)
  max_dim <- get("max_dim", envir = .fia_live_state, inherits = FALSE)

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

  # Deterministically release replaced temporary C++ handles without touching orig_ptrs, other rows, or new_res
  keep_addrs <- .fia_live_collect_keep_addrs(exclude_row = if (!is.null(row_cur_runs)) r_idx else NULL, extra_obj = new_res)
  .fia_release_handles_except(cur_res, keep_addrs)

  cur_wf_ver <- if (exists("cur_wf_ver", envir = .fia_live_state, inherits = FALSE)) {
    as.integer(get("cur_wf_ver", envir = .fia_live_state, inherits = FALSE)) + 1L
  } else 1L
  assign("cur_wf", new_wf, envir = .fia_live_state)
  assign("cur_wf_ver", cur_wf_ver, envir = .fia_live_state)
  assign("cur_res", new_res, envir = .fia_live_state)
  if (!is.null(row_cur_runs)) {
    row_cur_runs[[r_idx]] <- new_res
    row_wf_ver <- get("row_wf_ver", envir = .fia_live_state, inherits = FALSE)
    row_wf_ver[r_idx] <- cur_wf_ver
    assign("row_cur_runs", row_cur_runs, envir = .fia_live_state)
    assign("row_wf_ver", row_wf_ver, envir = .fia_live_state)
  }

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
    row_idx = r_idx - 1L,
    elapsed_total_ms = total_ms,
    recomputed_steps = as.list(recomp_ids),
    steps = updated_steps,
    workflow_code = .format_workflow_code(new_wf)
  )
}

# Core live reset handler (restores original workflow & result cleanly)
.fia_live_handle_reset <- function(row_idx = NULL) {
  orig_wf <- get("orig_wf", envir = .fia_live_state, inherits = FALSE)
  orig_ptrs <- get("orig_ptrs", envir = .fia_live_state, inherits = FALSE)
  caller_env <- get("caller_env", envir = .fia_live_state, inherits = FALSE)
  max_dim <- get("max_dim", envir = .fia_live_state, inherits = FALSE)

  row_orig_runs <- if (exists("row_orig_runs", envir = .fia_live_state, inherits = FALSE)) {
    get("row_orig_runs", envir = .fia_live_state, inherits = FALSE)
  } else NULL
  row_cur_runs <- if (exists("row_cur_runs", envir = .fia_live_state, inherits = FALSE)) {
    get("row_cur_runs", envir = .fia_live_state, inherits = FALSE)
  } else NULL

  r_idx <- if (!is.null(row_idx)) {
    suppressWarnings(as.integer(row_idx)) + 1L
  } else if (exists("active_row", envir = .fia_live_state, inherits = FALSE)) {
    as.integer(get("active_row", envir = .fia_live_state, inherits = FALSE))
  } else 1L

  if (!is.null(row_orig_runs)) {
    if (is.na(r_idx) || r_idx < 1L || r_idx > length(row_orig_runs)) r_idx <- 1L
    assign("active_row", r_idx, envir = .fia_live_state)
    row_meta <- get("row_meta", envir = .fia_live_state, inherits = FALSE)
    row_input_paths <- get("row_input_paths", envir = .fia_live_state, inherits = FALSE)
    meta <- row_meta[[r_idx]]
    r_paths <- if (r_idx <= length(row_input_paths)) row_input_paths[[r_idx]] else list()
    target_orig <- row_orig_runs[[r_idx]]

    rec <- tryCatch(
      .build_run_record(target_orig, row_label = meta$label, dims = meta$dims,
                        extra_overlays = meta$extra_overlays %||% list(), max_dim = max_dim),
      error = function(e) {
        if (grepl("Null or released", conditionMessage(e), fixed = TRUE) && length(r_paths) > 0L) {
          reloaded_inps <- .fia_reload_inputs_from_paths(r_paths)
          if (!is.null(reloaded_inps)) {
            target_orig <<- if (length(reloaded_inps) == 1L && identical(names(reloaded_inps)[1L], "input")) {
              fia_run(orig_wf, reloaded_inps[[1L]], .caller_env = caller_env)
            } else {
              do.call(fia_run, c(list(wf = orig_wf, .caller_env = caller_env), reloaded_inps))
            }
            row_orig_runs[[r_idx]] <<- target_orig
            assign("row_orig_runs", row_orig_runs, envir = .fia_live_state)
            orig_ptrs <<- unique(c(orig_ptrs, .fia_collect_handle_addrs(target_orig)))
            assign("orig_ptrs", orig_ptrs, envir = .fia_live_state)
            return(.build_run_record(target_orig, row_label = meta$label, dims = meta$dims,
                                     extra_overlays = meta$extra_overlays %||% list(), max_dim = max_dim))
          }
        }
        stop(e)
      }
    )

    if (is.list(row_cur_runs)) {
      for (rr in row_cur_runs) .fia_release_handles_except(rr, orig_ptrs)
    }
    assign("row_cur_runs", row_orig_runs, envir = .fia_live_state)
    assign("row_wf_ver", integer(length(row_orig_runs)), envir = .fia_live_state)
    assign("cur_wf", orig_wf, envir = .fia_live_state)
    assign("cur_wf_ver", 0L, envir = .fia_live_state)
    assign("cur_res", target_orig, envir = .fia_live_state)

    steps_map <- list()
    for (st in rec$steps) {
      if (st$index > 0L) steps_map[[as.character(st$index)]] <- st
    }
    return(list(
      ok = TRUE,
      row_idx = r_idx - 1L,
      elapsed_total_ms = 0,
      recomputed_steps = as.list(names(target_orig)),
      steps = steps_map,
      workflow_code = .format_workflow_code(orig_wf)
    ))
  }

  orig_res <- get("orig_res", envir = .fia_live_state, inherits = FALSE)
  cur_res <- get("cur_res", envir = .fia_live_state, inherits = FALSE)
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
  assign("cur_wf_ver", 0L, envir = .fia_live_state)
  assign("cur_res", orig_res, envir = .fia_live_state)

  steps_map <- list()
  for (st in rec$steps) {
    if (st$index > 0L) steps_map[[as.character(st$index)]] <- st
  }

  list(
    ok = TRUE,
    row_idx = 0L,
    elapsed_total_ms = 0,
    recomputed_steps = as.list(names(orig_res)),
    steps = steps_map,
    workflow_code = .format_workflow_code(orig_wf)
  )
}

# Launch a non-blocking localhost httpuv server serving the live fia_inspect() HTML5 app
# (supports single-run live tuning, multi-row lazy data.table live tuning, and lazy image tables)
.fia_start_live_inspector <- function(wf = NULL, res = NULL, viewer_data, max_dim = 1024L,
                                      caller_env = parent.frame(),
                                      viewer = getOption("rfia.viewer", "window"),
                                      open = interactive(),
                                      lazy = FALSE,
                                      row_runs = NULL,
                                      row_meta = NULL,
                                      row_builder = NULL) {
  if (!requireNamespace("httpuv", quietly = TRUE)) {
    stop("Package 'httpuv' is required for live workflow parameter tuning. Install with install.packages('httpuv') or pass live = FALSE.")
  }

  # Stop any prior live server cleanly
  fia_inspect_stop(quiet = TRUE)

  tok <- .fia_random_token()
  has_live_wf <- !is.null(wf) && (!is.null(res) || !is.null(row_runs))
  tunables <- if (has_live_wf) .fia_build_workflow_tunables(wf) else list()
  viewer_data$live <- list(
    enabled = isTRUE(has_live_wf),
    lazy = isTRUE(lazy),
    token = tok,
    workflow_name = if (!is.null(wf)) (unclass(wf)$name %||% "workflow") else "inspector",
    workflow_code = if (!is.null(wf)) .format_workflow_code(wf) else "",
    tunables = tunables
  )

  html_page <- .render_inspect_html(viewer_data)

  orig_ptrs <- character(0)
  if (!is.null(row_runs)) {
    for (rr in row_runs) orig_ptrs <- c(orig_ptrs, .fia_collect_handle_addrs(rr))
    orig_ptrs <- unique(orig_ptrs)
    row_input_paths <- lapply(row_runs, .fia_extract_input_paths)
  } else {
    if (!is.null(res)) orig_ptrs <- .fia_collect_handle_addrs(res)
    row_input_paths <- NULL
  }

  assign("orig_wf", wf, envir = .fia_live_state)
  assign("orig_res", res, envir = .fia_live_state)
  assign("orig_ptrs", orig_ptrs, envir = .fia_live_state)
  assign("input_paths", if (!is.null(res)) .fia_extract_input_paths(res) else list(), envir = .fia_live_state)
  assign("cur_wf", wf, envir = .fia_live_state)
  assign("cur_wf_ver", 0L, envir = .fia_live_state)
  assign("cur_res", res, envir = .fia_live_state)
  assign("active_row", 1L, envir = .fia_live_state)
  assign("row_orig_runs", row_runs, envir = .fia_live_state)
  assign("row_cur_runs", row_runs, envir = .fia_live_state)
  assign("row_wf_ver", if (!is.null(row_runs)) integer(length(row_runs)) else NULL, envir = .fia_live_state)
  assign("row_input_paths", row_input_paths, envir = .fia_live_state)
  assign("row_meta", row_meta, envir = .fia_live_state)
  assign("row_builder", row_builder, envir = .fia_live_state)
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

  ws_count <- 0L
  srv <- NULL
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

      if (method == "GET" && path == "/api/record") {
        hdr_tok <- req$HTTP_X_FIA_TOKEN %||% ""
        qs_tok <- .fia_extract_query_token(req$QUERY_STRING %||% "")
        expected_tok <- get("token", envir = .fia_live_state, inherits = FALSE)
        if (!identical(hdr_tok, expected_tok) && !identical(qs_tok, expected_tok)) {
          return(json_resp(list(ok = FALSE, error = "Invalid session token"), status = 403L))
        }
        row_str <- .fia_extract_query_param(req$QUERY_STRING %||% "", "row")
        row_idx <- if (nzchar(row_str)) suppressWarnings(as.integer(row_str)) else 0L
        return(json_resp(.fia_live_handle_record(row_idx)))
      }

      if (method == "POST" && path == "/api/close") {
        hdr_tok <- req$HTTP_X_FIA_TOKEN %||% ""
        qs_tok <- .fia_extract_query_token(req$QUERY_STRING %||% "")
        if (identical(hdr_tok, tok) || identical(qs_tok, tok)) {
          .fia_schedule_server_autostop(srv, "server", function() ws_count, delay = 1.5)
        }
        return(json_resp(list(ok = TRUE)))
      }

      if (method == "POST" && path %in% c("/api/update", "/api/reset")) {
        hdr_tok <- req$HTTP_X_FIA_TOKEN %||% ""
        if (!identical(hdr_tok, get("token", envir = .fia_live_state, inherits = FALSE))) {
          return(json_resp(list(ok = FALSE, error = "Invalid session token"), status = 403L))
        }
        raw_body <- tryCatch(req$rook.input$read(), error = function(e) raw(0))
        body_txt <- if (length(raw_body) > 0L) rawToChar(raw_body) else "{}"
        parsed <- tryCatch(jsonlite::fromJSON(body_txt, simplifyVector = FALSE), error = function(e) list())
        if (path == "/api/reset") {
          return(json_resp(.fia_live_handle_reset(row_idx = parsed$row_idx)))
        }
        updates <- parsed$updates %||% list()
        return(json_resp(.fia_live_handle_update(updates, row_idx = parsed$row_idx)))
      }

      list(status = 404L, headers = list("Content-Type" = "text/plain"), body = "Not found")
    },
    onWSOpen = function(ws) {
      if (!identical(.fia_extract_query_token(ws$request$QUERY_STRING %||% ""), tok)) {
        tryCatch(ws$close(), error = function(e) NULL)
        return()
      }
      ws_count <<- ws_count + 1L
      ws$onMessage(function(binary, message) invisible(NULL))
      ws$onClose(function() {
        ws_count <<- max(0L, ws_count - 1L)
        if (ws_count == 0L) {
          .fia_schedule_server_autostop(srv, "server", function() ws_count, delay = 2.0)
        }
      })
    }
  )

  port <- httpuv::randomPort(min = 10000L, max = 49151L, host = "127.0.0.1")
  srv <- httpuv::startServer("127.0.0.1", port, app)
  url <- sprintf("http://127.0.0.1:%d/", port)
  assign("server", srv, envir = .fia_live_state)
  assign("url", url, envir = .fia_live_state)

  if (isTRUE(open)) {
    win_title <- if (!is.null(wf)) paste0("rfia Inspector: ", unclass(wf)$name %||% "workflow") else "rfia Inspector"
    .fia_open_viewer(url, viewer = viewer, title = win_title,
                     width = 1220L, height = 800L, is_url = TRUE)
  }
  invisible(url)
}
