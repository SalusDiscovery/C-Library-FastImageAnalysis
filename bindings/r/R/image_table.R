# Expressive Image Folder Organizer (`fia_image_table()`)
# Turns one or more folders of image files into a filtered, grouped, and sorted
# data.table ready for `fia_run_dt()`, `fia_run_table()`, `fia_get_user_roi()`, and `fia_inspect()`.

.fia_escape_regex <- function(x) {
  gsub("([.\\^$|()*+?{\\[\\]\\\\])", "\\\\\\1", x, perl = TRUE)
}

# Zero-dependency natural sort key: pads embedded integers so "img_2.png" < "img_10.png"
.fia_natural_sort_key <- function(x) {
  if (length(x) == 0L) return(character(0))
  vapply(as.character(x), function(s) {
    if (is.na(s)) return("")
    m <- gregexpr("[0-9]+", s, perl = TRUE)
    nums <- regmatches(s, m)[[1L]]
    if (length(nums) > 0L) {
      padded <- vapply(nums, function(n) {
        if (nchar(n) >= 12L) n else paste0(strrep("0", 12L - nchar(n)), n)
      }, character(1))
      regmatches(s, m) <- list(padded)
    }
    tolower(s)
  }, character(1), USE.NAMES = FALSE)
}

# Non-destructive string cleaner (applied ONLY to internal match strings, never mutating real paths!)
.fia_clean_match_strings <- function(x, replace = NULL, delete = NULL) {
  out <- as.character(x)
  if (!is.null(delete) && length(delete) > 0L) {
    del_vec <- as.character(unlist(delete, use.names = FALSE))
    del_vec <- del_vec[!is.na(del_vec) & nzchar(del_vec)]
    if (length(del_vec) == 1L && !grepl("[A-Za-z0-9]", del_vec)) {
      # Pure punctuation/symbol string like "*&^%" -> delete every individual character
      chars <- unique(strsplit(del_vec, "", fixed = TRUE)[[1L]])
      for (ch in chars) out <- gsub(ch, "", out, fixed = TRUE)
    } else {
      for (tk in del_vec) out <- gsub(tk, "", out, fixed = TRUE)
    }
  }
  if (!is.null(replace) && length(replace) > 0L) {
    rep_nms <- names(replace)
    if (is.null(rep_nms) || any(!nzchar(rep_nms))) {
      stop("`replace` must be a named list or named character vector, e.g., list(' ' = '', Jaz = 'Jazz')")
    }
    for (i in seq_along(replace)) {
      from <- rep_nms[i]
      to <- as.character(replace[[i]])[1L]
      if (is.na(to)) to <- ""
      out <- gsub(from, to, out, fixed = TRUE)
    }
  }
  out
}

.FIA_GRP_VALID_FLAGS <- c(
  "lowercase", "lower", "ci", "i",
  "word", "token", "boundary",
  "filename", "relpath", "path", "folder", "dir",
  "regex", "re",
  "num", "numeric", "int", "integer",
  "factor", "ordered",
  "desc", "rev",
  "drop",
  "number", "ext"
)

