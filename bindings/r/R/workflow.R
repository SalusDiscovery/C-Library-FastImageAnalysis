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
    } else if (is.symbol(a) && (identical(a, as.symbol("T")) || identical(a, as.symbol("F")))) {
      out[[nm]] <- identical(a, as.symbol("T"))
    } else if (is.call(a) && identical(a[[1]], quote(c))) {
      vals <- as.list(a)[-1]
      if (length(vals) <= 4L && all(vapply(vals, function(v) is.numeric(v) || is.character(v) || is.logical(v), logical(1)))) {
        out[[nm]] <- unlist(vals)
      }
    }
  }
  out
}

# Compute clean slider range & step size for a numeric/integer literal
.compute_slider_bounds <- function(val, kind) {
  v <- as.numeric(val)
  if (!is.finite(v)) v <- 0
  if (identical(kind, "int")) {
    iv <- as.integer(round(v))
    if (iv == 0L) return(list(min = 0L, max = 20L, step = 1L))
    if (iv > 0L)  return(list(min = 0L, max = max(20L, as.integer(ceiling(iv * 4))), step = 1L))
    span <- max(20L, as.integer(ceiling(abs(iv) * 3)))
    return(list(min = -span, max = span, step = 1L))
  }
  # Floating-point num
  if (v == 0) return(list(min = -10, max = 10, step = 0.1))
  av <- abs(v)
  # Pick a clean 1-2-5 step size (~1/40 of range)
  nice_step <- function(span) {
    raw <- span / 80
    pow10 <- 10 ^ floor(log10(raw))
    m <- raw / pow10
    s <- if (m <= 1.5) 1 else if (m <= 3.5) 2 else if (m <= 7.5) 5 else 10
    s * pow10
  }
  if (v > 0) {
    hi <- if (av <= 1.0 && av >= 0.05) max(2.0, signif(av * 2.5, 2)) else signif(av * 4.0, 2)
    return(list(min = 0, max = hi, step = nice_step(hi)))
  }
  hi <- signif(av * 3.0, 2)
  list(min = -hi, max = hi, step = nice_step(2 * hi))
}

.is_atomic_literal_node <- function(node) {
  if ((is.numeric(node) || is.logical(node) || is.character(node)) && length(node) == 1L && !is.na(node)) {
    return(TRUE)
  }
  # R shorthand logical symbols `T` and `F`
  if (is.symbol(node) && (identical(node, as.symbol("T")) || identical(node, as.symbol("F")))) {
    return(TRUE)
  }
  # Unary minus on numeric literal (e.g. -5.2)
  if (is.call(node) && length(node) == 2L && identical(node[[1L]], as.symbol("-")) &&
      is.numeric(node[[2L]]) && length(node[[2L]]) == 1L && !is.na(node[[2L]])) {
    return(TRUE)
  }
  FALSE
}

.literal_node_value <- function(node) {
  if (is.symbol(node)) {
    if (identical(node, as.symbol("T"))) return(TRUE)
    if (identical(node, as.symbol("F"))) return(FALSE)
  }
  if (is.call(node) && length(node) == 2L && identical(node[[1L]], as.symbol("-"))) {
    return(-node[[2L]])
  }
  node
}

# Parse a scalar default string from tools_catalog.json into an R scalar literal (or NULL if non-atomic/NULL)
.parse_catalog_default_literal <- function(default_val, p_type) {
  if (is.null(default_val) || is.null(p_type) || !nzchar(p_type)) return(NULL)
  is_enum <- startsWith(p_type, "\"")
  if (!(p_type %in% c("num", "int", "lgl", "chr") || is_enum)) return(NULL)
  s <- trimws(as.character(default_val)[1L])
  if (!nzchar(s) || identical(s, "NULL") || identical(s, "NA") || startsWith(s, "list(") || startsWith(s, "c(")) {
    return(NULL)
  }
  if (identical(p_type, "lgl")) {
    if (s %in% c("TRUE", "true", "T")) return(TRUE)
    if (s %in% c("FALSE", "false", "F")) return(FALSE)
    return(NULL)
  }
  if (is_enum || identical(p_type, "chr")) {
    if (nchar(s) >= 2L && ((startsWith(s, "\"") && endsWith(s, "\"")) || (startsWith(s, "'") && endsWith(s, "'")))) {
      return(substr(s, 2L, nchar(s) - 1L))
    }
    return(NULL)
  }
  s_num <- sub("L$", "", s)
  v <- suppressWarnings(as.numeric(s_num))
  if (length(v) != 1L || !is.finite(v)) return(NULL)
  if (identical(p_type, "int")) as.integer(round(v)) else v
}

.check_param_value_constraint <- function(val, p_info, kind = NULL) {
  if (is.null(p_info) || !is.list(p_info)) return(list(valid = TRUE, msg = "", hint = ""))
  # Enum check for character literals
  if (is.character(val) && !is.null(p_info$type) && startsWith(p_info$type, "\"")) {
    raw_ch <- strsplit(p_info$type, "|", fixed = TRUE)[[1L]]
    raw_ch <- gsub('^\\s*"|"\\s*$', "", raw_ch)
    raw_ch <- raw_ch[nzchar(raw_ch) & raw_ch != "..."]
    if (length(raw_ch) > 0L && !(val %in% raw_ch)) {
      return(list(
        valid = FALSE,
        msg = paste0("must be one of: ", paste(sprintf('"%s"', raw_ch), collapse = ", ")),
        hint = ""
      ))
    }
    return(list(valid = TRUE, msg = "", hint = ""))
  }
  if (!(is.numeric(val) || identical(kind, "num") || identical(kind, "int"))) {
    return(list(valid = TRUE, msg = "", hint = ""))
  }
  v <- suppressWarnings(as.numeric(val))
  has_min <- !is.null(p_info$min) && is.finite(as.numeric(p_info$min))
  has_max <- !is.null(p_info$max) && is.finite(as.numeric(p_info$max))
  smin <- has_min && isTRUE(p_info$strict_min)
  smax <- has_max && isTRUE(p_info$strict_max)
  emin <- isTRUE(p_info$excl_min)
  emax <- isTRUE(p_info$excl_max)
  fmt <- function(x) trimws(formatC(as.numeric(x), digits = 10, format = "g"))

  hint <- ""
  if (smin && smax) {
    hint <- paste0(if (emin) "(" else "[", fmt(p_info$min), ", ", fmt(p_info$max), if (emax) ")" else "]")
  } else if (smin) {
    hint <- paste0(if (emin) "> " else ">= ", fmt(p_info$min))
  } else if (smax) {
    hint <- paste0(if (emax) "< " else "<= ", fmt(p_info$max))
  }

  if (length(v) != 1L || !is.finite(v)) {
    return(list(valid = FALSE, msg = "must be a finite number", hint = hint))
  }
  if (smin) {
    lo <- as.numeric(p_info$min)
    if ((emin && !(v > lo)) || (!emin && !(v >= lo))) {
      return(list(valid = FALSE, msg = paste0("must be ", if (emin) "> " else ">= ", fmt(lo)), hint = hint))
    }
  }
  if (smax) {
    hi <- as.numeric(p_info$max)
    if ((emax && !(v < hi)) || (!emax && !(v <= hi))) {
      return(list(valid = FALSE, msg = paste0("must be ", if (emax) "< " else "<= ", fmt(hi)), hint = hint))
    }
  }
  list(valid = TRUE, msg = "", hint = hint)
}

# Extract every user-supplied atomic literal (num, int, lgl, enum, chr) with exact AST index path.
# When `include_defaults = TRUE`, also appends unsupplied scalar/enum defaults from tools_catalog.json
# tagged with `is_default = TRUE`, `call_path`, and `arg_name` so `fia_inspect()` can expose & edit them.
.extract_tunable_params <- function(expr, step_id = "", include_defaults = FALSE) {
  results <- list()
  counter <- 0L

  add_param <- function(label, val, path, p_info = NULL, fn_name = NULL,
                        is_default = FALSE, call_path = integer(0), arg_name = "") {
    p_type <- if (!is.null(p_info)) p_info$type else NULL
    # Skip file paths in character literals
    if (is.character(val) && (grepl("[/\\\\]", val) || grepl("\\.(png|tif|tiff|jpg|jpeg|json|csv)$", val, ignore.case = TRUE))) {
      return()
    }
    choices <- NULL
    kind <- if (is.logical(val)) {
      "lgl"
    } else if (is.character(val)) {
      if (!is.null(p_type) && startsWith(p_type, "\"")) {
        raw_ch <- strsplit(p_type, "|", fixed = TRUE)[[1L]]
        raw_ch <- gsub('^\\s*"|"\\s*$', "", raw_ch)
        raw_ch <- raw_ch[nzchar(raw_ch) & raw_ch != "..."]
        if (length(raw_ch) > 0L) {
          choices <- unique(c(raw_ch, val))
          "enum"
        } else "chr"
      } else {
        "chr"
      }
    } else if (is.integer(val) || identical(p_type, "int")) {
      val <- as.integer(round(as.numeric(val)))
      "int"
    } else {
      val <- as.numeric(val)
      "num"
    }

    counter <<- counter + 1L
    strict_min <- FALSE
    strict_max <- FALSE
    excl_min <- FALSE
    excl_max <- FALSE
    bound_min <- NULL
    bound_max <- NULL
    if (kind %in% c("num", "int")) {
      fallback <- .compute_slider_bounds(val, kind)
      s_step <- if (!is.null(p_info$step) && is.finite(as.numeric(p_info$step))) as.numeric(p_info$step) else fallback$step
      has_pmin <- !is.null(p_info$min) && is.finite(as.numeric(p_info$min))
      has_pmax <- !is.null(p_info$max) && is.finite(as.numeric(p_info$max))
      strict_min <- has_pmin && isTRUE(p_info$strict_min)
      strict_max <- has_pmax && isTRUE(p_info$strict_max)
      excl_min <- has_pmin && isTRUE(p_info$excl_min)
      excl_max <- has_pmax && isTRUE(p_info$excl_max)
      if (has_pmin) bound_min <- as.numeric(p_info$min)
      if (has_pmax) bound_max <- as.numeric(p_info$max)
      s_min <- if (has_pmin) (if (excl_min) bound_min + s_step else bound_min) else fallback$min
      s_max <- if (has_pmax) (if (excl_max) bound_max - s_step else bound_max) else fallback$max
      if (s_max <= s_min) s_max <- s_min + max(s_step * 10, 1)
      bounds <- list(min = s_min, max = s_max, step = s_step)
    } else {
      bounds <- list(min = NULL, max = NULL, step = NULL)
    }
    chk <- .check_param_value_constraint(val, p_info, kind = kind)
    disp_nm <- if (!is.null(p_info) && !is.null(p_info$label) && nzchar(as.character(p_info$label))) {
      as.character(p_info$label)
    } else {
      label
    }
    results[[length(results) + 1L]] <<- list(
      id = paste0("p", counter),
      step_id = step_id,
      fn_name = fn_name %||% "",
      name = label,
      display_name = disp_nm,
      kind = kind,
      value = val,
      orig_value = val,
      path = as.integer(path),
      is_default = isTRUE(is_default),
      call_path = as.integer(call_path),
      arg_name = as.character(arg_name %||% ""),
      min = bounds$min,
      max = bounds$max,
      step = bounds$step,
      bound_min = bound_min,
      bound_max = bound_max,
      strict_min = isTRUE(strict_min),
      strict_max = isTRUE(strict_max),
      excl_min = isTRUE(excl_min),
      excl_max = isTRUE(excl_max),
      range_hint = chk$hint,
      doc = as.character(if (!is.null(p_info) && !is.null(p_info$doc)) p_info$doc else ""),
      valid = isTRUE(chk$valid),
      validation_msg = chk$msg,
      choices = if (!is.null(choices)) as.list(choices) else list()
    )
  }

  walk <- function(node, path) {
    if (!is.call(node)) return()
    fn_expr <- node[[1L]]
    fn_nm <- if (is.symbol(fn_expr)) as.character(fn_expr) else deparse1(fn_expr)
    fn_bare <- sub("^rfia::", "", fn_nm)

    # Skip c(...) vectors, `$` field-access RHS symbols, and interactive UI steps
    if (fn_bare %in% c("c", ":", "seq", "seq_len", "seq_along", "function", "fia_get_user_roi")) return()
    if (fn_bare == "$") {
      # Walk LHS in case of `tbl[area >= 150]$label_id`
      if (length(node) >= 2L) walk(node[[2L]], c(path, 2L))
      return()
    }
    if (fn_bare %in% c("(", "{", "|>", "&", "&&", "|", "||", "!")) {
      for (i in seq.int(2L, length(node))) walk(node[[i]], c(path, i))
      return()
    }
    if (fn_bare %in% c("[", "[[")) {
      for (i in seq.int(2L, length(node))) walk(node[[i]], c(path, i))
      return()
    }

    # Binary comparison or arithmetic ops (e.g., `area >= 150`, `fia_thresh_otsu_value(blur) * 0.90`)
    if (fn_bare %in% c("*", "/", "+", "-", "^", ">=", "<=", ">", "<", "==", "!=") && length(node) == 3L) {
      lhs <- node[[2L]]; rhs <- node[[3L]]
      lhs_lit <- .is_atomic_literal_node(lhs)
      rhs_lit <- .is_atomic_literal_node(rhs)
      if (rhs_lit && !lhs_lit) {
        lhs_txt <- deparse1(lhs)
        lbl <- if (fn_bare %in% c(">=", "<=", ">", "<", "==", "!=")) {
          paste(lhs_txt, fn_bare)
        } else if (nchar(lhs_txt) <= 14L) {
          paste(lhs_txt, fn_bare)
        } else {
          paste(fn_bare, "factor")
        }
        walk(lhs, c(path, 2L))
        add_param(lbl, .literal_node_value(rhs), c(path, 3L))
        return()
      }
      if (lhs_lit && !rhs_lit) {
        rhs_txt <- deparse1(rhs)
        lbl <- if (nchar(rhs_txt) <= 14L) paste(fn_bare, rhs_txt) else paste("lhs", fn_bare)
        add_param(lbl, .literal_node_value(lhs), c(path, 2L))
        walk(rhs, c(path, 3L))
        return()
      }
      if (!lhs_lit) walk(lhs, c(path, 2L))
      if (!rhs_lit) walk(rhs, c(path, 3L))
      return()
    }

    # Regular function call (resolve catalog param names & types when calling a fia_* tool)
    t_entry <- tryCatch(.fia_tool_entry(fn_bare), error = function(e) NULL)
    cat_params <- if (!is.null(t_entry)) (t_entry$params_detailed %||% list()) else list()
    cat_by_name <- list()
    for (cp in cat_params) cat_by_name[[cp$name]] <- cp

    n_call <- length(node)
    if (n_call < 2L) return()
    arg_nms <- names(node)
    if (is.null(arg_nms)) arg_nms <- rep("", n_call)

    # Track which catalog params are already explicitly named so positional matching skips them
    named_set <- arg_nms[nzchar(arg_nms)]
    pos_pool <- Filter(function(cp) !(cp$name %in% named_set), cat_params)
    pos_cursor <- 0L
    supplied_names <- character(0)

    for (i in seq.int(2L, n_call)) {
      a <- node[[i]]
      anm <- arg_nms[i]
      p_info <- NULL
      if (nzchar(anm)) {
        p_info <- cat_by_name[[anm]]
      } else {
        pos_cursor <- pos_cursor + 1L
        if (pos_cursor <= length(pos_pool)) {
          p_info <- pos_pool[[pos_cursor]]
          anm <- p_info$name
        } else {
          anm <- paste0("arg", i - 1L)
        }
      }
      if (nzchar(anm)) supplied_names <- c(supplied_names, anm)

      if (.is_atomic_literal_node(a)) {
        add_param(anm, .literal_node_value(a), c(path, i), p_info = p_info, fn_name = fn_bare)
      } else if (is.call(a)) {
        walk(a, c(path, i))
      }
    }

    if (isTRUE(include_defaults) && length(cat_params) > 0L) {
      for (cp in cat_params) {
        if (is.null(cp$name) || !nzchar(cp$name) || cp$name %in% supplied_names) next
        if (cp$name %in% c("opts", "...")) next
        def_val <- .parse_catalog_default_literal(cp$default, cp$type)
        if (!is.null(def_val)) {
          add_param(cp$name, def_val, integer(0), p_info = cp, fn_name = fn_bare,
                    is_default = TRUE, call_path = path, arg_name = cp$name)
        }
      }
    }
  }

  walk(expr, integer(0))
  # Place explicitly supplied parameters first, followed by unsupplied catalog defaults
  is_def_vec <- vapply(results, function(x) isTRUE(x$is_default), logical(1))
  c(results[!is_def_vec], results[is_def_vec])
}