# Parse a single `grp` specification (`"<pattern>:<flags>"`, vector, or function)
.fia_parse_grp_rule <- function(rule, default_match_on = "filename") {
  if (is.function(rule)) {
    return(list(
      kind = "function", fn = rule, match_on = default_match_on,
      ignore_case = FALSE, word = FALSE, coerce = "chr",
      as_factor = FALSE, desc = FALSE, drop = FALSE
    ))
  }
  if (is.character(rule) && length(rule) > 1L) {
    branches <- lapply(rule, function(b) list(pat = b, label = b, negated = FALSE))
    return(list(
      kind = "keywords", branches = branches, match_on = default_match_on,
      ignore_case = FALSE, word = FALSE, coerce = "chr",
      as_factor = FALSE, desc = FALSE, drop = FALSE
    ))
  }
  if (!is.character(rule) || length(rule) != 1L || is.na(rule)) {
    stop("Each `grp` entry must be a shorthand string, character vector, or function")
  }

  raw <- rule
  flags <- character(0)

  # Peel trailing `:flag1,flag2` segments (ignoring `:` inside regex parentheses like `(?:...)`)
  strip_flags <- function(s) {
    cur <- s
    found <- character(0)
    repeat {
      # Find last `:` outside parentheses
      chars <- strsplit(cur, "", fixed = TRUE)[[1L]]
      depth <- 0L
      last_colon <- 0L
      for (idx in seq_along(chars)) {
        ch <- chars[idx]
        if (ch == "(") depth <- depth + 1L
        else if (ch == ")" && depth > 0L) depth <- depth - 1L
        else if (ch == ":" && depth == 0L) last_colon <- idx
      }
      if (last_colon == 0L) break
      tail_str <- trimws(substring(cur, last_colon + 1L))
      if (!nzchar(tail_str)) break
      toks <- tolower(trimws(strsplit(tail_str, ",", fixed = TRUE)[[1L]]))
      toks <- toks[nzchar(toks)]
      if (length(toks) > 0L && all(toks %in% .FIA_GRP_VALID_FLAGS)) {
        found <- c(toks, found)
        cur <- substring(cur, 1L, last_colon - 1L)
      } else if (length(toks) > 0L && all(grepl("^[a-z_]+$", toks)) && !grepl("[|!=>]", tail_str)) {
        bad <- setdiff(toks, .FIA_GRP_VALID_FLAGS)
        stop("Unknown grp option flag(s) '", paste(bad, collapse = ", "), "' in rule '", raw,
             "'. Valid flags: lowercase (lower/i), word, path, relpath, folder, regex, num, int, factor, desc, drop, number, ext.")
      } else {
        break
      }
    }
    list(spec = cur, flags = found)
  }

  parsed <- strip_flags(raw)
  spec <- parsed$spec
  flags <- parsed$flags

  ignore_case <- any(flags %in% c("lowercase", "lower", "ci", "i"))
  word <- any(flags %in% c("word", "token", "boundary"))
  force_regex <- any(flags %in% c("regex", "re"))
  as_factor <- any(flags %in% c("factor", "ordered"))
  desc <- any(flags %in% c("desc", "rev"))
  drop <- "drop" %in% flags

  coerce <- "chr"
  if (any(flags %in% c("int", "integer"))) coerce <- "int"
  else if (any(flags %in% c("num", "numeric"))) coerce <- "num"

  match_on <- default_match_on
  if ("path" %in% flags) match_on <- "path"
  else if ("relpath" %in% flags) match_on <- "relpath"
  else if (any(flags %in% c("folder", "dir"))) match_on <- "folder"
  else if ("filename" %in% flags) match_on <- "filename"

  # Built-in zero-regex shortcuts (`":folder"`, `":ext"`, `":number"`)
  if (!nzchar(trimws(spec))) {
    if ("ext" %in% flags) {
      return(list(kind = "builtin_ext", match_on = match_on, ignore_case = ignore_case,
                  word = word, coerce = "chr", as_factor = as_factor, desc = desc, drop = drop))
    }
    if ("number" %in% flags) {
      return(list(kind = "builtin_number", match_on = match_on, ignore_case = ignore_case,
                  word = word, coerce = if (coerce == "int") "int" else "num",
                  as_factor = as_factor, desc = desc, drop = drop))
    }
    if (any(flags %in% c("folder", "dir"))) {
      return(list(kind = "builtin_folder", match_on = "folder", ignore_case = ignore_case,
                  word = word, coerce = coerce, as_factor = as_factor, desc = desc, drop = drop))
    }
    stop("Empty `grp` pattern in rule: '", raw, "'")
  }

  # Auto-detect regex capture when parentheses `(...)` are present (or `:regex` flag)
  has_capture <- grepl("\\(", spec) && grepl("\\)", spec)
  if (force_regex || (has_capture && !grepl("=>", spec, fixed = TRUE) && !startsWith(spec, "!"))) {
    return(list(
      kind = "regex", pattern = spec, match_on = match_on,
      ignore_case = ignore_case, word = word, coerce = coerce,
      as_factor = as_factor, desc = desc, drop = drop
    ))
  }

  # Keyword alternation (`hand|auto|pump`, `standard|!standard`, `ctrl=>control|!ctrl=>sample`)
  raw_branches <- strsplit(spec, "|", fixed = TRUE)[[1L]]
  branches <- lapply(raw_branches, function(b) {
    if (grepl("=>", b, fixed = TRUE)) {
      pos <- regexpr("=>", b, fixed = TRUE)[1L]
      pat <- substring(b, 1L, pos - 1L)
      lbl <- substring(b, pos + 2L)
    } else {
      pat <- b
      lbl <- b
    }
    neg <- startsWith(pat, "!")
    if (neg) pat <- substring(pat, 2L)
    list(pat = pat, label = lbl, negated = neg)
  })

  list(
    kind = "keywords", branches = branches, match_on = match_on,
    ignore_case = ignore_case, word = word, coerce = coerce,
    as_factor = as_factor, desc = desc, drop = drop
  )
}