# Compile-time validation of literal parameters in a workflow step against C++ @param constraints
.validate_step_params <- function(expr, step_id = "") {
  tps <- tryCatch(.extract_tunable_params(expr, step_id = step_id), error = function(e) list())
  for (tp in tps) {
    if (!isTRUE(tp$valid) && nzchar(tp$validation_msg %||% "")) {
      fn_lbl <- if (nzchar(tp$fn_name %||% "")) paste0(" (", tp$fn_name, ")") else ""
      warning(
        sprintf("[fia_workflow] Step '%s'%s: parameter '%s' = %s %s.",
                step_id, fn_lbl, tp$name, as.character(tp$value), tp$validation_msg),
        call. = FALSE
      )
    }
  }
  invisible(tps)
}

# Apply a list of {step_id, path, value, kind} AST mutations to a fia_workflow cleanly
.apply_workflow_param_updates <- function(wf, updates) {
  wf_raw <- unclass(wf)
  steps <- wf_raw$steps
  id_map <- setNames(seq_along(steps), vapply(steps, function(s) s$id, character(1)))

  for (u in updates) {
    sid <- as.character(u$step_id %||% "")
    idx <- id_map[[sid]]
    if (is.null(idx) || is.na(idx)) next
    st <- steps[[idx]]

    # Find matching tunable param spec by id, path, or default (call_path + arg_name)
    is_def <- isTRUE(u$is_default)
    arg_name <- as.character(u$arg_name %||% "")
    call_path <- as.integer(unlist(u$call_path %||% integer(0)))
    path_vec <- as.integer(unlist(u$path %||% integer(0)))
    kind <- as.character(u$kind %||% "")
    if (!is_def && length(path_vec) == 0L && !is.null(u$param_id)) {
      tp_list <- .extract_tunable_params(st$expr, step_id = sid, include_defaults = TRUE)
      for (tp in tp_list) {
        if (identical(tp$id, u$param_id)) {
          path_vec <- tp$path
          is_def <- isTRUE(tp$is_default)
          call_path <- tp$call_path
          arg_name <- tp$arg_name %||% ""
          if (!nzchar(kind)) kind <- tp$kind
          break
        }
      }
    }
    if (!is_def && length(path_vec) == 0L) next
    if (is_def && !nzchar(arg_name)) next

    new_val <- u$value
    coerced <- if (kind == "int") {
      as.integer(round(as.numeric(new_val)))
    } else if (kind == "num") {
      as.numeric(new_val)
    } else if (kind == "lgl") {
      isTRUE(as.logical(new_val))
    } else {
      as.character(new_val)
    }
    if (length(coerced) != 1L || is.na(coerced)) {
      stop("Invalid value for ", sid, ": ", as.character(new_val))
    }

    new_expr <- st$expr
    if (is_def) {
      if (length(call_path) == 0L) {
        new_expr[[arg_name]] <- coerced
      } else {
        sub_call <- new_expr[[call_path]]
        sub_call[[arg_name]] <- coerced
        new_expr[[call_path]] <- sub_call
      }
    } else {
      new_expr[[path_vec]] <- coerced
    }
    st$expr <- new_expr
    st$expr_text <- paste(deparse(new_expr, width.cutoff = 100L), collapse = " ")
    st$deps <- setdiff(all.vars(new_expr), ".")
    st$scalar_params <- .extract_scalar_params(new_expr)
    steps[[idx]] <- st
  }

  wf_raw$steps <- steps
  structure(wf_raw, class = "fia_workflow")
}

# Format a fia_workflow into clean, copy-pasteable R code
.format_workflow_code <- function(wf) {
  raw <- unclass(wf)
  lines <- sprintf('wf <- fia_workflow("%s")', raw$name %||% "workflow")
  n <- length(raw$steps)
  if (n == 0L) return(lines)
  lines[1L] <- paste0(lines[1L], " +")
  max_id <- max(nchar(vapply(raw$steps, function(s) s$id, character(1))), 4L)
  for (i in seq_len(n)) {
    st <- raw$steps[[i]]
    pad <- paste(rep(" ", max(1L, max_id - nchar(st$id) + 1L)), collapse = "")
    suffix <- if (i < n) " +" else ""
    lines <- c(lines, sprintf('  fia_step("%s",%s%s)%s', st$id, pad, st$expr_text, suffix))
  }
  paste(lines, collapse = "\n")
}

.infer_step_schema <- function(expr) {
  if (is.null(expr)) return(list(return_tag = "unknown", return_fields = list()))
  # Unwrap pipe `lhs |> rhs(...)` to inspect the final call
  if (is.call(expr) && identical(expr[[1L]], as.symbol("|>")) && length(expr) >= 3L) {
    return(.infer_step_schema(expr[[3L]]))
  }
  # Parenthesized expression
  if (is.call(expr) && identical(expr[[1L]], as.symbol("(")) && length(expr) >= 2L) {
    return(.infer_step_schema(expr[[2L]]))
  }
  # Channel extraction like input$g or img$r or input[1]
  if (is.call(expr) && identical(expr[[1L]], as.symbol("$")) && length(expr) == 3L) {
    rhs <- as.character(expr[[3L]])
    if (rhs %in% c("r", "g", "b", "a", "m")) {
      return(list(return_tag = "fia_image(1ch)", return_fields = list()))
    }
    return(list(return_tag = "unknown", return_fields = list()))
  }
  # Named list literal: list(mean = ..., qc = list(pass = TRUE))
  if (is.call(expr) && identical(expr[[1L]], as.symbol("list"))) {
    args <- as.list(expr)[-1L]
    nms <- names(args)
    if (!is.null(nms) && length(args) > 0L && all(nzchar(nms))) {
      fields <- lapply(seq_along(args), function(i) {
        sub_sc <- .infer_step_schema(args[[i]])
        list(name = nms[i], type = sub_sc$return_tag %||% "unknown", doc = "")
      })
      tag <- paste0("list{", paste(vapply(fields, function(f) paste0(f$name, "<", f$type, ">"), character(1)), collapse = ", "), "}")
      return(list(return_tag = tag, return_fields = fields))
    }
    return(list(return_tag = "list", return_fields = list()))
  }
  # Scalar arithmetic / comparisons
  if (is.call(expr)) {
    fn_nm <- deparse1(expr[[1L]])
    # Strip rfia:: prefix if present
    fn_nm <- sub("^rfia::", "", fn_nm)
    if (fn_nm %in% c("+", "-", "*", "/", "^", "mean", "median", "sd", "min", "max", "sum")) {
      return(list(return_tag = "num", return_fields = list()))
    }
    if (fn_nm %in% c("nrow", "ncol", "length")) {
      return(list(return_tag = "int", return_fields = list()))
    }
    entry <- tryCatch(.fia_tool_entry(fn_nm), error = function(e) NULL)
    if (!is.null(entry)) {
      return(list(
        return_tag = entry$return_tag %||% entry$return_type %||% "unknown",
        return_fields = entry$return_fields %||% list()
      ))
    }
  }
  list(return_tag = "unknown", return_fields = list())
}

# Helper: unwrap a left-associative `$` chain `a$b$c` into list(root = symbol, parts = c("b", "c"))
.unwrap_dollar_chain <- function(expr) {
  parts <- character(0)
  cur <- expr
  while (is.call(cur) && identical(cur[[1L]], as.symbol("$")) && length(cur) == 3L) {
    parts <- c(as.character(cur[[3L]]), parts)
    cur <- cur[[2L]]
  }
  if (!is.symbol(cur) || length(parts) == 0L) return(NULL)
  list(root = as.character(cur), parts = parts)
}

.rebuild_dollar_chain <- function(parts) {
  out <- as.symbol(parts[1L])
  if (length(parts) > 1L) {
    for (p in parts[-1L]) {
      out <- call("$", out, as.symbol(p))
    }
  }
  out
}

# Strip optional `wf$`, `wf$.<currency>$`, and `wf$.for$<tool>$<param>$` prefixes so
# any RStudio Tab-completed reference (`wf$prof$signal`, `wf$.vec$prof$signal`,
# `wf$.for$fia_signal_baseline_als$x$prof$signal`, `wf$input$g`) executes identically to bare `prof$signal` / `input$g`!
.strip_wf_prefix <- function(expr, step_ids, eval_env) {
  if (is.call(expr)) {
    chain <- .unwrap_dollar_chain(expr)
    if (!is.null(chain)) {
      root_val <- tryCatch(get(chain$root, envir = eval_env), error = function(e) NULL)
      if (inherits(root_val, "fia_workflow")) {
        parts <- chain$parts
        p1 <- parts[1L]
        buckets <- names(.fia_currency_buckets())
        if (identical(p1, ".for") && length(parts) >= 4L) {
          return(.rebuild_dollar_chain(parts[4L:length(parts)]))
        }
        if (identical(p1, ".next") && length(parts) >= 4L) {
          return(.rebuild_dollar_chain(parts[4L:length(parts)]))
        }
        if ((p1 %in% buckets) && length(parts) >= 2L) {
          return(.rebuild_dollar_chain(parts[2L:length(parts)]))
        }
        if (p1 %in% c("input", step_ids)) {
          return(.rebuild_dollar_chain(parts))
        }
      }
    }
    for (i in seq_along(expr)) {
      expr[[i]] <- .strip_wf_prefix(expr[[i]], step_ids, eval_env)
    }
  }
  expr
}

#' Define a Named Workflow Step (Evaluated Inside the Workflow Namespace)
#'
#' Inside `expr`, refer to the workflow's input as `input` (or named inputs like `img1`, `img2`),
#' any earlier step by its bare name (`green`, `mask`, `fid`), any sub-output via `$` (`fid$corners_img`,
#' `prof$signal`, `als$corrected` -- or `wf$prof$signal`, `wf$.vec$prof$signal`,
#' `wf$.for$fia_signal_baseline_als$x$prof$signal` using RStudio `$` tab-completion!), or the
#' immediately preceding step via `.`.
#'
#' @param id Unique character name for this step (e.g., `"green"`, `"mask"`, `"tbl"`).
#' @param expr Any R expression (calling any `fia_*()` tool or arbitrary R calculation).
#' @export
fia_step <- function(id, expr) {
  if (!is.character(id) || length(id) != 1L || !nzchar(id)) {
    stop("Step `id` must be a non-empty character string")
  }
  q_expr <- substitute(expr)
  schema <- .infer_step_schema(q_expr)
  structure(
    list(
      op = "add",
      id = id,
      expr = q_expr,
      expr_text = paste(deparse(q_expr, width.cutoff = 100L), collapse = " "),
      deps = setdiff(all.vars(q_expr), "."),
      scalar_params = .extract_scalar_params(q_expr),
      return_tag = schema$return_tag,
      return_fields = schema$return_fields
    ),
    class = "fia_workflow_op"
  )
}

#' Replace an Existing Step in a Workflow (Immutable)
#' @export
fia_replace <- function(id, expr) {
  op <- fia_step(id, expr)
  q_expr <- substitute(expr)
  schema <- .infer_step_schema(q_expr)
  op$expr <- q_expr
  op$expr_text <- paste(deparse(q_expr, width.cutoff = 100L), collapse = " ")
  op$deps <- setdiff(all.vars(q_expr), ".")
  op$scalar_params <- .extract_scalar_params(q_expr)
  op$return_tag <- schema$return_tag
  op$return_fields <- schema$return_fields
  op$op <- "replace"
  op
}