.fia_match_keyword_vec <- function(target, pat, ignore_case = FALSE, word = FALSE) {
  if (!nzchar(pat)) return(rep(FALSE, length(target)))
  if (isTRUE(word)) {
    rx <- paste0("(?:^|[^A-Za-z0-9])", .fia_escape_regex(pat), "(?=$|[^A-Za-z0-9])")
    return(grepl(rx, target, perl = TRUE, ignore.case = ignore_case))
  }
  if (isTRUE(ignore_case)) {
    return(grepl(tolower(pat), tolower(target), fixed = TRUE))
  }
  grepl(pat, target, fixed = TRUE)
}

.fia_eval_grp_rule <- function(rule_obj, fname_clean, rel_clean, path_clean, folder_clean, ext_vec, unmatched = NA_character_) {
  n <- length(fname_clean)
  target <- switch(rule_obj$match_on,
    folder   = folder_clean,
    relpath  = rel_clean,
    path     = path_clean,
    fname_clean
  )

  vals <- rep(unmatched, n)
  rank_key <- NULL

  if (rule_obj$kind == "function") {
    vals <- rule_obj$fn(target)
    if (length(vals) != n) stop("Custom `grp` function must return a vector of length ", n)
  } else if (rule_obj$kind == "builtin_ext") {
    vals <- tolower(ext_vec)
  } else if (rule_obj$kind == "builtin_folder") {
    vals <- folder_clean
  } else if (rule_obj$kind == "builtin_number") {
    vals <- vapply(target, function(s) {
      m <- gregexpr("[0-9]+(?:\\.[0-9]+)?", s, perl = TRUE)
      hits <- regmatches(s, m)[[1L]]
      if (length(hits) == 0L) NA_character_ else hits[length(hits)]
    }, character(1), USE.NAMES = FALSE)
  } else if (rule_obj$kind == "regex") {
    m <- regexec(rule_obj$pattern, target, perl = TRUE, ignore.case = rule_obj$ignore_case)
    rm <- regmatches(target, m)
    vals <- vapply(rm, function(hit) {
      if (length(hit) == 0L) return(as.character(unmatched))
      if (length(hit) >= 2L) hit[2L] else hit[1L]
    }, character(1), USE.NAMES = FALSE)
  } else if (rule_obj$kind == "keywords") {
    B <- length(rule_obj$branches)
    rank_key <- rep(as.integer(B + 1L), n)
    matched <- rep(FALSE, n)
    for (bi in seq_len(B)) {
      br <- rule_obj$branches[[bi]]
      hit <- .fia_match_keyword_vec(target, br$pat, ignore_case = rule_obj$ignore_case, word = rule_obj$word)
      if (isTRUE(br$negated)) hit <- !hit
      take <- hit & !matched
      if (any(take)) {
        vals[take] <- br$label
        rank_key[take] <- bi
        matched[take] <- TRUE
      }
    }
  }

  # Optional type coercion (`:num`, `:int`, `:factor`)
  if (identical(rule_obj$coerce, "num")) {
    vals <- suppressWarnings(as.numeric(vals))
    rank_key <- NULL
  } else if (identical(rule_obj$coerce, "int")) {
    vals <- suppressWarnings(as.integer(vals))
    rank_key <- NULL
  } else if (isTRUE(rule_obj$as_factor) && rule_obj$kind == "keywords") {
    lvls <- unique(vapply(rule_obj$branches, function(b) b$label, character(1)))
    vals <- factor(vals, levels = lvls, ordered = TRUE)
  }

  list(values = vals, rank_key = rank_key, desc = isTRUE(rule_obj$desc), drop = isTRUE(rule_obj$drop))
}