#' Insert a New Step Immediately After `after_id` (Immutable)
#' @export
fia_insert_after <- function(after_id, id, expr) {
  op <- fia_step(id, expr)
  q_expr <- substitute(expr)
  schema <- .infer_step_schema(q_expr)
  op$expr <- q_expr
  op$expr_text <- paste(deparse(q_expr, width.cutoff = 100L), collapse = " ")
  op$deps <- setdiff(all.vars(q_expr), ".")
  op$scalar_params <- .extract_scalar_params(q_expr)
  op$return_tag <- schema$return_tag
  op$return_fields <- schema$return_fields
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
  wf <- unclass(e1)
  existing_ids <- vapply(wf$steps, function(s) s$id, character(1))

  if (e2$op == "add") {
    .validate_step_params(e2$expr, e2$id)
    idx <- match(e2$id, existing_ids)
    if (!is.na(idx)) {
      wf$steps[[idx]] <- e2
    } else {
      wf$steps[[length(wf$steps) + 1L]] <- e2
    }
  } else if (e2$op == "replace") {
    .validate_step_params(e2$expr, e2$id)
    idx <- match(e2$id, existing_ids)
    if (is.na(idx)) stop("Cannot replace step '", e2$id, "': not found in workflow")
    wf$steps[[idx]] <- e2
  } else if (e2$op == "insert_after") {
    .validate_step_params(e2$expr, e2$id)
    idx <- match(e2$after_id, existing_ids)
    if (is.na(idx)) stop("Cannot insert after '", e2$after_id, "': not found in workflow")
    wf$steps <- append(wf$steps, list(e2), after = idx)
  } else if (e2$op == "drop") {
    idx <- match(e2$id, existing_ids)
    if (is.na(idx)) stop("Cannot drop step '", e2$id, "': not found in workflow")
    wf$steps <- wf$steps[-idx]
  }
  structure(wf, class = "fia_workflow")
}

#' @export
`$.fia_workflow` <- function(x, name) {
  raw <- unclass(x)
  for (st in raw$steps) {
    if (identical(st$id, name)) {
      return(structure(
        list(
          step = st$id,
          path = character(0),
          type = st$return_tag %||% "unknown",
          fields = st$return_fields %||% list()
        ),
        class = "fia_step_ref"
      ))
    }
  }
  if (identical(name, "input")) {
    return(structure(
      list(
        step = "input",
        path = character(0),
        type = "fia_image",
        fields = list(
          list(name = "r", type = "fia_image(1ch)", doc = "Red channel (color PNG)"),
          list(name = "g", type = "fia_image(1ch)", doc = "Green channel (color PNG)"),
          list(name = "b", type = "fia_image(1ch)", doc = "Blue channel (color PNG)"),
          list(name = "m", type = "fia_image(1ch)", doc = "Mono channel (grayscale image)")
        )
      ),
      class = "fia_step_ref"
    ))
  }
  if (identical(name, ".for")) {
    return(structure(list(wf = x), class = "fia_tool_matcher"))
  }
  if (identical(name, ".next")) {
    return(structure(list(wf = x, target = x), class = "fia_next_matcher"))
  }
  buckets <- .fia_currency_buckets()
  if (name %in% names(buckets)) {
    b <- buckets[[name]]
    outs <- .fia_collect_wf_outputs(x)
    matches <- Filter(function(o) .fia_type_compatible(o$type, b$target), outs)
    return(.fia_build_filtered_steps(matches = matches, label = paste0("wf$", name), target_type = b$target))
  }
  raw[[name]]
}

.is_dot_pattern <- function(pattern) {
  is.character(pattern) && length(pattern) == 1L && grepl("^\\^?\\\\?\\.", pattern)
}

#' @export
.DollarNames.fia_workflow <- function(x, pattern = "") {
  buckets <- .fia_currency_buckets()
  outs <- tryCatch(.fia_collect_wf_outputs(x), error = function(e) list())
  active <- character(0)
  for (bnm in names(buckets)) {
    tgt <- buckets[[bnm]]$target
    if (any(vapply(outs, function(o) .fia_type_compatible(o$type, tgt), logical(1)))) {
      active <- c(active, bnm)
    }
  }
  dot_cands <- c(".for", ".next", active)
  if (.is_dot_pattern(pattern)) {
    return(grep(pattern, dot_cands, value = TRUE))
  }
  step_ids <- vapply(unclass(x)$steps, function(s) s$id, character(1))
  cands <- c(unique(c("input", step_ids)), dot_cands)
  grep(pattern, cands, value = TRUE)
}

#' @export
`$.fia_tool_matcher` <- function(x, name) {
  fia_get_params(name, unclass(x)$wf)
}

#' @export
.DollarNames.fia_tool_matcher <- function(x, pattern = "") {
  cat_obj <- tryCatch(.fia_load_catalog(), error = function(e) NULL)
  if (is.null(cat_obj)) return(character(0))
  tools_list <- cat_obj$all_tools %||% cat_obj$autogen_tools
  nms <- vapply(tools_list, function(t) as.character(t$r_name %||% ""), character(1))
  grep(pattern, nms, value = TRUE)
}

#' @export
print.fia_tool_matcher <- function(x, ...) {
  wf_nm <- unclass(unclass(x)$wf)$name %||% "workflow"
  cat(sprintf("<fia_tool_matcher for '%s'>\n", wf_nm))
  cat("  Tab-complete: wf$.for$<tool>$<param>$<Tab> to see ONLY compatible workflow outputs!\n")
  invisible(x)
}

#' @export
`$.fia_next_matcher` <- function(x, name) {
  u <- unclass(x)
  if (inherits(u$wf, "fia_workflow")) {
    return(fia_get_params(name, u$wf))
  }
  fia_get_params(name)
}

#' @export
.DollarNames.fia_next_matcher <- function(x, pattern = "") {
  u <- unclass(x)
  dt <- tryCatch(fia_get_next(u$target), error = function(e) NULL)
  if (is.null(dt) || nrow(dt) == 0L) return(character(0))
  grep(pattern, dt$r_name, value = TRUE)
}

#' @export
print.fia_next_matcher <- function(x, ...) {
  print(fia_get_next(unclass(x)$target))
  invisible(x)
}

#' @export
`$.fia_step_ref` <- function(x, name) {
  if (identical(name, ".next")) {
    return(structure(list(wf = NULL, target = x), class = "fia_next_matcher"))
  }
  u <- unclass(x)
  fields <- u$fields %||% list()
  fmatch <- NULL
  for (f in fields) {
    if (identical(f$name, name)) { fmatch <- f; break }
  }
  sub_fields <- list()
  if (!is.null(fmatch)) {
    ct <- fmatch$cpp_type %||% ""
    if (nzchar(ct)) {
      cat_obj <- tryCatch(.fia_load_catalog(), error = function(e) NULL)
      schemas <- if (!is.null(cat_obj)) (cat_obj$struct_schemas %||% list()) else list()
      if (ct %in% names(schemas)) {
        sub_fields <- schemas[[ct]]$fields %||% list()
      }
    }
  }
  parent_is_dt <- startsWith(as.character(u$type %||% ""), "dt(")
  resolved_type <- if (!is.null(fmatch)) {
    if (parent_is_dt) .fia_col_to_vec_type(fmatch$type) else fmatch$type
  } else "unknown"
  structure(
    list(
      step = u$step,
      path = c(u$path, name),
      type = resolved_type,
      fields = sub_fields
    ),
    class = "fia_step_ref"
  )
}

#' @export
.DollarNames.fia_step_ref <- function(x, pattern = "") {
  if (.is_dot_pattern(pattern)) {
    return(grep(pattern, ".next", value = TRUE))
  }
  fields <- unclass(x)$fields %||% list()
  nms <- if (length(fields) > 0L) vapply(fields, function(f) as.character(f$name), character(1)) else character(0)
  grep(pattern, c(nms, ".next"), value = TRUE)
}

#' @export
print.fia_step_ref <- function(x, ...) {
  u <- unclass(x)
  full_path <- paste(c(u$step, u$path), collapse = "$")
  cat(sprintf("<fia_step_ref: %s>  =>  <%s>\n", full_path, u$type %||% "unknown"))
  if (length(u$fields) > 0L) {
    for (f in u$fields) {
      fdoc <- if (!is.null(f$doc) && nzchar(f$doc)) paste0("  # ", f$doc) else ""
      cat(sprintf("  $%-16s <%s>%s\n", f$name, f$type %||% "unknown", fdoc))
    }
  }
  invisible(x)
}

#' @export
print.fia_workflow <- function(x, ...) {
  raw <- unclass(x)
  cat(sprintf("<fia_workflow '%s'> (%d steps)\n", raw$name, length(raw$steps)))
  for (i in seq_along(raw$steps)) {
    s <- raw$steps[[i]]
    rt <- s$return_tag %||% ""
    rt_txt <- if (nzchar(rt) && rt != "unknown") paste0("  =>  ", rt) else ""
    cat(sprintf("  %2d. %-12s <- %s%s\n", i, s$id, s$expr_text, rt_txt))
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
                    preview = FALSE,
                    .caller_env = parent.frame()) {
  if (!inherits(wf, "fia_workflow")) stop("Expected a fia_workflow")
  storage <- match.arg(storage)
  format <- match.arg(format)
  if (is.null(save)) save <- if (storage == "disk") "all" else "none"
  if ((storage == "disk" || !identical(save, "none")) && is.null(out_dir)) {
    out_dir <- file.path(tempdir(), paste0("fia_run_", format(Sys.time(), "%Y%m%d_%H%M%S")))
  }

  caller_env <- .caller_env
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

  # Propagate lightweight execution context into ctx so steps like fia_get_user_roi()
  # automatically resolve per-sample persistence paths (<roi_dir>/<sample_id>/<name>.roi.json)!
  sample_id_explicit <- !missing(sample_id) && !is.null(sample_id) && nzchar(as.character(sample_id)[1L])
  effective_sample_id <- as.character(sample_id)[1L]
  if (!sample_id_explicit && length(inputs_stored) >= 1L) {
    first_in <- inputs_stored[[1L]]
    fp <- NULL
    if (inherits(first_in, "fia_file_ref") && !is.null(first_in$path)) {
      fp <- first_in$path
    } else if (inherits(first_in, "fia_image") || inherits(first_in, "fia_mask") || inherits(first_in, "fia_labels")) {
      m <- fia_meta(first_in)
      if (!is.null(m$file_path) && nzchar(m$file_path)) fp <- m$file_path
    }
    if (!is.null(fp) && nzchar(fp)) {
      stem <- gsub("[^A-Za-z0-9._-]+", "_", tools::file_path_sans_ext(basename(fp)))
      if (nzchar(stem)) effective_sample_id <- stem
    }
  }
  wf_raw <- unclass(wf)
  ctx[[".fia_ctx"]] <- list(
    sample_id = effective_sample_id,
    sample_id_explicit = sample_id_explicit,
    out_dir = out_dir,
    wf_name = wf_raw$name %||% "workflow",
    step_id = NULL
  )

  # Determine cache eligibility when prev_run is provided
  prev_steps <- if (!is.null(prev_run)) unclass(attr(prev_run, "workflow"))$steps else NULL
  prev_map <- list()
  if (!is.null(prev_steps)) {
    for (ps in prev_steps) prev_map[[ps$id]] <- ps
  }
  dirty <- character(0)
  forced_from <- FALSE

  wf_steps <- wf_raw$steps
  n_steps <- length(wf_steps)
  outputs <- vector("list", n_steps)
  all_step_ids <- vapply(wf_steps, function(s) s$id, character(1))
  names(outputs) <- all_step_ids
  timings_ms <- numeric(n_steps)
  cached_flags <- logical(n_steps)

  for (i in seq_len(n_steps)) {
    st <- wf_steps[[i]]
    sid <- st$id
    if (!is.null(from) && identical(sid, from)) forced_from <- TRUE

    can_reuse <- FALSE
    if (!is.null(prev_run) && !forced_from && !is.null(prev_map[[sid]]) && (sid %in% names(prev_run))) {
      same_expr <- identical(prev_map[[sid]]$expr_text, st$expr_text)
      uses_dot <- "." %in% all.vars(st$expr)
      prev_step_dirty <- if (i > 1L) wf_steps[[i - 1L]]$id %in% dirty else FALSE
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
      ctx[[".fia_ctx"]]$step_id <- sid
      t0 <- proc.time()[3]
      step_eval_expr <- .strip_wf_prefix(st$expr, all_step_ids, caller_env)
      val <- eval(step_eval_expr, envir = ctx)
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
      if (!(format(obj) %in% retained_ptrs)) rfia_cpp_release_handle(obj)
    } else if (is.list(obj)) {
      for (el in unclass(obj)) release_if_unkept(el)
    }
  }
  for (obj in to_release) release_if_unkept(obj)

  if (!is.null(out_dir) && (storage == "disk" || !identical(save, "none"))) {
    wf_meta <- list(
      name = wf_raw$name,
      steps = lapply(wf_steps, function(s) list(id = s$id, expr = s$expr_text, params = s$scalar_params))
    )
    fia_write_json(wf_meta, file.path(out_dir, "workflow.json"))
  }

  # Preserve user-specified step order when `keep` lists specific step names
  if (is.character(keep) && !identical(keep, "all") && !identical(keep, "results")) {
    keep_present <- intersect(keep, names(final_outputs))
    if (length(keep_present) > 0L) final_outputs <- final_outputs[keep_present]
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

# Predicate: is `el` an unpackable named key-value map (either a C++ struct `fia_result`
# or a plain named JSON-like list, excluding single-unit S3 currencies like fia_image / data.table)?
.is_unpackable_map <- function(el) {
  if (!is.list(el) || length(el) == 0L) return(FALSE)
  nms <- names(el)
  if (is.null(nms) || !all(nzchar(nms)) || anyDuplicated(nms)) return(FALSE)
  if (inherits(el, "fia_result")) return(TRUE)
  !is.object(el)
}

# Package a named list of (col_name, value, was_named, force_package) items into a 1-row data.table
.pack_items_to_dt <- function(items, unpack = c("auto", "all", "none")) {
  unpack <- match.arg(unpack)
  out_cols <- list()

  add_val <- function(prefix, el, do_unpack, depth = 0L) {
    if (do_unpack && depth < 8L && .is_unpackable_map(el)) {
      raw_el <- unclass(el)
      for (sub_nm in names(raw_el)) {
        add_val(paste0(prefix, ".", sub_nm), raw_el[[sub_nm]], TRUE, depth + 1L)
      }
    } else {
      out_cols[[prefix]] <<- el
    }
  }

  for (it in items) {
    do_unpack <- if (identical(unpack, "none") || isTRUE(it$force_package)) {
      FALSE
    } else if (identical(unpack, "all")) {
      TRUE
    } else {
      # "auto": unpack unnamed fia_result / JSON maps; keep explicitly named items packaged as 1 column!
      !isTRUE(it$was_named)
    }
    add_val(it$name, it$value, do_unpack, 0L)
  }

  cols <- lapply(out_cols, function(el) {
    if (is.atomic(el) && length(el) == 1L && !inherits(el, "fia_handle")) {
      el
    } else {
      list(el)
    }
  })
  data.table::as.data.table(cols)
}

.default_col_name_for_expr <- function(expr) {
  if (is.symbol(expr)) return(as.character(expr))
  if (is.call(expr) && identical(expr[[1L]], as.symbol("$")) && length(expr) == 3L) {
    return(paste0(.default_col_name_for_expr(expr[[2L]]), ".", as.character(expr[[3L]])))
  }
  s <- gsub("\\s+", "", deparse1(expr))
  gsub("\\$", ".", s)
}

# Parse NSE `keep` argument (supports `.(g, prof$signal, als)`, `.(g = g, myprof = prof$signal, alsObject = als)`,
# `.(g = "g", myprof = "prof$signal")`, `I(als)`, `wf$prof$signal`, or character vectors `"all"`/`"results"`/`c(...)`)
.parse_keep_spec <- function(keep_expr, step_ids, caller_env) {
  # 1. Default string literals ("all" / "results")
  if (is.character(keep_expr) && length(keep_expr) == 1L) {
    if (keep_expr %in% c("all", "results")) {
      return(list(mode = keep_expr, items = NULL, needed_steps = keep_expr))
    }
    e <- .strip_wf_prefix(str2lang(keep_expr), step_ids, caller_env)
    return(list(
      mode = "custom",
      items = list(list(name = .default_col_name_for_expr(e), expr = e, was_named = FALSE, force_package = FALSE)),
      needed_steps = intersect(all.vars(e), step_ids)
    ))
  }

  # 2. Bare symbol: could be a workflow step name (keep = blur) OR a character variable in caller_env (my_keep <- c("g","als"))
  if (is.symbol(keep_expr)) {
    sym_nm <- as.character(keep_expr)
    if (sym_nm %in% step_ids) {
      return(list(
        mode = "custom",
        items = list(list(name = sym_nm, expr = keep_expr, was_named = FALSE, force_package = FALSE)),
        needed_steps = sym_nm
      ))
    }
    val <- eval(keep_expr, envir = caller_env)
    return(.parse_keep_charvec(val, step_ids, caller_env))
  }

  # 3. Call to `.()`, `list()`, or `c()`
  if (is.call(keep_expr)) {
    hd <- as.character(keep_expr[[1L]])
    if (hd %in% c(".", "list", "c")) {
      args <- as.list(keep_expr)[-1L]
      nms <- names(args)
      # If every element in c(...) is a character literal, treat via charvec path;
      # otherwise support mixed unquoted expressions and quoted strings inside .() / list() / c()!
      items <- vector("list", length(args))
      needed <- character(0)
      for (i in seq_along(args)) {
        raw_arg <- args[[i]]
        was_named <- !is.null(nms) && nzchar(nms[i])
        force_pkg <- FALSE

        # Unwrap I(...) to force single-column packaging even if unnamed
        if (is.call(raw_arg) && identical(raw_arg[[1L]], as.symbol("I")) && length(raw_arg) == 2L) {
          force_pkg <- TRUE
          raw_arg <- raw_arg[[2L]]
        }

        if (is.character(raw_arg) && length(raw_arg) == 1L) {
          expr_i <- .strip_wf_prefix(str2lang(raw_arg), step_ids, caller_env)
        } else {
          expr_i <- .strip_wf_prefix(raw_arg, step_ids, caller_env)
        }

        col_nm <- if (was_named) nms[i] else .default_col_name_for_expr(expr_i)
        items[[i]] <- list(name = col_nm, expr = expr_i, was_named = was_named, force_package = force_pkg)
        needed <- c(needed, intersect(all.vars(expr_i), step_ids))
      }
      return(list(mode = "custom", items = items, needed_steps = unique(needed)))
    }

    # Single unquoted expression like `keep = prof$signal` or `keep = wf$als$corrected`
    stripped <- .strip_wf_prefix(keep_expr, step_ids, caller_env)
    vars_in_wf <- intersect(all.vars(stripped), step_ids)
    if (length(vars_in_wf) > 0L) {
      return(list(
        mode = "custom",
        items = list(list(name = .default_col_name_for_expr(stripped), expr = stripped, was_named = FALSE, force_package = FALSE)),
        needed_steps = unique(vars_in_wf)
      ))
    }

    # Otherwise evaluate expression in caller_env (e.g. a function returning a character vector)
    val <- eval(keep_expr, envir = caller_env)
    return(.parse_keep_charvec(val, step_ids, caller_env))
  }

  stop("Unsupported `keep` specification in fia_run_dt()")
}

.parse_keep_charvec <- function(val, step_ids, caller_env) {
  if (!is.character(val)) stop("`keep` must be \"all\", \"results\", a character vector, or unquoted .(...)")
  if (length(val) == 1L && val %in% c("all", "results")) {
    return(list(mode = val, items = NULL, needed_steps = val))
  }
  nms <- names(val)
  items <- vector("list", length(val))
  needed <- character(0)
  for (i in seq_along(val)) {
    was_named <- !is.null(nms) && nzchar(nms[i])
    expr_i <- .strip_wf_prefix(str2lang(val[i]), step_ids, caller_env)
    col_nm <- if (was_named) nms[i] else .default_col_name_for_expr(expr_i)
    items[[i]] <- list(name = col_nm, expr = expr_i, was_named = was_named, force_package = FALSE)
    needed <- c(needed, intersect(all.vars(expr_i), step_ids))
  }
  list(mode = "custom", items = items, needed_steps = unique(needed))
}

#' Convert a Workflow Run Result into a Single-Row data.table
#'
#' Maps each retained step in a `fia_run_result` to its own column so a workflow
#' drops naturally into `data.table` `by =` and `:=` idioms. Length-1 atomic
#' scalars (`numeric`, `integer`, `character`, `logical`) become plain atomic
#' columns; images (`fia_image`), masks, labels, tables, ROIs, file refs, and
#' lists are wrapped in length-1 list-columns.
#'
#' @param x A `fia_run_result` returned by `fia_run()`.
#' @param keep.rownames Ignored (part of the `as.data.table` generic).
#' @param steps Optional character vector of step names (or `"step$sub"` sub-output
#'   paths, optionally named to rename columns, e.g. `c(filteredImg = "blur", "als$corrected")`).
#' @param unpack Unpacking policy for multi-output `fia_result` structs and plain named
#'   JSON-like maps: `"none"` (default for `as.data.table()`), `"auto"` (unpack unnamed maps,
#'   keep named aliases packaged), or `"all"` (recursively unpack all maps into `step.field` columns).
#' @param flatten Optional logical alias; if `TRUE`, sets `unpack = "all"`.
#' @param ... Unused.
#' @return A 1-row `data.table` with one column per selected output.
#' @export
as.data.table.fia_run_result <- function(x, keep.rownames = FALSE, steps = NULL,
                                         unpack = c("none", "auto", "all"),
                                         flatten = NULL, ...) {
  unpack <- if (isTRUE(flatten)) "all" else match.arg(unpack)
  raw <- unclass(x)
  items <- list()
  if (!is.null(steps)) {
    parts <- strsplit(steps, "$", fixed = TRUE)
    knms <- names(steps)
    for (i in seq_along(steps)) {
      p <- parts[[i]]
      if (!(p[1L] %in% names(raw))) stop("Unknown step in as.data.table(): ", p[1L])
      val <- raw[[p[1L]]]
      if (length(p) > 1L) {
        for (k in p[-1L]) {
          if (is.null(val)) break
          val <- val[[k]]
        }
      }
      was_named <- !is.null(knms) && nzchar(knms[i])
      col_nm <- if (was_named) knms[i] else paste(p, collapse = ".")
      items[[i]] <- list(name = col_nm, value = val, was_named = was_named, force_package = FALSE)
    }
  } else {
    nms <- names(raw)
    for (i in seq_along(nms)) {
      items[[i]] <- list(name = nms[i], value = raw[[nms[i]]], was_named = FALSE, force_package = FALSE)
    }
  }
  .pack_items_to_dt(items, unpack = unpack)
}

#' Run a Workflow Directly Inside `data.table` `j` / `:=` Expressions
#'
#' Purpose-built wrapper around `fia_run()` for idiomatic `data.table` batch
#' analysis with **unquoted workflow step names**:
#' - `exp_dt[, fia_run_dt(wf, img_path, keep = .(g, prof$signal, als)), by = .(sample_id, condition)]`
#' - `exp_dt[, fia_run_dt(wf, img_path, keep = .(g = g, myprof = prof$signal, alsObject = als)), by = ...]`
#' - `exp_dt[, c("thresh", "tbl", "filteredImg") := fia_run_dt(wf, img_path, keep = .(thresh, tbl, blur)), by = ...]`
#'
#' Packages every selected output cleanly into a single-row `data.table`:
#' - Length-1 atomic scalars (`numeric`, `integer`, `character`, `logical`) become
#'   plain atomic columns.
#' - Heavy or structured single-unit currencies (`fia_image`, `fia_mask`, `fia_labels`,
#'   `data.table`, `fia_roi_set`, `fia_file_ref`, vectors) are wrapped in length-1
#'   list-columns automatically (no manual `list(list(...))` double-wrapping needed).
#' - Under `unpack = "auto"` (default), **unnamed** multi-output `fia_result` structs
#'   (like `als` or `prof`) and plain named JSON-like maps automatically expand into
#'   `step.field` columns (`als.baseline`, `als.corrected`), whereas **explicitly named**
#'   items (`alsObject = als`) or `I(als)` stay packaged as a single list-column!
#' - Any unkept C++ handles (including unselected sub-outputs) are freed deterministically.
#'
#' @param wf A `fia_workflow` built with `fia_workflow() + fia_step(...)`.
#' @param ... Arguments passed to `fia_run()` (inputs, `storage`, `out_dir`,
#'   `sample_id`, `format`, `preview`, `prev_run`, etc.).
#' @param keep Unquoted `.(...)` expression list (e.g. `.(g, prof$signal, als)`,
#'   `.(g = g, myprof = prof$signal, alsObject = als)`, `.(g = "g", myprof = "prof$signal")`,
#'   `.(g, wf$prof$signal, n_cells = nrow(tbl))`), `"all"`, `"results"`, or a character vector.
#' @param unpack How to handle multi-output `fia_result` structs and plain named JSON-like maps:
#'   `"auto"` (default: unpack unnamed maps, keep named aliases or `I(...)` packaged),
#'   `"all"` (recursively unpack all maps), or `"none"` (always 1 column per item).
#' @param include_run Logical; if `TRUE` (default), prepends a `run` list-column containing
#'   the `fia_run_result` so the resulting `data.table` can be passed straight to
#'   `fia_inspect()` with the full step indexer and live parameter tuner. Pass
#'   `include_run = FALSE` for in-place `:=` column assignment or minimal RAM retention.
#' @param flatten Optional backwards-compatible alias (`flatten = TRUE` sets `unpack = "all"`).
#' @return A 1-row `data.table` with one column per output.
#' @export
fia_run_dt <- function(wf, ..., keep = "all",
                       unpack = c("auto", "all", "none"),
                       include_run = TRUE,
                       flatten = NULL) {
  if (!inherits(wf, "fia_workflow")) stop("Expected a fia_workflow")
  unpack <- if (isTRUE(flatten)) "all" else match.arg(unpack)
  caller_env <- parent.frame()
  wf_steps <- unclass(wf)$steps
  step_ids <- vapply(wf_steps, function(s) s$id, character(1))

  keep_expr <- substitute(keep)
  spec <- .parse_keep_spec(keep_expr, step_ids, caller_env)

  # Auto-detect `sample_id` from data.table's `by = .(sample_id, ...)` group when not explicitly supplied!
  dot_args <- list(...)
  if (!("sample_id" %in% names(dot_args))) {
    if (exists("sample_id", envir = caller_env, inherits = FALSE)) {
      sid_val <- get("sample_id", envir = caller_env, inherits = FALSE)
      if ((is.character(sid_val) || is.integer(sid_val) || is.numeric(sid_val) || is.factor(sid_val)) &&
          length(sid_val) == 1L && !is.na(sid_val) && nzchar(as.character(sid_val))) {
        dot_args$sample_id <- as.character(sid_val)
      }
    }
  }

  if (identical(spec$mode, "custom")) {
    # If include_run = TRUE, retain all steps in `r` (or disk refs) so fia_inspect() sees the whole workflow;
    # otherwise retain ONLY the minimal steps needed for `keep` to free C++ RAM immediately!
    run_keep <- if (isTRUE(include_run)) "all" else spec$needed_steps
    r <- do.call(fia_run, c(list(wf = wf), dot_args, list(keep = run_keep, .caller_env = caller_env)))

    eval_env <- list2env(unclass(r), parent = caller_env)
    in_list <- attr(r, "inputs")
    if (is.list(in_list)) {
      for (nm in names(in_list)) {
        if (!exists(nm, envir = eval_env, inherits = FALSE)) eval_env[[nm]] <- in_list[[nm]]
      }
    }

    eval_items <- lapply(spec$items, function(it) {
      val <- eval(it$expr, envir = eval_env)
      list(name = it$name, value = val, was_named = it$was_named, force_package = it$force_package)
    })
    dt <- .pack_items_to_dt(eval_items, unpack = unpack)

    if (!isTRUE(include_run)) {
      keep_addrs <- character(0)
      collect_p <- function(obj) {
        if (is.null(obj)) return()
        if (typeof(obj) == "externalptr" && inherits(obj, "fia_handle")) {
          keep_addrs <<- c(keep_addrs, format(obj))
        } else if (is.list(obj)) {
          for (el in unclass(obj)) collect_p(el)
        }
      }
      collect_p(dt)
      release_p <- function(obj) {
        if (is.null(obj)) return()
        if (typeof(obj) == "externalptr" && inherits(obj, "fia_handle")) {
          if (!(format(obj) %in% keep_addrs)) rfia_cpp_release_handle(obj)
        } else if (is.list(obj)) {
          if (inherits(obj, "fia_run_result")) release_p(attr(obj, "inputs"))
          for (el in unclass(obj)) release_p(el)
        }
      }
      release_p(r)
    }
  } else {
    r <- do.call(fia_run, c(list(wf = wf), dot_args, list(keep = spec$mode, .caller_env = caller_env)))
    dt <- as.data.table.fia_run_result(r, unpack = unpack)
  }

  if (isTRUE(include_run)) {
    dt <- cbind(data.table::data.table(run = list(r)), dt)
  }
  dt
}

#' @export
print.fia_run_result <- function(x, ...) {
  wf <- attr(x, "workflow")
  tms <- attr(x, "timings_ms")
  cch <- attr(x, "cached")
  cat(sprintf("<fia_run_result '%s'> sample='%s' | total=%.2f ms\n",
              if (!is.null(wf)) unclass(wf)$name else "workflow", attr(x, "sample_id") %||% "", sum(tms)))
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