# Evaluate a quick `include` / `exclude` shorthand filter (supports `|`, `!`, `:lowercase`, `:word`, `:regex`)
.fia_eval_filter_expr <- function(expr, fname_clean, rel_clean, path_clean, folder_clean, default_match_on = "filename") {
  rule <- .fia_parse_grp_rule(expr, default_match_on = default_match_on)
  target <- switch(rule$match_on,
    folder   = folder_clean,
    relpath  = rel_clean,
    path     = path_clean,
    fname_clean
  )
  if (rule$kind == "function") return(as.logical(rule$fn(target)))
  if (rule$kind == "regex") return(grepl(rule$pattern, target, perl = TRUE, ignore.case = rule$ignore_case))
  if (rule$kind == "keywords") {
    out <- rep(FALSE, length(target))
    for (br in rule$branches) {
      hit <- .fia_match_keyword_vec(target, br$pat, ignore_case = rule$ignore_case, word = rule$word)
      if (isTRUE(br$negated)) hit <- !hit
      out <- out | hit
    }
    return(out)
  }
  rep(TRUE, length(target))
}

.fia_make_unique_sample_ids <- function(filenames, relpaths) {
  stems <- tools::file_path_sans_ext(filenames)
  if (!anyDuplicated(stems)) return(stems)
  rel_stems <- gsub("[/\\\\]+", "_", tools::file_path_sans_ext(relpaths))
  rel_stems <- gsub("^_+|_+$", "", rel_stems)
  if (!anyDuplicated(rel_stems)) return(rel_stems)
  make.unique(rel_stems, sep = "_")
}

.fia_format_image_table_call <- function(dir = ".",
                                         grp = list(),
                                         filters = c("png", "tif", "tiff"),
                                         include = NULL,
                                         exclude = NULL,
                                         replace = NULL,
                                         delete = NULL,
                                         recursive = TRUE,
                                         match_on = "filename",
                                         drop_unmatched = FALSE,
                                         natural_sort = TRUE,
                                         sort = TRUE,
                                         sample_id = TRUE) {
  qstr <- function(s) encodeString(as.character(s), quote = '"')
  qvec <- function(v) {
    if (length(v) == 1L) qstr(v) else paste0("c(", paste(vapply(v, qstr, character(1)), collapse = ", "), ")")
  }
  args <- c(paste0("dir = ", qvec(dir)))
  if (length(grp) > 0L) {
    g_parts <- vapply(names(grp), function(k) {
      v <- grp[[k]]
      if (is.function(v)) paste0(k, " = ", paste(deparse(v), collapse = " "))
      else paste0(k, " = ", qvec(v))
    }, character(1))
    args <- c(args, paste0("grp = list(", paste(g_parts, collapse = ", "), ")"))
  }
  if (!is.null(filters)) {
    if (!identical(tolower(filters), c("png", "tif", "tiff"))) {
      args <- c(args, paste0("filters = ", qvec(filters)))
    }
  } else {
    args <- c(args, "filters = NULL")
  }
  if (!is.null(include) && nzchar(paste(include, collapse = ""))) args <- c(args, paste0("include = ", qvec(include)))
  if (!is.null(exclude) && nzchar(paste(exclude, collapse = ""))) args <- c(args, paste0("exclude = ", qvec(exclude)))
  if (!is.null(replace) && length(replace) > 0L) {
    r_parts <- vapply(names(replace), function(k) paste0(qstr(k), " = ", qstr(replace[[k]])), character(1))
    args <- c(args, paste0("replace = list(", paste(r_parts, collapse = ", "), ")"))
  }
  if (!is.null(delete) && length(delete) > 0L && nzchar(paste(delete, collapse = ""))) {
    args <- c(args, paste0("delete = ", qvec(delete)))
  }
  if (!isTRUE(recursive)) args <- c(args, "recursive = FALSE")
  if (!identical(match_on, "filename")) args <- c(args, paste0("match_on = ", qstr(match_on)))
  if (isTRUE(drop_unmatched)) args <- c(args, "drop_unmatched = TRUE")
  if (!isTRUE(natural_sort)) args <- c(args, "natural_sort = FALSE")
  if (!isTRUE(sort)) args <- c(args, "sort = FALSE")
  if (!isTRUE(sample_id)) args <- c(args, "sample_id = FALSE")
  paste0("fia_image_table(", paste(args, collapse = ", "), ")")
}

#' Organize Image Files in a Folder into a Grouped, Sorted `data.table`
#'
#' Scans one or more folders (or a vector of file paths), filters by file extension
#' and optional `include` / `exclude` patterns, extracts structured grouping columns
#' from filenames using an expressive shorthand syntax, and sorts rows in the exact
#' order of `grp` (with natural numeric sorting on `folder` and `filename` as
#' tie-breakers). Ready to pass directly into `fia_run_dt()`, `fia_run_table()`,
#' `fia_get_user_roi()`, and `fia_inspect()`!
#'
#' @section Grouping Shorthand (`grp`):
#' Each named entry `col = spec` in `grp` supports:
#' \itemize{
#'   \item \strong{Keyword alternation (`|`):} `method = "hand|auto|pump"` (first match wins;
#'     sorts in your exact `|` order rather than alphabetically!).
#'   \item \strong{Negation (`!`):} `type = "standard|!standard:lowercase"` (matches `"standard"`
#'     if present, else `"!standard"`).
#'   \item \strong{Custom relabel (`=>`):} `type = "standard|!standard=>sample:lowercase"` or
#'     `arm = "ctrl=>control|tx=>treated:i"`.
#'   \item \strong{Regex capture (`(...)`):} `conc = "(\\\\d+\\\\.?\\\\d*)ng:num"` or
#'     `rep = "rep(\\\\d+):int"` (auto-extracts capture group 1 and coerces numerically).
#'   \item \strong{Built-in shortcuts:} `batch = ":folder"`, `idx = ":number"`, `ext = ":ext"`.
#'   \item \strong{Flags after `:` (stackable with `,` or `:`):} `:lowercase` (`:lower`/`:i`),
#'     `:word` (whole token bounded by `_`, `-`, `.`, space, `/`), `:path`, `:relpath`,
#'     `:folder`, `:regex`, `:num`, `:int`, `:factor`, `:desc`, `:drop`.
#'   \item \strong{Escape hatch:} pass an R `function(x)` or a character vector `c("hand", "auto")`.
#' }
#'
#' @param dir Single folder path, character vector of folders, or character vector of file paths.
#' @param grp Named list of grouping specifications (list order defines the primary row sort order!).
#' @param filters Case-insensitive extension whitelist (e.g., `c("png", "tif")`; default
#'   `c("png", "tif", "tiff")`). Pass `NULL` to allow all files.
#' @param include Optional shorthand include filter (e.g., `"day1|day2:lowercase"`).
#' @param exclude Optional shorthand exclude filter (e.g., `"_preview|blank:lowercase"`).
#' @param replace Optional named list/vector of literal replacements applied to the match string
#'   only (never mutating `filename` or `path`), e.g., `list(" " = "", Jaz = "Jazz")`.
#' @param delete Optional characters or tokens removed from the match string before matching.
#'   A pure-punctuation string like `"*&^%"` deletes every character individually; alphanumeric
#'   strings or vectors remove each literal token.
#' @param recursive Logical; scan subdirectories recursively (default `TRUE`).
#' @param match_on Default target string for matching: `"filename"` (default), `"relpath"`, or `"path"`.
#' @param unmatched Fill value for rows not matching a `grp` rule (default `NA_character_`).
#' @param drop_unmatched Logical; if `TRUE`, drops rows where any `grp` column is unmatched (`NA`).
#' @param natural_sort Logical; if `TRUE` (default), sorts `folder`/`filename` naturally (`img_2` < `img_10`).
#' @param sort Logical; if `TRUE` (default), sorts rows by `names(grp)` in list order, then `folder`, `filename`.
#' @param sample_id Logical; if `TRUE` (default), includes a unique `sample_id` column (auto-detected
#'   by `fia_run_dt()` and `fia_get_user_roi()`).
#' @return A `data.table` with columns `folder`, `filename`, `<grp columns...>`, (`sample_id`), and `path`.
#' @export
fia_image_table <- function(dir = ".",
                            grp = list(),
                            filters = c("png", "tif", "tiff"),
                            include = NULL,
                            exclude = NULL,
                            replace = NULL,
                            delete = NULL,
                            recursive = TRUE,
                            match_on = c("filename", "relpath", "path"),
                            unmatched = NA_character_,
                            drop_unmatched = FALSE,
                            natural_sort = TRUE,
                            sort = TRUE,
                            sample_id = TRUE) {
  match_on <- match.arg(match_on)
  if (!is.list(grp)) stop("`grp` must be a named list, e.g., list(method = 'hand|auto|pump')")
  if (length(grp) > 0L && (is.null(names(grp)) || any(!nzchar(names(grp))))) {
    stop("Every element of `grp` must be named (these names become the output columns)")
  }

  # 1. Collect candidate files (supports 1+ directories OR explicit file path vectors)
  paths <- character(0)
  roots <- character(0)
  dir_vec <- as.character(dir)
  for (d in dir_vec) {
    if (is.na(d) || !nzchar(d)) next
    if (dir.exists(d)) {
      d_norm <- normalizePath(d, winslash = "/", mustWork = FALSE)
      found <- list.files(d_norm, full.names = TRUE, recursive = isTRUE(recursive), include.dirs = FALSE)
      if (length(found) > 0L) {
        found <- found[!dir.exists(found)]
        paths <- c(paths, found)
        roots <- c(roots, rep(d_norm, length(found)))
      }
    } else if (file.exists(d)) {
      p_norm <- normalizePath(d, winslash = "/", mustWork = FALSE)
      paths <- c(paths, p_norm)
      roots <- c(roots, dirname(p_norm))
    } else {
      warning("fia_image_table(): path does not exist: ", d, call. = FALSE)
    }
  }

  # Deduplicate & skip macOS / hidden dotfiles (`.DS_Store`, `._*`)
  if (length(paths) > 0L) {
    keep_u <- !duplicated(paths)
    paths <- paths[keep_u]
    roots <- roots[keep_u]
    bns <- basename(paths)
    not_hidden <- !startsWith(bns, ".")
    paths <- paths[not_hidden]
    roots <- roots[not_hidden]
  }

  # Extension filter (`filters`)
  if (length(paths) > 0L && !is.null(filters) && length(filters) > 0L) {
    exts_allow <- tolower(sub("^\\.", "", trimws(as.character(filters))))
    exts_allow <- exts_allow[nzchar(exts_allow)]
    if (length(exts_allow) > 0L) {
      f_exts <- tolower(tools::file_ext(paths))
      keep_ext <- f_exts %in% exts_allow
      paths <- paths[keep_ext]
      roots <- roots[keep_ext]
    }
  }

  make_empty <- function() {
    cols <- list(folder = character(0), filename = character(0))
    for (gn in names(grp)) cols[[gn]] <- character(0)
    if (isTRUE(sample_id)) cols$sample_id <- character(0)
    cols$path <- character(0)
    data.table::as.data.table(cols)
  }
  if (length(paths) == 0L) return(make_empty())

  filenames <- basename(paths)
  folders <- basename(dirname(paths))
  relpaths <- vapply(seq_along(paths), function(i) {
    pref <- paste0(sub("/+$", "", roots[i]), "/")
    if (startsWith(paths[i], pref)) substring(paths[i], nchar(pref) + 1L) else filenames[i]
  }, character(1), USE.NAMES = FALSE)
  exts <- tolower(tools::file_ext(filenames))

  # 2. Build non-destructive cleaned strings for matching
  fname_clean <- .fia_clean_match_strings(filenames, replace = replace, delete = delete)
  rel_clean <- .fia_clean_match_strings(relpaths, replace = replace, delete = delete)
  path_clean <- .fia_clean_match_strings(paths, replace = replace, delete = delete)
  folder_clean <- .fia_clean_match_strings(folders, replace = replace, delete = delete)

  # 3. Apply optional `include` & `exclude` shorthand filters
  keep_mask <- rep(TRUE, length(paths))
  if (!is.null(include) && length(include) > 0L) {
    for (inc in as.character(include)) {
      if (!is.na(inc) && nzchar(inc)) {
        keep_mask <- keep_mask & .fia_eval_filter_expr(inc, fname_clean, rel_clean, path_clean, folder_clean, match_on)
      }
    }
  }
  if (!is.null(exclude) && length(exclude) > 0L) {
    for (exc in as.character(exclude)) {
      if (!is.na(exc) && nzchar(exc)) {
        keep_mask <- keep_mask & !.fia_eval_filter_expr(exc, fname_clean, rel_clean, path_clean, folder_clean, match_on)
      }
    }
  }
  if (!any(keep_mask)) return(make_empty())

  paths <- paths[keep_mask]
  filenames <- filenames[keep_mask]
  folders <- folders[keep_mask]
  relpaths <- relpaths[keep_mask]
  exts <- exts[keep_mask]
  fname_clean <- fname_clean[keep_mask]
  rel_clean <- rel_clean[keep_mask]
  path_clean <- path_clean[keep_mask]
  folder_clean <- folder_clean[keep_mask]

  # 4. Evaluate each `grp` column in exact list order
  grp_vals <- list()
  grp_meta <- list()
  for (gn in names(grp)) {
    rule_obj <- .fia_parse_grp_rule(grp[[gn]], default_match_on = match_on)
    ev <- .fia_eval_grp_rule(rule_obj, fname_clean, rel_clean, path_clean, folder_clean, exts, unmatched = unmatched)
    grp_vals[[gn]] <- ev$values
    grp_meta[[gn]] <- ev
  }

  # 5. Optional dropping of unmatched rows (global `drop_unmatched` or per-column `:drop`)
  drop_mask <- rep(FALSE, length(paths))
  for (gn in names(grp)) {
    if (isTRUE(drop_unmatched) || isTRUE(grp_meta[[gn]]$drop)) {
      v <- grp_vals[[gn]]
      is_unm <- if (is.na(unmatched)) is.na(v) else (is.na(v) | as.character(v) == as.character(unmatched))
      drop_mask <- drop_mask | is_unm
    }
  }
  if (any(drop_mask)) {
    kp <- !drop_mask
    if (!any(kp)) return(make_empty())
    paths <- paths[kp]; filenames <- filenames[kp]; folders <- folders[kp]; relpaths <- relpaths[kp]
    for (gn in names(grp)) {
      grp_vals[[gn]] <- grp_vals[[gn]][kp]
      if (!is.null(grp_meta[[gn]]$rank_key)) grp_meta[[gn]]$rank_key <- grp_meta[[gn]]$rank_key[kp]
    }
  }

  # 6. Assemble data.table in clean column order: folder, filename, <grp cols>, (sample_id), path
  cols <- list(folder = folders, filename = filenames)
  for (gn in names(grp)) cols[[gn]] <- grp_vals[[gn]]
  if (isTRUE(sample_id)) cols$sample_id <- .fia_make_unique_sample_ids(filenames, relpaths)
  cols$path <- paths
  dt <- data.table::as.data.table(cols)

  # 7. Sort rows in exact `grp` list order, breaking ties by `folder` then `filename` (natural sort!)
  if (isTRUE(sort) && nrow(dt) > 1L) {
    order_keys <- list()
    for (gn in names(grp)) {
      gm <- grp_meta[[gn]]
      v <- dt[[gn]]
      if (!is.null(gm$rank_key)) {
        k <- gm$rank_key
        if (isTRUE(gm$desc)) {
          # Keep unmatched (max rank) at the bottom even when descending!
          max_r <- max(k, na.rm = TRUE)
          is_na_r <- is.na(v)
          k <- ifelse(is_na_r, max_r + 1L, -k)
        }
        order_keys[[length(order_keys) + 1L]] <- k
      } else if (is.numeric(v) || is.integer(v)) {
        order_keys[[length(order_keys) + 1L]] <- if (isTRUE(gm$desc)) -v else v
      } else if (is.factor(v)) {
        iv <- as.integer(v)
        order_keys[[length(order_keys) + 1L]] <- if (isTRUE(gm$desc)) -iv else iv
      } else {
        sk <- if (isTRUE(natural_sort)) .fia_natural_sort_key(v) else as.character(v)
        if (isTRUE(gm$desc)) {
          order_keys[[length(order_keys) + 1L]] <- -xtfrm(sk)
        } else {
          order_keys[[length(order_keys) + 1L]] <- sk
        }
      }
    }
    if (isTRUE(natural_sort)) {
      order_keys[[length(order_keys) + 1L]] <- .fia_natural_sort_key(dt$folder)
      order_keys[[length(order_keys) + 1L]] <- .fia_natural_sort_key(dt$filename)
    } else {
      order_keys[[length(order_keys) + 1L]] <- dt$folder
      order_keys[[length(order_keys) + 1L]] <- dt$filename
    }
    ord <- do.call(order, c(order_keys, list(na.last = TRUE)))
    dt <- dt[ord]
  }

  dt[]
}
