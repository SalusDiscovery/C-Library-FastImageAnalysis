#!/usr/bin/env python3
"""
Zero-dependency build-time auto-wrapper generator for rfia.
Scans C-Library-FastImageAnalysis/tools/include/fia/tools/*.hpp and generates:
  - src/generated_convert.hpp   (enum, config struct, result struct & data.table converters)
  - src/wrap_autogen.cpp        (// [[Rcpp::export]] wrappers for all standard fia::tools functions)
  - inst/tools_catalog.json     (catalog used by rfia::fia_list_tools())
  - inst/build_stamp.txt        (source root & newest C++ timestamp for staleness detection)
"""

import json
import os
import re
import sys
from pathlib import Path

PKG_DIR = Path(__file__).resolve().parent.parent
FIA_ROOT = PKG_DIR.parent.parent
TOOLS_INC = FIA_ROOT / "tools" / "include" / "fia" / "tools"
TOOLS_SRC = FIA_ROOT / "tools" / "src"
OUT_CONVERT = PKG_DIR / "src" / "generated_convert.hpp"
OUT_AUTOGEN = PKG_DIR / "src" / "wrap_autogen.cpp"
OUT_PARAM_CHECKS = TOOLS_INC / "param_checks_autogen.hpp"
OUT_INST = PKG_DIR / "inst"
OUT_MAN = PKG_DIR / "man"

SKIP_HEADERS = {"types.hpp", "result.hpp", "computer.hpp", "fft.hpp", "param_checks_autogen.hpp"}

# Types already handled natively in fia_handles.hpp / fia_convert.hpp
HANDLED_OPAQUE = {
    "ImageU8": "fia_image",
    "ImageF32": "fia_image",
    "MaskU8": "fia_mask",
    "LabelImageI32": "fia_labels",
    "GradientField2D": "fia_grad_field",
    "IntegralImage": "fia_integral_image",
    "Homography3x3": "fia_homography",
    "SmartFiducialModel": "fia_fiducial_model",
}

HANDLED_PRIMITIVES = {"Point2f", "Rect", "Pose2D", "Roi"}
SKIP_STRUCTS = {"MonotonePchip1D", "RootPolyCCM", "VisualScoreCard"}

# Functions handled with richer custom dispatch/wrappers in wrap_custom.cpp + R/mask_ops.R + R/math_ops.R + R/snap_tools.R
CUSTOM_HANDLED_FUNCS = {
    "downsampleToMaxDim",
    "transformOverlayPatchToImage",
    "adjustIntensity",
    "snapBlobFromSeed",
    "snapBlobFromCircle",
    "snapBlobFromContour",
    "snapBlobFromBox",
    "snapCircle",
    "snapSingleEdge",
    "snapCorridorEdges",
    "snapFourSideEdges",
    "snapQuadEdges",
    "snapParallelogramEdges",
    "snapRectangleEdges",
    "evaluateClosedBSpline",
    "fitSmartFiducialColorModel",
    "snapEvalCatmullRom1D",
    "scanCyclicLocalRadonRidge",
    "buildStationNewtonTerms",
    "measureRegions",
    "measureMaskRegion",
    "measureWholeImage",
    "computeRegionMean",
    "computeRegionSum",
    "computeRegionMedian",
    "measureFocus",
    "roiToMask",
    "roisToLabels",
    # Unified polymorphic fia_mask_* family (R/mask_ops.R + wrap_custom.cpp)
    "erodeMask",
    "dilateMask",
    "morphOpenMask",
    "morphCloseMask",
    "morphGradientMask",
    "topHatMask",
    "blackHatMask",
    "fillHolesMask",
    "clearBorderMask",
    "removeSmallObjectsMask",
    "removeSmallHolesMask",
    "maskAnd",
    "maskOr",
    "maskXor",
    "maskSubtract",
    "maskNot",
    "distanceTransformMask",
    "distanceTransformLabels",
    "watershedDistanceLabels",
    "watershedSeededLabels",
    "labelConnectedComponents",
    "filterLabels",
    "relabelSequential",
    "dilateLabels",
    "dilateLabelsShape",
    "erodeLabels",
    "morphOpenLabels",
    "morphCloseLabels",
    "morphGradientLabels",
    "topHatLabels",
    "blackHatLabels",
    "fillHolesLabels",
    "removeSmallHolesLabels",
    "clearBorderLabels",
    "removeSmallObjectsLabels",
    "labelsAndMask",
    "labelsSubtractMask",
    "labelsOrLabels",
    "labelsXorLabels",
    "labelsToMask",
    "labelsToRois",
    "extractMaskedPixels",
    "extractMaskPixels",
    # Unified polymorphic fia_math_* family (R/math_ops.R + wrap_custom.cpp)
    "mathAddScalar",
    "mathAddImage",
    "mathSubtractScalar",
    "mathSubtractImage",
    "mathMultiplyScalar",
    "mathMultiplyImage",
    "mathDivideScalar",
    "mathDivideImage",
    "mathMinScalar",
    "mathMinImage",
    "mathMaxScalar",
    "mathMaxImage",
    "mathAverageScalar",
    "mathAverageImage",
    "mathDifferenceScalar",
    "mathDifferenceImage",
    "mathClamp",
    "mathAbs",
    "mathGamma",
    "mathExp",
    "mathLog",
    "mathSquare",
    "mathSqrt",
    "mathReciprocal",
    "mathPow",
    "mathSetScalar",
    "mathSetImage",
    "mathAdjust",
    "computeRegionQuantileMeans",
    "weightedMeanFilter",
    "computeTiePhase",
    # Radon & radial-divider alignment (radon.hpp -> R/radon_symmetry.R + wrap_custom.cpp)
    "radonTransform",
    "radonEdgeTransform",
    "radonMatchedFilter",
    "alignRadialDividers",
    "buildSectorWells",
    # Symmetry & radial localization (symmetry.hpp -> R/radon_symmetry.R + wrap_custom.cpp)
    "computeAngularHarmonics",
    "computeReflectionSymmetry",
    "computeRotationalSymmetry",
    "computeSymmetryFeatures",
    "computeRadialLocalization",
}

# Category-first R naming map for auto-wrapped C++17 tools (keeps C++17 & WASM unchanged)
R_NAME_MAP = {
    # Thresholding (fia_thresh_*)
    "thresholdMask": "fia_thresh_fixed",
    "thresholdBandMask": "fia_thresh_band",
    "thresholdOtsuMask": "fia_thresh_otsu",
    "computeOtsuThreshold": "fia_thresh_otsu_value",
    "adaptiveThresholdMask": "fia_thresh_adaptive",
    "hysteresisThresholdMask": "fia_thresh_hysteresis",
    # 2D Filtering & Feature Detection (fia_filter_*)
    "gaussianBlur2D": "fia_filter_gaussian",
    "fastGaussianBlur2D": "fia_filter_gaussian_fast",
    "boxFilter": "fia_filter_box",
    "stripeMatchedFilter": "fia_filter_stripe_matched",
    "findLocalMaxima2D": "fia_filter_local_maxima",
    "detectDarkRidgesMultiScale": "fia_filter_dark_ridges",
    "computeGradientField2D": "fia_filter_gradient",
    "localStdDev2D": "fia_filter_local_sd",
    "computeVarianceWeights": "fia_filter_variance_weights",
    "rollingBallBackground": "fia_filter_rolling_ball",
    "decayKernelConvolve": "fia_filter_decay_convolve",
    "grayErode": "fia_filter_gray_erode",
    "grayDilate": "fia_filter_gray_dilate",
    "grayOpen": "fia_filter_gray_open",
    "grayClose": "fia_filter_gray_close",
    "grayTopHat": "fia_filter_gray_tophat",
    "grayBlackHat": "fia_filter_gray_blackhat",
    # Image QC Measurements (fia_measure_*)
    "computeLaplacianVariance": "fia_measure_sharpness",
    "computeSaturationFraction": "fia_measure_saturation",
    "estimateBackgroundNoise": "fia_estimate_background_noise",
    # 1D Signal Processing (fia_signal_*)
    "extractLineProfile": "fia_signal_profile",
    "baselineALS": "fia_signal_baseline_als",
    "weightedMeanSubtraction": "fia_signal_baseline_wms",
    "findPeaksWindowAUC": "fia_signal_peaks_auc",
    "findPeaks1D": "fia_signal_peaks",
    "calculatePeakAUCs": "fia_signal_peak_aucs",
    "evalWindowAUC": "fia_signal_window_auc",
    "refinePeakParabolic1D": "fia_signal_refine_peak",
    "findMaxPeakInWindow1D": "fia_signal_max_peak_in_window",
    "rollGaussian1D": "fia_signal_roll_gaussian",
    "rollingMean1D": "fia_signal_roll_mean",
    "rollingMedian1D": "fia_signal_roll_median",
    "rollingMin1D": "fia_signal_roll_min",
    "rollingMax1D": "fia_signal_roll_max",
    "rollingSD1D": "fia_signal_roll_sd",
    "rollingRank1D": "fia_signal_roll_rank",
    "rollingAUCDiff": "fia_signal_roll_auc_diff",
    "derivative1D": "fia_signal_derivative",
    "suppressNoise": "fia_signal_suppress_noise",
    "suppressNoise2": "fia_signal_suppress_noise2",
    "normalizeMinMax": "fia_signal_normalize",
    "resampleLinear1D": "fia_signal_resample",
    "trapezoidAUC": "fia_signal_auc",
    "aucDiff": "fia_signal_auc_diff",
    "estimateBackgroundMAD": "fia_signal_bg_mad",
    "medMAD": "fia_signal_med_mad",
    "detectUpperOutliersESD": "fia_signal_outliers_esd",
    "computeRanks": "fia_signal_ranks",
    "quantileMean": "fia_signal_quantile_mean",
    "quantileMedian": "fia_signal_quantile_median",
    "weightedQuantile": "fia_signal_weighted_quantile",
    "getWeightedBG": "fia_signal_weighted_bg",
    "studentTQuantile": "fia_signal_student_t_quantile",
    "grubbsUpperCriticalValue": "fia_signal_grubbs_critical",
    "findFirstUpCrossing": "fia_signal_first_up_crossing",
    "findFirstReliableUpCrossing": "fia_signal_first_reliable_up_crossing",
    "findFirstDownCrossing": "fia_signal_first_down_crossing",
}


def resolve_r_name(cpp_name: str) -> str:
    return R_NAME_MAP.get(cpp_name, "fia_" + camel_to_snake(cpp_name))


def camel_to_snake(name: str) -> str:
    # Normalize common acronyms/dimensions before splitting
    s = name.replace("1D", "_1d").replace("2D", "_2d").replace("3x3", "_3x3")
    s = s.replace("BSpline", "Bspline").replace("AUCs", "Aucs").replace("XofY", "XOfY")
    s1 = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", s)
    s2 = re.sub(r"([A-Z]+)([A-Z][a-z])", r"\1_\2", s1)
    s2 = re.sub(r"__+", "_", s2)
    return s2.lower().strip("_")


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return text


def extract_tools_namespace_body(code: str) -> str:
    m = re.search(r"namespace\s+tools\s*\{", code)
    if not m:
        return ""
    start = m.end()
    depth = 1
    i = start
    while i < len(code) and depth > 0:
        if code[i] == "{":
            depth += 1
        elif code[i] == "}":
            depth -= 1
            if depth == 0:
                return code[start:i]
        i += 1
    return code[start:]


def clean_type(t: str) -> str:
    t = re.sub(r"\s+", " ", t.strip())
    t = re.sub(r"\s*([&*<>:,])\s*", r"\1", t)
    t = t.replace("const ", "const ")
    # Normalize `const T&` / `const T*`
    t = re.sub(r"const\s+", "const ", t)
    t = t.replace("fia::tools::", "").replace("fia::", "")
    return t


def base_type(t: str) -> str:
    s = t
    if s.startswith("const "):
        s = s[6:].strip()
    if s.endswith("&") or s.endswith("*"):
        s = s[:-1].strip()
    return s


def split_top_level(s: str, sep: str = ",") -> list:
    parts = []
    cur = []
    d_angle = d_paren = d_brace = 0
    for ch in s:
        if ch == "<":
            d_angle += 1
        elif ch == ">":
            d_angle = max(0, d_angle - 1)
        elif ch == "(":
            d_paren += 1
        elif ch == ")":
            d_paren = max(0, d_paren - 1)
        elif ch == "{":
            d_brace += 1
        elif ch == "}":
            d_brace = max(0, d_brace - 1)
        if ch == sep and d_angle == 0 and d_paren == 0 and d_brace == 0:
            parts.append("".join(cur).strip())
            cur = []
        else:
            cur.append(ch)
    tail = "".join(cur).strip()
    if tail:
        parts.append(tail)
    return parts


def _parse_bool_flag(raw: str) -> bool:
    v = raw.strip().lower()
    if v in ("t", "true", "1", "yes"):
        return True
    if v in ("f", "false", "0", "no"):
        return False
    raise ValueError(f"Invalid boolean flag in @param: {raw!r}")


def _fmt_num(x: float) -> str:
    if float(x).is_integer():
        return str(int(x))
    return f"{float(x):.10g}"


def _extract_balanced_parens(text: str, open_idx: int):
    """Return (inside_str, close_idx) matching '(' at open_idx, respecting single/double quotes."""
    if open_idx < 0 or open_idx >= len(text) or text[open_idx] != "(":
        return None, -1
    depth = 0
    in_quote = None
    i = open_idx
    n = len(text)
    while i < n:
        ch = text[i]
        if in_quote is not None:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == in_quote:
                in_quote = None
        else:
            if ch in ('"', "'"):
                in_quote = ch
            elif ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
                if depth == 0:
                    return text[open_idx + 1:i], i
        i += 1
    return None, -1


def _split_param_spec(spec_str: str) -> list:
    """Split a comma-separated @param(...) spec while preserving commas inside quotes."""
    tokens = []
    buf = []
    in_quote = None
    i = 0
    n = len(spec_str)
    while i < n:
        ch = spec_str[i]
        if in_quote is not None:
            if ch == "\\" and i + 1 < n:
                buf.append(ch)
                buf.append(spec_str[i + 1])
                i += 2
                continue
            if ch == in_quote:
                in_quote = None
            buf.append(ch)
        else:
            if ch in ('"', "'"):
                in_quote = ch
                buf.append(ch)
            elif ch == ",":
                tokens.append("".join(buf))
                buf = []
            else:
                buf.append(ch)
        i += 1
    if buf:
        tokens.append("".join(buf))
    return tokens


def _strip_quotes(val: str) -> str:
    v = val.strip()
    if len(v) >= 2 and v[0] == v[-1] and v[0] in ('"', "'"):
        return v[1:-1].replace('\\"', '"').replace("\\'", "'")
    return v


def parse_param_spec(spec_str: str) -> dict:
    """Parse @param(...) key/inequality tokens:
       name="UI Label", label="UI Label", min=X, min>X, max=X, max<X, step=S, strict=T|F, strict_min=T|F, strict_max=T|F, default=V.
    """
    spec = {}
    explicit_strict_min = None
    explicit_strict_max = None
    explicit_strict_both = None

    for raw_tok in _split_param_spec(spec_str):
        tok = raw_tok.strip()
        if not tok:
            continue
        m_min_gt = re.match(r"^min\s*>\s*([+-]?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)$", tok)
        if m_min_gt:
            spec["min"] = float(m_min_gt.group(1))
            spec["excl_min"] = True
            spec["strict_min"] = True
            continue
        m_min_eq = re.match(r"^min\s*=\s*([+-]?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)$", tok)
        if m_min_eq:
            spec["min"] = float(m_min_eq.group(1))
            spec["excl_min"] = False
            spec.setdefault("strict_min", False)
            continue
        m_max_lt = re.match(r"^max\s*<\s*([+-]?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)$", tok)
        if m_max_lt:
            spec["max"] = float(m_max_lt.group(1))
            spec["excl_max"] = True
            spec["strict_max"] = True
            continue
        m_max_eq = re.match(r"^max\s*=\s*([+-]?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)$", tok)
        if m_max_eq:
            spec["max"] = float(m_max_eq.group(1))
            spec["excl_max"] = False
            spec.setdefault("strict_max", False)
            continue
        m_kv = re.match(r"^(\w+)\s*=\s*(.+)$", tok)
        if m_kv:
            k = m_kv.group(1).strip().lower()
            v = m_kv.group(2).strip()
            if k in ("name", "label"):
                lbl = _strip_quotes(v)
                if lbl:
                    spec["label"] = lbl
            elif k == "step":
                spec["step"] = float(v)
            elif k == "strict":
                explicit_strict_both = _parse_bool_flag(v)
            elif k == "strict_min":
                explicit_strict_min = _parse_bool_flag(v)
            elif k == "strict_max":
                explicit_strict_max = _parse_bool_flag(v)
            elif k == "default":
                spec["default"] = v

    if explicit_strict_both is not None:
        if "min" in spec:
            spec["strict_min"] = explicit_strict_both
        if "max" in spec:
            spec["strict_max"] = explicit_strict_both
    if explicit_strict_min is not None:
        spec["strict_min"] = explicit_strict_min
    if explicit_strict_max is not None:
        spec["strict_max"] = explicit_strict_max
    spec.setdefault("strict_min", False)
    spec.setdefault("strict_max", False)
    spec.setdefault("excl_min", False)
    spec.setdefault("excl_max", False)
    return spec


def spec_has_strict(spec: dict) -> bool:
    if not spec:
        return False
    return (spec.get("min") is not None and bool(spec.get("strict_min"))) or (
        spec.get("max") is not None and bool(spec.get("strict_max"))
    )


def format_param_range_note(spec: dict) -> str:
    if not spec:
        return ""
    has_min = spec.get("min") is not None
    has_max = spec.get("max") is not None
    if not has_min and not has_max:
        return ""
    smin = bool(spec.get("strict_min"))
    smax = bool(spec.get("strict_max"))
    emin = bool(spec.get("excl_min"))
    emax = bool(spec.get("excl_max"))
    lo_s = _fmt_num(spec["min"]) if has_min else ""
    hi_s = _fmt_num(spec["max"]) if has_max else ""

    if has_min and has_max and smin and smax:
        lb = "(" if emin else "["
        rb = ")" if emax else "]"
        return f"{lb}{lo_s}, {hi_s}{rb}"
    parts = []
    if has_min and smin:
        parts.append(f"{'>' if emin else '>='} {lo_s}")
    if has_max and smax:
        parts.append(f"{'<' if emax else '<='} {hi_s}")
    soft = []
    if has_min and not smin:
        soft.append(f"min {lo_s}")
    if has_max and not smax:
        soft.append(f"max {hi_s}")
    if soft:
        if has_min and not smin and has_max and not smax:
            parts.append(f"slider {lo_s}..{hi_s}")
        elif has_max and not smax:
            parts.append(f"slider ..{hi_s}")
        else:
            parts.append(f"slider {lo_s}..")
    return "; ".join(parts)


def apply_param_spec(target: dict, spec: dict):
    if not spec:
        return
    for k in ("min", "max", "step", "strict_min", "strict_max", "excl_min", "excl_max"):
        if k in spec and spec[k] is not None:
            target[k] = spec[k]
    if target.get("default") is None and spec.get("default") is not None:
        target["default"] = spec["default"]
    if not target.get("label") and spec.get("label"):
        target["label"] = spec["label"]
    if not target.get("doc") and spec.get("doc"):
        target["doc"] = spec["doc"]


def _extract_inline_param_directive(text: str):
    """Extract @param(...) from a struct field comment (quote/paren-safe); returns (cleaned_comment, spec_or_None)."""
    m = re.search(r"@param\s*\(", text)
    if not m:
        return text.strip(), None
    inside, close_idx = _extract_balanced_parens(text, m.end() - 1)
    if inside is None:
        return text.strip(), None
    spec = parse_param_spec(inside)
    cleaned = (text[:m.start()] + " " + text[close_idx + 1:]).strip()
    cleaned = re.sub(r"\s+", " ", cleaned)
    return cleaned, spec


def extract_doc_comments_from_header(raw: str):
    """Extract leading // doc blocks, inline struct field comments, and // @param(...) range specs."""
    func_docs = {}        # cpp_func_name -> str
    struct_docs = {}      # struct_name -> str
    field_docs = {}       # (struct_name, field_name) -> (default_str, comment_str)
    func_param_specs = {} # (cpp_func_name, param_name) -> spec dict
    field_param_specs = {}# (struct_name, field_name) -> spec dict

    lines = raw.splitlines()
    pending_comments = []
    pending_func_params = {}
    pending_field_spec = None
    cur_struct = None
    struct_depth = 0

    for line in lines:
        s = line.strip()
        if not s:
            pending_comments = []
            pending_func_params = {}
            pending_field_spec = None
            continue
        if s.startswith("//"):
            body = s[2:].strip()
            # Free-function parameter directive with range/label + optional doc:
            #   // @param name(name="UI Label", min>0, max=25, ...) Description text
            m_fp_head = re.match(r"^@param\s+(\w+)\s*\(", body)
            if m_fp_head and cur_struct is None:
                inside, close_idx = _extract_balanced_parens(body, m_fp_head.end() - 1)
                if inside is not None:
                    spec = parse_param_spec(inside)
                    pdoc = body[close_idx + 1:].strip()
                    if pdoc:
                        spec["doc"] = pdoc
                    pending_func_params[m_fp_head.group(1)] = spec
                    continue
            # Free-function doc-only parameter directive (bool, enum, image, etc.):
            #   // @param name Description text
            m_fp_doc = re.match(r"^@param\s+(\w+)\s+([^(\s].*)$", body)
            if m_fp_doc and cur_struct is None:
                pending_func_params[m_fp_doc.group(1)] = {"doc": m_fp_doc.group(2).strip()}
                continue
            # Struct-field preceding directive: // @param(name="...", min>0, max=25, ...)
            m_sp_head = re.match(r"^@param\s*\(", body)
            if m_sp_head and cur_struct is not None:
                inside, close_idx = _extract_balanced_parens(body, m_sp_head.end() - 1)
                if inside is not None:
                    pending_field_spec = parse_param_spec(inside)
                    rest = body[close_idx + 1:].strip()
                    if rest:
                        pending_comments.append(rest)
                    continue
            # Ignore decorative banner lines like // ===== or // ---
            if body and not re.match(r"^[=\-*#]+$", body) and not (body.startswith("---") and body.endswith("---")):
                pending_comments.append(body)
            continue

        # Inside a struct body: capture inline field comments, @param(...) directives, and defaults
        if cur_struct is not None:
            code_part = line.split("//", 1)[0]
            inline_cmt = line.split("//", 1)[1].strip() if "//" in line else ""
            if struct_depth == 1 and ";" in code_part and "(" not in code_part.split("=")[0]:
                stmt = code_part.split(";")[0].strip()
                if stmt and not stmt.startswith(("static ", "enum ", "using ")):
                    parts = stmt.split("=", 1)
                    lhs = parts[0].strip()
                    dval = parts[1].strip() if len(parts) > 1 else ""
                    fm = re.match(r"^(.*?)(\w+)$", lhs)
                    if fm:
                        fn = fm.group(2).strip()
                        cleaned_inline, inline_spec = _extract_inline_param_directive(inline_cmt)
                        spec = inline_spec or pending_field_spec
                        if spec:
                            field_param_specs[(cur_struct, fn)] = spec
                        cmt = cleaned_inline or (" ".join(pending_comments) if pending_comments else "")
                        field_docs[(cur_struct, fn)] = (dval, cmt)
            struct_depth += code_part.count("{") - code_part.count("}")
            if struct_depth <= 0:
                cur_struct = None
                struct_depth = 0
            pending_comments = []
            pending_field_spec = None
            continue

        # Top-level struct/class start (supports optional `: ColumnarTable` base tag)
        m_st = re.match(r"^(struct|class)\s+(\w+)(?:\s*:\s*[^\{]+)?\s*\{", s)
        if m_st:
            cur_struct = m_st.group(2)
            code_part = line.split("//", 1)[0]
            struct_depth = code_part.count("{") - code_part.count("}")
            if pending_comments:
                struct_docs[cur_struct] = " ".join(pending_comments)
            if struct_depth <= 0:
                cur_struct = None
            pending_comments = []
            pending_func_params = {}
            pending_field_spec = None
            continue

        # Top-level free function declaration start: e.g. `ImageF32 extractChannel(`
        m_fn = re.match(r"^(?:[\w:<>,\s*&]+?)\b(\w+)\s*\(", s)
        if m_fn and not s.startswith(("if", "for", "while", "switch", "return", "namespace", "enum", "using", "typedef")):
            fname = m_fn.group(1)
            if pending_comments and fname not in func_docs:
                func_docs[fname] = " ".join(pending_comments)
            for pname, pspec in pending_func_params.items():
                func_param_specs[(fname, pname)] = pspec
            pending_comments = []
            pending_func_params = {}
            pending_field_spec = None
            continue

        pending_comments = []
        pending_func_params = {}
        pending_field_spec = None

    return func_docs, struct_docs, field_docs, func_param_specs, field_param_specs


def rd_escape(text: str) -> str:
    if not text:
        return ""
    s = str(text)
    s = s.replace("\\", "\\\\")
    s = s.replace("%", "\\%")
    s = s.replace("{", "\\{")
    s = s.replace("}", "\\}")
    return s


def format_r_usage_default(ptype: str, dval, enums: dict, structs: dict):
    if dval is None:
        return None
    bt = base_type(ptype)
    if ptype.endswith("*"):
        return "NULL"
    if bt == "bool":
        return "TRUE" if dval.lower() == "true" else "FALSE"
    if bt in ("int", "int32_t"):
        return dval
    if bt in ("float", "double"):
        return dval.rstrip("fF")
    if bt == "std::string":
        return dval if dval.startswith('"') else '""'
    if bt in enums:
        enum_val = dval.split("::")[-1]
        return f'"{camel_to_snake(enum_val)}"'
    if bt in ("Rect", "Point2f", "Pose2D") or bt in structs or bt.startswith("std::vector"):
        return "NULL"
    return None


def describe_param_r(p: dict, enums: dict, structs: dict) -> str:
    t = p["type"]
    bt = base_type(t)
    opt = " (optional; default NULL)" if (t.endswith("*") or p["default"] in ("{}", "nullptr")) else ""
    if bt == "ImageView":
        return f"A \\code{{fia_image}} (1-channel mono or 3/4-channel RGB/RGBA){opt}."
    if bt == "ImageF32":
        return f"A 1-channel \\code{{fia_image}} (e.g., \\code{{img$g}}){opt}."
    if bt == "MaskU8":
        return f"A binary \\code{{fia_mask}} object{opt}."
    if bt == "LabelImageI32":
        return f"An integer \\code{{fia_labels}} label image{opt}."
    if bt == "GradientField2D":
        return f"A precomputed \\code{{fia_grad_field}} handle from \\code{{fia_filter_gradient()}}{opt}."
    if bt == "Homography3x3":
        return f"A \\code{{fia_homography}} 3x3 projective transform handle{opt}."
    if bt == "Point2f":
        return f"Point coordinates \\code{{c(x, y)}} or \\code{{list(x = ..., y = ...)}} in (0, 0) upper-left pixel space{opt}."
    if bt == "Rect":
        return f"Rectangle \\code{{c(x, y, width, height)}} or \\code{{list(x, y, width, height)}}{opt}."
    if bt == "Pose2D":
        return f"2D pose \\code{{list(valid, cx, cy, angle_deg, px_per_mm)}}{opt}."
    if bt == "Roi":
        return f"A \\code{{fia_roi}} vector ROI created with \\code{{fia_roi_*()}}."
    if bt == "std::vector<Roi>":
        return f"A \\code{{fia_roi_set}} (or single \\code{{fia_roi}})."
    if bt == "std::array<Point2f,4>":
        return f"Four corners in [TL, TR, BL, BR] order as a 4-row data.frame/matrix with columns (x, y){opt}."
    if bt == "std::vector<Point2f>":
        return f"Point table/matrix with columns (x, y){opt}."
    if bt == "std::vector<float>":
        return f"Numeric 1D vector{opt}."
    if bt == "std::vector<int>":
        return f"Integer vector{opt}."
    if bt in enums:
        choices = ", ".join([f'"{camel_to_snake(v)}"' for v in enums[bt]])
        d = format_r_usage_default(t, p["default"], enums, structs)
        d_txt = f" Default: \\code{{{rd_escape(d)}}}." if d is not None else ""
        return f"Character string ({bt}). One of: \\code{{{rd_escape(choices)}}}.{d_txt}"
    if bt in structs:
        return f"Named R \\code{{list}} (or JSON string) overriding default \\code{{{bt}}} fields; see Details."
    if bt == "bool":
        d = format_r_usage_default(t, p["default"], enums, structs)
        return f"Logical scalar.{f' Default: {d}.' if d is not None else ''}"
    if bt in ("int", "int32_t"):
        d = format_r_usage_default(t, p["default"], enums, structs)
        return f"Integer scalar.{f' Default: {d}.' if d is not None else ''}"
    if bt in ("float", "double"):
        d = format_r_usage_default(t, p["default"], enums, structs)
        return f"Numeric scalar.{f' Default: {d}.' if d is not None else ''}"
    if bt == "std::string":
        return "Character string."
    return f"Input parameter of C++ type \\code{{{rd_escape(t)}}}."


def describe_return_r(ret_t: str, enums: dict, structs: dict, columnar_structs: set = None) -> str:
    columnar_structs = columnar_structs or set()
    if ret_t == "ImageF32":
        return "A 1-channel \\code{fia_image} (float32 stored on the C++ heap)."
    if ret_t == "MaskU8":
        return "A binary \\code{fia_mask} (0/1 uint8 stored on the C++ heap)."
    if ret_t == "LabelImageI32":
        return "An integer \\code{fia_labels} label image (0 = background, 1..N = ROI IDs, stored on the C++ heap)."
    if ret_t == "GradientField2D":
        return "A \\code{fia_grad_field} C++ handle (access \\code{$gx}, \\code{$gy}, \\code{$smooth})."
    if ret_t == "SmartFiducialModel":
        return "A \\code{fia_fiducial_model} C++ handle (access \\code{$valid}, \\code{$corners_img}, \\code{$homography}, \\code{$inferred_strip_pose}, etc.)."
    if ret_t == "Homography3x3":
        return "A \\code{fia_homography} C++ handle (use \\code{as.matrix()} or \\code{fia_homography_map()})."
    if ret_t in ("float", "double"):
        return "Numeric scalar."
    if ret_t == "int":
        return "Integer scalar."
    if ret_t == "bool":
        return "Logical scalar."
    if ret_t == "std::string":
        return "Character string."
    if ret_t == "Point2f":
        return "Named numeric vector \\code{c(x = ..., y = ...)}."
    if ret_t == "Rect":
        return "Named list \\code{list(x, y, width, height)}."
    if ret_t == "std::vector<float>":
        return "Numeric vector."
    if ret_t == "std::vector<Point2f>":
        return "A \\code{data.table} with columns \\code{x} and \\code{y}."
    if ret_t == "std::vector<Roi>":
        return "A \\code{fia_roi_set} of vector ROIs."
    if ret_t in structs:
        if ret_t in columnar_structs:
            col_names = [fn for ft, fn in structs[ret_t] if ft.startswith("std::vector<")]
            meta_names = [fn for ft, fn in structs[ret_t] if not ft.startswith("std::vector<")]
            meta_txt = f" Metadata via \\code{{fia_meta()}}: \\code{{{rd_escape(', '.join(meta_names))}}}." if meta_names else ""
            return f"A \\code{{data.table}} with columns \\code{{{rd_escape(', '.join(col_names))}}}.{meta_txt}"
        fnames = ", ".join([fn for _, fn in structs[ret_t]])
        return f"Named \\code{{list}} (class \\code{{fia_{camel_to_snake(ret_t)}}}) with fields: \\code{{{rd_escape(fnames)}}}."
    m_vec = re.match(r"^std::vector<(\w+)>$", ret_t)
    if m_vec and m_vec.group(1) in structs:
        inner = m_vec.group(1)
        fnames = ", ".join([fn for _, fn in structs[inner]])
        if struct_is_tabular(structs[inner], enums):
            return f"A \\code{{data.table}} with columns derived from \\code{{{inner}}} (\\code{{{rd_escape(fnames)}}})."
        return f"List of \\code{{{inner}}} result objects."
    return f"Converted R representation of C++ \\code{{{rd_escape(ret_t)}}}."


def write_autogen_rd_files(wrapped, funcs_by_rname, enums, structs, all_func_docs, all_struct_docs, all_field_docs,
                           columnar_structs=None, all_func_param_specs=None, all_field_param_specs=None):
    columnar_structs = columnar_structs or set()
    all_func_param_specs = all_func_param_specs or {}
    all_field_param_specs = all_field_param_specs or {}
    OUT_MAN.mkdir(parents=True, exist_ok=True)
    # Clean stale autogen_*.Rd files
    for old in OUT_MAN.glob("autogen_*.Rd"):
        old.unlink()

    for entry in wrapped:
        r_name = entry["r_name"]
        f = funcs_by_rname[r_name]
        fname = f["name"]
        header = f["header"]
        doc_txt = all_func_docs.get(fname, "").strip()
        if doc_txt:
            # First sentence (up to ~90 chars) for \title
            first_sent = doc_txt.split(". ")[0].rstrip(".")
            title_txt = first_sent if len(first_sent) <= 95 else (first_sent[:92] + "...")
        else:
            title_txt = f"C++ fia::tools::{fname} wrapper"
            doc_txt = f"Auto-wrapped C++17 primitive fia::tools::{fname}() from tools/include/fia/tools/{header}."

        # Build \usage
        u_args = []
        for p in f["params"]:
            ud = format_r_usage_default(p["type"], p["default"], enums, structs)
            u_args.append(f"{p['name']} = {ud}" if ud is not None else p["name"])
        usage_sig = f"{r_name}({', '.join(u_args)})"

        rd = []
        rd.append(f"% Auto-generated from tools/include/fia/tools/{header} by tools/autogen_rfia.py")
        rd.append("\\encoding{UTF-8}")
        rd.append(f"\\name{{{r_name}}}")
        rd.append(f"\\alias{{{r_name}}}")
        rd.append(f"\\title{{{rd_escape(title_txt)}}}")
        rd.append("\\description{")
        rd.append(rd_escape(doc_txt))
        rd.append("}")
        rd.append("\\usage{")
        rd.append(usage_sig)
        rd.append("}")
        if f["params"]:
            rd.append("\\arguments{")
            for p in f["params"]:
                pspec = all_func_param_specs.get((fname, p["name"]))
                pdesc = describe_param_r(p, enums, structs)
                if pspec and pspec.get("doc"):
                    pdesc = f"{rd_escape(pspec['doc'])} ({pdesc})"
                rnote = format_param_range_note(pspec)
                if rnote:
                    pdesc = f"{pdesc} Range: \\code{{{rd_escape(rnote)}}}."
                rd.append(f"  \\item{{{p['name']}}}{{{pdesc}}}")
            rd.append("}")
        rd.append("\\value{")
        rd.append(describe_return_r(f["ret"], enums, structs, columnar_structs))
        rd.append("}")

        # Details: C++ origin + any Config struct option reference straight from C++ header!
        rd.append("\\details{")
        rd.append(f"Wraps C++17 \\code{{fia::tools::{fname}()}} defined in \\code{{tools/include/fia/tools/{header}}}.")
        rd.append("All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.")
        cfg_structs_seen = []
        for p in f["params"]:
            bt = base_type(p["type"])
            if bt in structs and bt not in cfg_structs_seen:
                cfg_structs_seen.append(bt)
        for cs in cfg_structs_seen:
            sdoc = all_struct_docs.get(cs, "")
            rd.append(f"\\subsection{{Options for \\code{{{cs}}}}}{{")
            if sdoc:
                rd.append(rd_escape(sdoc))
            rd.append("\\itemize{")
            for ft, fn in structs[cs]:
                if not field_convertible_from_r(ft, enums, structs):
                    continue
                dval, fcmt = all_field_docs.get((cs, fn), ("", ""))
                extra = []
                if ft in enums:
                    extra.append("one of: " + ", ".join([f'"{camel_to_snake(v)}"' for v in enums[ft]]))
                if dval and not dval.startswith("{"):
                    if ft in enums and "::" in dval:
                        extra.append(f'default="{camel_to_snake(dval.split("::")[-1])}"')
                    elif ft == "bool":
                        extra.append(f"default={'TRUE' if dval.lower() == 'true' else 'FALSE'}")
                    else:
                        extra.append(f"default={dval.rstrip('fF')}")
                if fcmt:
                    extra.append(fcmt)
                rnote = format_param_range_note(all_field_param_specs.get((cs, fn)))
                if rnote:
                    extra.append(f"range: {rnote}")
                desc = "; ".join(extra) if extra else ft
                rd.append(f"  \\item \\code{{{fn}}}: {rd_escape(desc)}")
            rd.append("}")
            rd.append("}")
        rd.append("}")
        rd.append("\\seealso{\\code{\\link{fia_list_tools}}, \\code{\\link{fia_workflow}}, \\code{\\link{fia_inspect}}}")

        (OUT_MAN / f"autogen_{r_name}.Rd").write_text("\n".join(rd) + "\n", encoding="utf-8")


def parse_headers():
    enums = {}    # name -> list of enumerator names
    structs = {}  # name -> list of (type, field_name)
    struct_headers = {}  # struct_name -> header basename
    columnar_structs = set()  # structs inheriting from fia::ColumnarTable
    funcs = []    # list of dict(header, ret, name, params)
    headers_used = []
    all_func_docs = {}
    all_struct_docs = {}
    all_field_docs = {}
    all_func_param_specs = {}
    all_field_param_specs = {}

    hpp_files = sorted(TOOLS_INC.glob("*.hpp"))
    for hp in hpp_files:
        if hp.name in SKIP_HEADERS:
            continue
        headers_used.append(hp.name)
        raw = hp.read_text(encoding="utf-8")
        fdocs, sdocs, flddocs, fpspecs, fldspecs = extract_doc_comments_from_header(raw)
        all_func_docs.update(fdocs)
        all_struct_docs.update(sdocs)
        all_field_docs.update(flddocs)
        all_func_param_specs.update(fpspecs)
        all_field_param_specs.update(fldspecs)
        body = extract_tools_namespace_body(strip_comments(raw))
        if not body:
            continue

        # Parse top-level declarations inside namespace tools
        i = 0
        n = len(body)
        while i < n:
            while i < n and body[i] in " \t\r\n;":
                i += 1
            if i >= n:
                break

            # enum class Name ... { ... };
            m_enum = re.match(r"enum\s+class\s+(\w+)(?:\s*:\s*[\w:]+)?\s*\{", body[i:])
            if m_enum:
                ename = m_enum.group(1)
                start = i + m_enum.end()
                end = body.find("}", start)
                ebody = body[start:end]
                vals = []
                for item in split_top_level(ebody, ","):
                    item = item.split("=")[0].strip()
                    if item and re.match(r"^\w+$", item):
                        vals.append(item)
                if ename != "RoiKind":
                    enums[ename] = vals
                i = end + 1
                continue

            # struct / class Name [: ColumnarTable] { ... };
            m_struct = re.match(r"(struct|class)\s+(\w+)(?:\s*:\s*(?:public\s+)?([\w:]+))?\s*\{", body[i:])
            if m_struct:
                kind = m_struct.group(1)
                sname = m_struct.group(2)
                base_cls = m_struct.group(3) or ""
                start = i + m_struct.end()
                depth = 1
                j = start
                while j < n and depth > 0:
                    if body[j] == "{":
                        depth += 1
                    elif body[j] == "}":
                        depth -= 1
                    j += 1
                sbody = body[start : j - 1]
                i = j
                if kind == "struct" and sname not in HANDLED_OPAQUE and sname not in HANDLED_PRIMITIVES and sname not in SKIP_STRUCTS:
                    fields = parse_struct_fields(sbody)
                    structs[sname] = fields
                    struct_headers[sname] = hp.name
                    if base_cls.split("::")[-1] == "ColumnarTable":
                        columnar_structs.add(sname)
                continue

            # Free function declaration ending with `;` (skip inline `{ ... }` bodies)
            # Find next `;` or `{` at top level
            j = i
            d_paren = 0
            found_brace = False
            while j < n:
                ch = body[j]
                if ch == "(":
                    d_paren += 1
                elif ch == ")":
                    d_paren = max(0, d_paren - 1)
                elif ch == ";" and d_paren == 0:
                    break
                elif ch == "{" and d_paren == 0:
                    found_brace = True
                    break
                j += 1

            decl = body[i:j].strip()
            if found_brace:
                # skip function body
                depth = 1
                j += 1
                while j < n and depth > 0:
                    if body[j] == "{":
                        depth += 1
                    elif body[j] == "}":
                        depth -= 1
                    j += 1
                i = j
                continue
            i = j + 1

            if not decl or decl.startswith("using ") or decl.startswith("typedef ") or decl.startswith("template"):
                continue

            m_fn = re.match(r"^(.*?)\b(\w+)\s*\((.*)\)\s*$", decl, flags=re.S)
            if not m_fn:
                continue
            ret_t = clean_type(m_fn.group(1))
            fname = m_fn.group(2).strip()
            params_str = m_fn.group(3).strip()
            if not ret_t or ret_t in ("return", "else"):
                continue

            params = []
            if params_str and params_str != "void":
                for p in split_top_level(params_str, ","):
                    default_val = None
                    if "=" in p:
                        left, right = p.split("=", 1)
                        p = left.strip()
                        default_val = right.strip()
                    pm = re.match(r"^(.*?)(\w+)$", p)
                    if not pm:
                        params = None
                        break
                    pt = clean_type(pm.group(1))
                    pn = pm.group(2).strip()
                    params.append({"type": pt, "name": pn, "default": default_val})
            if params is None:
                continue
            funcs.append({
                "header": hp.name,
                "ret": ret_t,
                "name": fname,
                "params": params,
            })

    return (headers_used, enums, structs, struct_headers, columnar_structs, funcs,
            all_func_docs, all_struct_docs, all_field_docs,
            all_func_param_specs, all_field_param_specs)


def parse_struct_fields(sbody: str) -> list:
    fields = []
    # Split statements at top level (skip nested braces / methods)
    i = 0
    n = len(sbody)
    while i < n:
        while i < n and sbody[i] in " \t\r\n;":
            i += 1
        if i >= n:
            break
        if sbody[i:].startswith("private:"):
            break
        if sbody[i:].startswith("public:"):
            i += 7
            continue
        # Scan until `;` or `{` at depth 0
        j = i
        d_paren = d_brace = 0
        hit_brace_stmt = False
        while j < n:
            ch = sbody[j]
            if ch == "(":
                d_paren += 1
            elif ch == ")":
                d_paren = max(0, d_paren - 1)
            elif ch == "{":
                d_brace += 1
            elif ch == "}":
                d_brace = max(0, d_brace - 1)
                if d_brace == 0 and d_paren == 0:
                    # Check if this was a method body `foo() { ... }` vs default initializer `= { ... };`
                    prefix = sbody[i:j]
                    if "(" in prefix and "=" not in prefix.split("(")[0]:
                        hit_brace_stmt = True
                        j += 1
                        break
            elif ch == ";" and d_paren == 0 and d_brace == 0:
                break
            j += 1
        stmt = sbody[i:j].strip()
        i = j + 1
        if hit_brace_stmt or not stmt:
            continue
        if "(" in stmt.split("=")[0]:
            continue  # method declaration
        if stmt.startswith("static ") or stmt.startswith("enum ") or stmt.startswith("using "):
            continue
        lhs = stmt.split("=")[0].strip()
        fm = re.match(r"^(.*?)(\w+)$", lhs)
        if not fm:
            continue
        ft = clean_type(fm.group(1))
        fn = fm.group(2).strip()
        fields.append((ft, fn))
    return fields


def is_scalar_type(t: str) -> bool:
    return t in ("bool", "int", "int32_t", "uint8_t", "float", "double", "std::string")


def field_convertible_from_r(t: str, enums: dict, structs: dict) -> bool:
    if is_scalar_type(t):
        return True
    if t in enums or t in ("Point2f", "Rect", "Pose2D"):
        return True
    if t in ("std::vector<float>", "std::vector<int>", "std::vector<Point2f>"):
        return True
    if t in ("std::array<Point2f,4>", "std::array<float,6>", "std::array<std::array<float,3>,3>"):
        return True
    return False


def field_convertible_to_r(t: str, enums: dict, structs: dict) -> bool:
    if is_scalar_type(t):
        return True
    if t in enums or t in ("Point2f", "Rect", "Pose2D", "ImageF32", "MaskU8", "LabelImageI32"):
        return True
    if t in ("std::vector<float>", "std::vector<int>", "std::vector<bool>", "std::vector<Point2f>", "std::array<Point2f,4>"):
        return True
    if t in structs:
        return True
    return False


def struct_is_tabular(fields: list, enums: dict) -> bool:
    """True if every field is a scalar/enum/Rect so vector<Struct> turns cleanly into a flat data.table!"""
    if not fields:
        return False
    for ft, _ in fields:
        if ft in ("bool", "int", "int32_t", "uint8_t", "float", "double", "std::string", "Rect") or ft in enums:
            continue
        return False
    return True


def _cpp_strict_check_lines(expr: str, ft: str, label: str, spec: dict) -> list:
    """Emit exception-free C++17 strict-bound check lines for one scalar variable/field."""
    if not spec_has_strict(spec):
        return []
    is_fp = base_type(ft) in ("float", "double")
    v_expr = f"static_cast<double>({expr})"
    conds = []
    req_parts = []
    if is_fp:
        conds.append(f"std::isfinite({v_expr})")
    has_min = spec.get("min") is not None and bool(spec.get("strict_min"))
    has_max = spec.get("max") is not None and bool(spec.get("strict_max"))
    if has_min:
        op = ">" if spec.get("excl_min") else ">="
        lo_lit = f"{float(spec['min']):.17g}"
        conds.append(f"({v_expr} {op} {lo_lit})")
        req_parts.append(f"{op} {_fmt_num(spec['min'])}")
    if has_max:
        op = "<" if spec.get("excl_max") else "<="
        hi_lit = f"{float(spec['max']):.17g}"
        conds.append(f"({v_expr} {op} {hi_lit})")
        req_parts.append(f"{op} {_fmt_num(spec['max'])}")
    if has_min and has_max:
        lb = "(" if spec.get("excl_min") else "["
        rb = ")" if spec.get("excl_max") else "]"
        req_str = f"in {lb}{_fmt_num(spec['min'])}, {_fmt_num(spec['max'])}{rb}"
    else:
        req_str = " and ".join(req_parts)
    full_cond = " && ".join(conds)
    return [
        f"    if (!({full_cond})) {{",
        f'        if (err) *err = detail::formatParamError("{label}", "{req_str}", {v_expr});',
        "        return false;",
        "    }",
    ]


def generate_param_checks_hpp(structs, struct_headers, funcs, all_func_param_specs, all_field_param_specs):
    """Generate pure C++17 / WASM-safe (-fno-exceptions) parameter validators from // @param(...) annotations."""
    validated_structs = set()
    validated_funcs = {}  # cpp_func_name -> list of (param_type, param_name) checked in validator

    # Count occurrences of each C++ function name to skip overloaded free functions
    counts = {}
    for f in funcs:
        counts[f["name"]] = counts.get(f["name"], 0) + 1

    # Determine which headers need to be included for validated structs
    needed_headers = []
    struct_blocks = []
    for sname in sorted(structs.keys()):
        fields = structs[sname]
        checks = []
        for ft, fn in fields:
            spec = all_field_param_specs.get((sname, fn))
            if spec_has_strict(spec):
                checks.extend(_cpp_strict_check_lines(f"cfg.{fn}", ft, f"{sname}.{fn}", spec))
        if checks:
            validated_structs.add(sname)
            sh = struct_headers.get(sname)
            if sh and sh not in needed_headers:
                needed_headers.append(sh)
            blk = [f"inline bool validate(const {sname}& cfg, std::string* err = nullptr) {{"]
            blk.extend(checks)
            blk.append("    return true;")
            blk.append("}")
            blk.append("")
            struct_blocks.extend(blk)

    func_blocks = []
    for f in funcs:
        fname = f["name"]
        if counts[fname] > 1 or fname in validated_funcs:
            continue
        checked_params = []
        checks = []
        for p in f["params"]:
            spec = all_func_param_specs.get((fname, p["name"]))
            bt = base_type(p["type"])
            if spec_has_strict(spec) and bt in ("int", "int32_t", "uint8_t", "float", "double"):
                checked_params.append((bt, p["name"]))
                checks.extend(_cpp_strict_check_lines(p["name"], bt, f"{fname}::{p['name']}", spec))
        if checks:
            validated_funcs[fname] = checked_params
            sig_args = ", ".join([f"{pt} {pn}" for pt, pn in checked_params])
            blk = [f"inline bool validate_{fname}({sig_args}, std::string* err = nullptr) {{"]
            blk.extend(checks)
            blk.append("    return true;")
            blk.append("}")
            blk.append("")
            func_blocks.extend(blk)

    lines = [
        "#pragma once",
        "// AUTO-GENERATED by bindings/r/tools/autogen_rfia.py from // @param(...) annotations.",
        "// Pure C++17, -fno-exceptions / WASM-safe. DO NOT EDIT MANUALLY.",
        "",
        "#include <cmath>",
        "#include <cstdio>",
        "#include <string>",
        "",
    ]
    for h in sorted(needed_headers):
        lines.append(f'#include "fia/tools/{h}"')
    lines.extend([
        "",
        "namespace fia {",
        "namespace tools {",
        "",
        "namespace detail {",
        "inline std::string formatParamError(const char* label, const char* req, double got) {",
        "    char buf[64];",
        '    std::snprintf(buf, sizeof(buf), "%.10g", got);',
        '    return std::string(label) + " must be " + req + " (got " + buf + ")";',
        "}",
        "} // namespace detail",
        "",
    ])
    lines.extend(struct_blocks)
    lines.extend(func_blocks)
    lines.extend([
        "} // namespace tools",
        "} // namespace fia",
        "",
    ])
    return "\n".join(lines), validated_structs, validated_funcs


def generate_convert_hpp(headers_used, enums, structs, columnar_structs=None, validated_structs=None):
    columnar_structs = columnar_structs or set()
    validated_structs = validated_structs or set()
    lines = []
    lines.append("#pragma once")
    lines.append("// AUTO-GENERATED by tools/autogen_rfia.py — DO NOT EDIT MANUALLY.")
    lines.append('#include "fia_convert.hpp"')
    for h in headers_used:
        lines.append(f'#include "fia/tools/{h}"')
    lines.append('#include "fia/tools/param_checks_autogen.hpp"')
    lines.append("")
    lines.append("namespace fia_r {")
    lines.append("")

    # 1. Enum converters
    for ename, vals in enums.items():
        s_name = camel_to_snake(ename)
        lines.append(f"inline fia::tools::{ename} {s_name}_from_string(const std::string& s) {{")
        lines.append("    const std::string k = norm_key(s);")
        valid_strs = []
        for v in vals:
            sv = camel_to_snake(v)
            valid_strs.append(sv)
            aliases = [sv, v.lower()]
            # Convenient short aliases for ChannelMode
            if ename == "ChannelMode":
                short_map = {"Red": ["r"], "Green": ["g"], "Blue": ["b"], "Luma": ["y", "gray"],
                             "GreenOverRed": ["g_over_r", "g/r"], "RedOverGreen": ["r_over_g", "r/g"]}
                aliases.extend(short_map.get(v, []))
            cond = " || ".join([f'k == "{a}"' for a in dict.fromkeys(aliases)])
            lines.append(f"    if ({cond}) return fia::tools::{ename}::{v};")
        lines.append(f'    Rcpp::stop("Unknown {ename} \'%s\'. Valid: {", ".join(valid_strs)}", s.c_str());')
        lines.append("}")
        lines.append("")
        lines.append(f"inline const char* {s_name}_to_string(fia::tools::{ename} v) {{")
        lines.append("    switch (v) {")
        for v in vals:
            lines.append(f'        case fia::tools::{ename}::{v}: return "{camel_to_snake(v)}";')
        lines.append("    }")
        lines.append(f'    return "{camel_to_snake(vals[0])}";')
        lines.append("}")
        lines.append("")

    # 2. Forward declare struct converters (handles nested structs like CorridorEdgeResult -> SingleEdgeResult)
    for sname in structs:
        s_low = camel_to_snake(sname)
        lines.append(f"inline fia::tools::{sname} {s_low}_from_r(SEXP x);")
        lines.append(f"inline Rcpp::List {s_low}_to_r(const fia::tools::{sname}& v);")
    lines.append("")

    # 3. Struct from_r and to_r implementations
    for sname, fields in structs.items():
        s_low = camel_to_snake(sname)

        # from_r
        allowed_keys = [fn for ft, fn in fields if field_convertible_from_r(ft, enums, structs)]
        lines.append(f"inline fia::tools::{sname} {s_low}_from_r(SEXP x) {{")
        lines.append(f"    fia::tools::{sname} cfg;")
        lines.append("    if (Rf_isNull(x)) return cfg;")
        lines.append("    Rcpp::List opts = as_config_list(x);")
        if allowed_keys:
            keys_lit = ", ".join([f'"{k}"' for k in allowed_keys])
            lines.append(f'    static const std::set<std::string> kAllowed = {{{keys_lit}}};')
            lines.append(f'    validate_opt_keys(opts, kAllowed, "{sname}");')
        for ft, fn in fields:
            if not field_convertible_from_r(ft, enums, structs):
                continue
            if is_scalar_type(ft):
                lines.append(f'    get_opt(opts, "{fn}", cfg.{fn});')
            elif ft in enums:
                en_low = camel_to_snake(ft)
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) {{')
                lines.append(f'        cfg.{fn} = {en_low}_from_string(Rcpp::as<std::string>(opts["{fn}"]));')
                lines.append("    }")
            elif ft == "Point2f":
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) cfg.{fn} = point2f_from_r(opts["{fn}"]);')
            elif ft == "Rect":
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) cfg.{fn} = rect_from_r(opts["{fn}"]);')
            elif ft == "Pose2D":
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) cfg.{fn} = pose2d_from_r(opts["{fn}"]);')
            elif ft == "std::vector<float>":
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) cfg.{fn} = vec_f32_from_r(opts["{fn}"]);')
            elif ft == "std::vector<int>":
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) cfg.{fn} = vec_int_from_r(opts["{fn}"]);')
            elif ft == "std::vector<Point2f>":
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) cfg.{fn} = points_from_r(opts["{fn}"]);')
            elif ft == "std::array<Point2f,4>":
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) cfg.{fn} = quad4_from_r(opts["{fn}"]);')
            elif ft == "std::array<float,6>":
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) {{')
                lines.append(f'        Rcpp::NumericVector vv(opts["{fn}"]);')
                lines.append('        if (vv.size() != 6) Rcpp::stop("Expected length 6 numeric vector");')
                lines.append(f'        for (int i = 0; i < 6; ++i) cfg.{fn}[static_cast<size_t>(i)] = static_cast<float>(vv[i]);')
                lines.append("    }")
            elif ft == "std::array<std::array<float,3>,3>":
                lines.append(f'    if (opts.containsElementNamed("{fn}") && !Rf_isNull(opts["{fn}"])) {{')
                lines.append(f'        Rcpp::NumericMatrix mm(opts["{fn}"]);')
                lines.append('        if (mm.nrow() != 3 || mm.ncol() != 3) Rcpp::stop("Expected 3x3 numeric matrix");')
                lines.append(f'        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) cfg.{fn}[static_cast<size_t>(r)][static_cast<size_t>(c)] = static_cast<float>(mm(r, c));')
                lines.append("    }")
        if sname in validated_structs:
            lines.append("    std::string _perr;")
            lines.append('    if (!fia::tools::validate(cfg, &_perr)) Rcpp::stop("%s", _perr.c_str());')
        lines.append("    return cfg;")
        lines.append("}")
        lines.append("")

        # to_r
        lines.append(f"inline Rcpp::List {s_low}_to_r(const fia::tools::{sname}& v) {{")
        if sname in columnar_structs:
            lines.append("    Rcpp::List cols;")
            meta_lines = []
            for ft, fn in fields:
                if ft == "std::vector<float>":
                    lines.append(f'    cols["{fn}"] = vec_f32_to_r(v.{fn});')
                elif ft == "std::vector<double>":
                    lines.append(f'    cols["{fn}"] = Rcpp::NumericVector(v.{fn}.begin(), v.{fn}.end());')
                elif ft in ("std::vector<int>", "std::vector<int32_t>", "std::vector<uint8_t>"):
                    lines.append(f'    cols["{fn}"] = Rcpp::IntegerVector(v.{fn}.begin(), v.{fn}.end());')
                elif ft == "std::vector<bool>":
                    lines.append(f'    cols["{fn}"] = vec_bool_to_r(v.{fn});')
                elif ft == "std::vector<std::string>":
                    lines.append(f'    cols["{fn}"] = Rcpp::CharacterVector(v.{fn}.begin(), v.{fn}.end());')
                elif is_scalar_type(ft):
                    meta_lines.append(f'    meta["{fn}"] = v.{fn};')
                elif ft in enums:
                    meta_lines.append(f'    meta["{fn}"] = std::string({camel_to_snake(ft)}_to_string(v.{fn}));')
            lines.append("    Rcpp::List dt = as_data_table(cols);")
            if meta_lines:
                lines.append("    Rcpp::List meta;")
                lines.extend(meta_lines)
                lines.append('    dt.attr("meta") = meta;')
            lines.append("    return dt;")
            lines.append("}")
            lines.append("")
        else:
            lines.append("    Rcpp::List out;")
            for ft, fn in fields:
                if not field_convertible_to_r(ft, enums, structs):
                    continue
                if is_scalar_type(ft):
                    lines.append(f'    out["{fn}"] = v.{fn};')
                elif ft in enums:
                    lines.append(f'    out["{fn}"] = std::string({camel_to_snake(ft)}_to_string(v.{fn}));')
                elif ft == "Point2f":
                    lines.append(f'    out["{fn}"] = point2f_to_r(v.{fn});')
                elif ft == "Rect":
                    lines.append(f'    out["{fn}"] = rect_to_r(v.{fn});')
                elif ft == "Pose2D":
                    lines.append(f'    out["{fn}"] = pose2d_to_r(v.{fn});')
                elif ft == "ImageF32":
                    lines.append(f'    out["{fn}"] = v.{fn}.empty() ? R_NilValue : Rcpp::wrap(wrap_fia_image_f32(fia::ImageF32(v.{fn}), "m"));')
                elif ft == "MaskU8":
                    lines.append(f'    out["{fn}"] = v.{fn}.empty() ? R_NilValue : Rcpp::wrap(wrap_fia_mask(fia::MaskU8(v.{fn})));')
                elif ft == "LabelImageI32":
                    lines.append(f'    out["{fn}"] = v.{fn}.empty() ? R_NilValue : Rcpp::wrap(wrap_fia_labels(fia::LabelImageI32(v.{fn})));')
                elif ft == "std::vector<float>":
                    lines.append(f'    out["{fn}"] = vec_f32_to_r(v.{fn});')
                elif ft == "std::vector<int>":
                    lines.append(f'    out["{fn}"] = Rcpp::IntegerVector(v.{fn}.begin(), v.{fn}.end());')
                elif ft == "std::vector<bool>":
                    lines.append(f'    out["{fn}"] = vec_bool_to_r(v.{fn});')
                elif ft == "std::vector<Point2f>":
                    lines.append(f'    out["{fn}"] = points_to_dt(v.{fn});')
                elif ft == "std::array<Point2f,4>":
                    lines.append(f'    out["{fn}"] = quad4_to_dt(v.{fn});')
                elif ft in structs:
                    lines.append(f'    out["{fn}"] = {camel_to_snake(ft)}_to_r(v.{fn});')
            lines.append(f'    out.attr("class") = Rcpp::CharacterVector::create("fia_{s_low}", "fia_result", "list");')
            lines.append("    return out;")
            lines.append("}")
            lines.append("")

        # Vector -> data.table converter for tabular structs!
        if struct_is_tabular(fields, enums):
            lines.append(f"inline Rcpp::List vec_{s_low}_to_dt(const std::vector<fia::tools::{sname}>& vec) {{")
            lines.append("    const R_xlen_t n = static_cast<R_xlen_t>(vec.size());")
            col_decls = []
            col_fills = []
            col_assigns = []
            for ft, fn in fields:
                if ft == "Rect":
                    for sub in ("x", "y", "width", "height"):
                        cname = f"{fn}_{sub}"
                        col_decls.append(f"    Rcpp::IntegerVector col_{cname}(n);")
                        col_fills.append(f"        col_{cname}[i] = vec[static_cast<size_t>(i)].{fn}.{sub};")
                        col_assigns.append(f'    cols["{cname}"] = col_{cname};')
                elif ft == "bool":
                    col_decls.append(f"    Rcpp::LogicalVector col_{fn}(n);")
                    col_fills.append(f"        col_{fn}[i] = vec[static_cast<size_t>(i)].{fn} ? 1 : 0;")
                    col_assigns.append(f'    cols["{fn}"] = col_{fn};')
                elif ft in ("int", "int32_t", "uint8_t"):
                    col_decls.append(f"    Rcpp::IntegerVector col_{fn}(n);")
                    col_fills.append(f"        col_{fn}[i] = static_cast<int>(vec[static_cast<size_t>(i)].{fn});")
                    col_assigns.append(f'    cols["{fn}"] = col_{fn};')
                elif ft in ("float", "double"):
                    col_decls.append(f"    Rcpp::NumericVector col_{fn}(n);")
                    col_fills.append(f"        col_{fn}[i] = static_cast<double>(vec[static_cast<size_t>(i)].{fn});")
                    col_assigns.append(f'    cols["{fn}"] = col_{fn};')
                elif ft == "std::string":
                    col_decls.append(f"    Rcpp::CharacterVector col_{fn}(n);")
                    col_fills.append(f"        col_{fn}[i] = vec[static_cast<size_t>(i)].{fn};")
                    col_assigns.append(f'    cols["{fn}"] = col_{fn};')
                elif ft in enums:
                    col_decls.append(f"    Rcpp::CharacterVector col_{fn}(n);")
                    col_fills.append(f"        col_{fn}[i] = {camel_to_snake(ft)}_to_string(vec[static_cast<size_t>(i)].{fn});")
                    col_assigns.append(f'    cols["{fn}"] = col_{fn};')
            lines.extend(col_decls)
            lines.append("    for (R_xlen_t i = 0; i < n; ++i) {")
            lines.extend(col_fills)
            lines.append("    }")
            lines.append("    Rcpp::List cols;")
            lines.extend(col_assigns)
            lines.append("    return as_data_table(cols);")
            lines.append("}")
            lines.append("")

    lines.append("} // namespace fia_r")
    return "\n".join(lines) + "\n"


def format_r_default(ptype: str, dval, enums: dict, structs: dict):
    """Map a C++ default argument string into a clean Rcpp C++ default argument."""
    if dval is None:
        return None
    bt = base_type(ptype)
    if ptype.endswith("*"):
        return "R_NilValue"
    if bt in ("bool", "int", "float", "double"):
        v = dval.rstrip("fF")
        return v
    if bt == "std::string":
        return dval if dval.startswith('"') else '""'
    if bt in enums:
        # e.g. ChannelMode::Green -> "green"
        enum_val = dval.split("::")[-1]
        return f'"{camel_to_snake(enum_val)}"'
    if bt in ("Rect", "Point2f", "Pose2D") or bt in structs or bt.startswith("std::vector"):
        return "R_NilValue"
    return None


def map_param(p: dict, enums: dict, structs: dict):
    """Returns (rcpp_param_decl, cpp_prep_lines, cpp_arg_expr) or None if unsupported."""
    t = p["type"]
    name = p["name"]
    dval = p["default"]
    bt = base_type(t)
    is_ptr = t.endswith("*")
    is_nonconst_ref = t.endswith("&") and not t.startswith("const ")
    if is_nonconst_ref:
        return None  # out-ref param -> skip or custom wrap

    r_def = format_r_default(t, dval, enums, structs)
    def_suffix = f" = {r_def}" if r_def is not None else ""

    # Optional pointers (must be const T*)
    if is_ptr:
        if not t.startswith("const "):
            return None
        if bt == "Homography3x3":
            prep = [f"    auto _h_{name} = fia_r::borrow_opt_homography({name});"]
            return (f"SEXP {name} = R_NilValue", prep, f"_h_{name}.ptr()")
        if bt == "GradientField2D":
            return (f"SEXP {name} = R_NilValue", [], f"fia_r::opt_grad_ptr({name})")
        if bt == "MaskU8":
            return (f"SEXP {name} = R_NilValue", [], f"fia_r::opt_mask_ptr({name})")
        if bt == "ImageF32":
            prep = [
                f"    std::unique_ptr<fia_r::ImageF32Borrow> _b_{name};",
                f'    if (!Rf_isNull({name})) _b_{name} = std::make_unique<fia_r::ImageF32Borrow>(fia_r::borrow_image_f32({name}, "{name}"));',
            ]
            return (f"SEXP {name} = R_NilValue", prep, f"(_b_{name} ? &_b_{name}->ref() : nullptr)")
        if bt in structs:
            s_low = camel_to_snake(bt)
            prep = [
                f"    fia::tools::{bt} _opt_{name};",
                f"    const fia::tools::{bt}* _ptr_{name} = nullptr;",
                f"    if (!Rf_isNull({name})) {{ _opt_{name} = fia_r::{s_low}_from_r({name}); _ptr_{name} = &_opt_{name}; }}",
            ]
            return (f"SEXP {name} = R_NilValue", prep, f"_ptr_{name}")
        if bt == "std::array<Point2f,4>":
            prep = [
                f"    std::array<fia::Point2f, 4> _opt_{name};",
                f"    const std::array<fia::Point2f, 4>* _ptr_{name} = nullptr;",
                f"    if (!Rf_isNull({name})) {{ _opt_{name} = fia_r::quad4_from_r({name}); _ptr_{name} = &_opt_{name}; }}",
            ]
            return (f"SEXP {name} = R_NilValue", prep, f"_ptr_{name}")
        return None

    # Value / const ref parameters
    if bt == "ImageView":
        prep = [f'    auto _v_{name} = fia_r::borrow_image_view({name}, "{name}");']
        return (f"SEXP {name}", prep, f"_v_{name}.view")
    if bt == "ImageF32":
        prep = [f'    auto _b_{name} = fia_r::borrow_image_f32({name}, "{name}");']
        return (f"SEXP {name}", prep, f"_b_{name}.ref()")
    if bt == "MaskU8":
        return (f"SEXP {name}", [], f'fia_r::deref_raw_handle<fia::MaskU8>({name}, "fia_mask")')
    if bt == "LabelImageI32":
        return (f"SEXP {name}", [], f'fia_r::deref_raw_handle<fia::LabelImageI32>({name}, "fia_labels")')
    if bt == "GradientField2D":
        return (f"SEXP {name}", [], f'fia_r::deref_raw_handle<fia::tools::GradientField2D>({name}, "fia_grad_field")')
    if bt == "Homography3x3":
        return (f"SEXP {name}", [], f"fia_r::homography_from_r({name})")
    if bt == "bool":
        return (f"bool {name}{def_suffix}", [], name)
    if bt in ("int", "int32_t"):
        return (f"int {name}{def_suffix}", [], name)
    if bt == "float":
        return (f"double {name}{def_suffix}", [], f"static_cast<float>({name})")
    if bt == "double":
        return (f"double {name}{def_suffix}", [], name)
    if bt == "std::string":
        return (f"std::string {name}{def_suffix}", [], name)
    if bt in enums:
        return (f"std::string {name}{def_suffix}", [], f"fia_r::{camel_to_snake(bt)}_from_string({name})")
    if bt == "Point2f":
        return (f"SEXP {name}{def_suffix}", [], f"fia_r::point2f_from_r({name})")
    if bt == "Rect":
        return (f"SEXP {name}{def_suffix}", [], f"fia_r::rect_from_r({name})")
    if bt == "Pose2D":
        return (f"SEXP {name}{def_suffix}", [], f"fia_r::pose2d_from_r({name})")
    if bt == "Roi":
        return (f"SEXP {name}", [], f"fia_r::roi_from_r({name})")
    if bt == "std::vector<Roi>":
        return (f"SEXP {name}", [], f"fia_r::rois_from_r({name})")
    if bt == "std::vector<float>":
        return (f"SEXP {name}{def_suffix}", [], f"fia_r::vec_f32_from_r({name})")
    if bt == "std::vector<int>":
        return (f"SEXP {name}{def_suffix}", [], f"fia_r::vec_int_from_r({name})")
    if bt == "std::vector<Point2f>":
        return (f"SEXP {name}{def_suffix}", [], f"fia_r::points_from_r({name})")
    if bt == "std::array<Point2f,4>":
        return (f"SEXP {name}{def_suffix}", [], f"fia_r::quad4_from_r({name})")
    if bt in structs:
        return (f"SEXP {name}{def_suffix}", [], f"fia_r::{camel_to_snake(bt)}_from_r({name})")
    return None


def map_return(ret_t: str, enums: dict, structs: dict):
    """Returns (rcpp_ret_type, wrap_expr_template_with_{RES}) or None if unsupported."""
    if ret_t == "ImageF32":
        return ("SEXP", 'fia_r::wrap_fia_image_f32(std::move({RES}), "m")')
    if ret_t == "MaskU8":
        return ("SEXP", "fia_r::wrap_fia_mask(std::move({RES}))")
    if ret_t == "LabelImageI32":
        return ("SEXP", "fia_r::wrap_fia_labels(std::move({RES}))")
    if ret_t == "GradientField2D":
        return ("SEXP", 'fia_r::wrap_raw_handle<fia::tools::GradientField2D>(std::move({RES}), "fia_grad_field")')
    if ret_t == "SmartFiducialModel":
        return ("SEXP", 'fia_r::wrap_raw_handle<fia::tools::SmartFiducialModel>(std::move({RES}), "fia_fiducial_model")')
    if ret_t == "Homography3x3":
        return ("Rcpp::NumericMatrix", "fia_r::homography_to_r({RES})")
    if ret_t in ("bool", "int", "float", "double", "std::string"):
        rcpp_t = "double" if ret_t == "float" else ret_t
        return (rcpp_t, "{RES}")
    if ret_t == "Point2f":
        return ("Rcpp::NumericVector", "fia_r::point2f_to_r({RES})")
    if ret_t == "Rect":
        return ("Rcpp::List", "fia_r::rect_to_r({RES})")
    if ret_t == "std::vector<float>":
        return ("Rcpp::NumericVector", "fia_r::vec_f32_to_r({RES})")
    if ret_t == "std::vector<Point2f>":
        return ("Rcpp::List", "fia_r::points_to_dt({RES})")
    if ret_t == "std::vector<Roi>":
        return ("Rcpp::List", "fia_r::rois_to_r({RES})")
    if ret_t == "std::vector<uint8_t>":
        return ("Rcpp::IntegerVector", "Rcpp::IntegerVector({RES}.begin(), {RES}.end())")
    if ret_t in structs:
        return ("Rcpp::List", f"fia_r::{camel_to_snake(ret_t)}_to_r({{RES}})")
    m_vec = re.match(r"^std::vector<(\w+)>$", ret_t)
    if m_vec:
        inner = m_vec.group(1)
        if inner in structs:
            s_low = camel_to_snake(inner)
            if struct_is_tabular(structs[inner], enums):
                return ("Rcpp::List", f"fia_r::vec_{s_low}_to_dt({{RES}})")
            else:
                return ("Rcpp::List", f"([](const auto& v){{ Rcpp::List out(v.size()); for(size_t i=0;i<v.size();++i) out[static_cast<R_xlen_t>(i)] = fia_r::{s_low}_to_r(v[i]); return out; }})({{RES}})")
    return None


LOW_LEVEL_HEADERS = {"snap_engine.hpp"}
LOW_LEVEL_FUNCS = {
    "srgbToLinear01",
    "srgbByteToLinear01",
    "studentTQuantile",
    "grubbsUpperCriticalValue",
    "patchToImage",
    "imageToPatch",
    "interpolateClosedBSpline",
    "sampleBilinear",
    "computeGradientField2D",
    "snapSingleEdgeInPatch",
    "snapCorridorEdgesInPatch",
    "warpImageHomography",
    "warpMaskHomography",
    "warpLabelsHomography",
    "sampleRectifiedQuad",
}


def struct_is_pure_json(fields: list, enums: dict, structs: dict, depth: int = 0) -> bool:
    """True when all fields are JSON-serializable atomics/vectors/points/rects (no dt/image/mask/labels)."""
    if depth > 4:
        return False
    for ft, _ in fields:
        if not field_convertible_to_r(ft, enums, structs):
            continue
        if is_scalar_type(ft) or ft in enums:
            continue
        if ft in ("Point2f", "Rect", "Pose2D", "std::vector<float>", "std::vector<int>", "std::vector<bool>", "std::array<float,6>"):
            continue
        if ft in structs and struct_is_pure_json(structs[ft], enums, structs, depth + 1):
            continue
        return False
    return True


def parse_cpp_field_default(ft: str, raw_def: str, enums: dict):
    """Parse a C++ member initializer string into a native JSON/R default value."""
    if not raw_def:
        return None
    s = raw_def.strip()
    if s in ("{}", ""):
        return None
    if ft == "bool":
        if s == "true":
            return True
        if s == "false":
            return False
    if ft in ("int", "int32_t", "uint8_t"):
        try:
            return int(s)
        except ValueError:
            return None
    if ft in ("float", "double"):
        try:
            return float(s.rstrip("fF"))
        except ValueError:
            return None
    if ft == "std::string":
        if len(s) >= 2 and s[0] == '"' and s[-1] == '"':
            return s[1:-1]
        return ""
    if ft in enums:
        return camel_to_snake(s.split("::")[-1])
    return None


def vec_col_elem_tag(ft: str) -> str:
    if ft in ("std::vector<float>", "std::vector<double>"):
        return "num"
    if ft in ("std::vector<int>", "std::vector<int32_t>", "std::vector<uint8_t>"):
        return "int"
    if ft == "std::vector<bool>":
        return "lgl"
    if ft == "std::vector<std::string>":
        return "chr"
    return "num"


def cpp_type_to_currency_tag(cpp_type: str, enums: dict, structs: dict, expand_struct: bool = False, columnar_structs: set = None) -> str:
    """Map a C++ type string to uniform R-native copy-pasteable syntax (no C++ struct names)."""
    columnar_structs = columnar_structs or set()
    bt = base_type(cpp_type)
    if bt in ("ImageView", "ImageF32", "ImageU8"):
        return "fia_image(1ch)"
    if bt == "MaskU8":
        return "fia_mask"
    if bt == "LabelImageI32":
        return "fia_labels"
    if bt == "GradientField2D":
        return "fia_grad_field"
    if bt == "Homography3x3":
        return "matrix(3x3)<num>"
    if bt == "SmartFiducialModel":
        return "fia_fiducial_model"
    if bt == "Roi":
        return "fia_roi"
    if bt == "std::vector<Roi>":
        return "fia_roi_set"
    if bt in ("float", "double"):
        return "num"
    if bt in ("int", "int32_t", "uint8_t"):
        return "int"
    if bt == "bool":
        return "lgl"
    if bt == "std::string":
        return "chr"
    if bt in enums:
        vals = [f'"{camel_to_snake(v)}"' for v in enums[bt]]
        return "|".join(vals)
    if bt == "Point2f":
        return "c(x,y)<num>"
    if bt == "Rect":
        return "c(x,y,w,h)<int>"
    if bt == "Pose2D":
        return "json(valid<lgl>, cx<num>, cy<num>, angle_deg<num>, px_per_mm<num>)"
    if bt == "std::vector<float>":
        return "vec<num>"
    if bt in ("std::vector<int>", "std::vector<uint8_t>"):
        return "vec<int>"
    if bt == "std::vector<bool>":
        return "vec<lgl>"
    if bt == "std::vector<Point2f>":
        return "dt(x<num>, y<num>)"
    if bt == "std::array<Point2f,4>":
        return "dt(x<num>, y<num>)[4]"
    if bt == "std::array<float,6>":
        return "vec<num>[6]"
    if bt == "std::array<std::array<float,3>,3>":
        return "matrix(3x3)<num>"
    if bt in structs:
        if bt in columnar_structs:
            cols = [f"{fn}<{vec_col_elem_tag(ft)}>" for ft, fn in structs[bt] if ft.startswith("std::vector<")]
            shown = ", ".join(cols[:5]) + (", ..." if len(cols) > 5 else "")
            return f"dt({shown})"
        if expand_struct:
            parts = []
            for ft, fn in structs[bt]:
                if not field_convertible_to_r(ft, enums, structs):
                    continue
                ftag = cpp_type_to_currency_tag(ft, enums, structs, expand_struct=False, columnar_structs=columnar_structs)
                parts.append(f"{fn}<{ftag}>")
            wrapper = "json" if struct_is_pure_json(structs[bt], enums, structs) else "list"
            shown = ", ".join(parts[:8]) + (", ..." if len(parts) > 8 else "")
            return f"{wrapper}({shown})"
        return "json"
    m_vec = re.match(r"^std::vector<(\w+)>$", bt)
    if m_vec and m_vec.group(1) in structs:
        inner = m_vec.group(1)
        if struct_is_tabular(structs[inner], enums):
            cols = []
            for ft, fn in structs[inner]:
                if ft == "Rect":
                    for sub in ("x", "y", "width", "height"):
                        cols.append(f"{fn}_{sub}<int>")
                else:
                    ftag = cpp_type_to_currency_tag(ft, enums, structs, expand_struct=False)
                    cols.append(f"{fn}<{ftag}>")
            shown = ", ".join(cols[:5]) + (", ..." if len(cols) > 5 else "")
            return f"dt({shown})"
        return "list<json>"
    return bt


def get_return_fields(ret_t: str, enums: dict, structs: dict, all_field_docs: dict,
                      columnar_structs: set = None, all_field_param_specs: dict = None) -> list:
    """Return list of {name, type, cpp_type, default, doc, ...} for struct returns or tabular dt returns."""
    columnar_structs = columnar_structs or set()
    all_field_param_specs = all_field_param_specs or {}
    bt = base_type(ret_t)
    if bt in structs:
        if bt in columnar_structs:
            out = []
            for ft, fn in structs[bt]:
                if not ft.startswith("std::vector<"):
                    continue
                raw_def, fdoc = all_field_docs.get((bt, fn), ("", ""))
                out.append({
                    "name": fn,
                    "type": vec_col_elem_tag(ft),
                    "cpp_type": ft,
                    "default": None,
                    "doc": fdoc,
                })
            return out
        out = []
        for ft, fn in structs[bt]:
            if not field_convertible_to_r(ft, enums, structs):
                continue
            raw_def, fdoc = all_field_docs.get((bt, fn), ("", ""))
            f_entry = {
                "name": fn,
                "type": cpp_type_to_currency_tag(ft, enums, structs, expand_struct=False, columnar_structs=columnar_structs),
                "cpp_type": ft,
                "default": parse_cpp_field_default(ft, raw_def, enums),
                "doc": fdoc,
            }
            apply_param_spec(f_entry, all_field_param_specs.get((bt, fn)))
            out.append(f_entry)
        return out
    m_vec = re.match(r"^std::vector<(\w+)>$", bt)
    if m_vec and m_vec.group(1) in structs and struct_is_tabular(structs[m_vec.group(1)], enums):
        inner = m_vec.group(1)
        out = []
        for ft, fn in structs[inner]:
            raw_def, fdoc = all_field_docs.get((inner, fn), ("", ""))
            if ft == "Rect":
                for sub in ("x", "y", "width", "height"):
                    out.append({"name": f"{fn}_{sub}", "type": "int", "cpp_type": "int", "default": 0, "doc": fdoc})
            else:
                out.append({
                    "name": fn,
                    "type": cpp_type_to_currency_tag(ft, enums, structs, expand_struct=False),
                    "cpp_type": ft,
                    "default": parse_cpp_field_default(ft, raw_def, enums),
                    "doc": fdoc,
                })
        return out
    return []


def format_param_default_display(ptype: str, dval, enums: dict, structs: dict):
    if dval is None:
        return None
    r_def = format_r_default(ptype, dval, enums, structs)
    if r_def == "R_NilValue":
        return "NULL"
    if r_def == "true":
        return "TRUE"
    if r_def == "false":
        return "FALSE"
    if r_def is not None:
        return r_def
    return dval


def build_custom_tools_catalog(enums: dict, structs: dict, all_field_docs: dict,
                               all_func_param_specs: dict = None, all_field_param_specs: dict = None) -> list:
    """Curated catalog entries for custom R / wrap_io / wrap_custom / snap_tools workflow tools."""
    all_func_param_specs = all_func_param_specs or {}
    all_field_param_specs = all_field_param_specs or {}

    def entry(r_name, header, doc, params_detailed, return_tag, return_fields=None,
              tool_type="workflow", cpp_name="", source_struct=None):
        # Auto-inherit C++ @param(...) range specs from linked cpp_name function(s) or config/source struct!
        cpp_fns = []
        if cpp_name:
            for part in cpp_name.split("/"):
                bn = part.strip().split("::")[-1].strip()
                if bn:
                    cpp_fns.append(bn)
        cfg_structs = [p["config_struct"] for p in params_detailed if p.get("config_struct")]
        if source_struct:
            cfg_structs.append(source_struct)
        for p in params_detailed:
            spec = None
            for cf in cpp_fns:
                spec = all_func_param_specs.get((cf, p["name"]))
                if spec:
                    break
            if not spec:
                for cs in cfg_structs:
                    spec = all_field_param_specs.get((cs, p["name"]))
                    if spec:
                        break
            if spec:
                apply_param_spec(p, spec)
            if not p.get("doc"):
                for cs in cfg_structs:
                    fd = all_field_docs.get((cs, p["name"]))
                    if fd and fd[1]:
                        p["doc"] = fd[1]
                        break
        sig_parts = []
        for p in params_detailed:
            opt = f" = {p['default']}" if p.get("default") is not None else ("?" if not p.get("required", True) else "")
            sig_parts.append(f"{p['name']}<{p['type']}{opt}>")
        primary_in = params_detailed[0]["type"] if params_detailed else ""
        return {
            "r_name": r_name,
            "cpp_name": cpp_name or r_name,
            "header": header,
            "type": tool_type,
            "doc": doc,
            "return_type": return_tag,
            "return_tag": return_tag,
            "return_fields": return_fields or [],
            "primary_input_type": primary_in,
            "inputs_sig": ", ".join(sig_parts),
            "params": [p["name"] for p in params_detailed],
            "params_detailed": params_detailed,
        }

    pol_tag = '"start_any"|"start_light"|"start_dark"'
    blob_ret_tag = cpp_type_to_currency_tag("BlobSnapResult", enums, structs, expand_struct=True)
    blob_ret_fields = get_return_fields("BlobSnapResult", enums, structs, all_field_docs)
    single_edge_tag = cpp_type_to_currency_tag("SingleEdgeResult", enums, structs, expand_struct=True)
    single_edge_fields = get_return_fields("SingleEdgeResult", enums, structs, all_field_docs)
    corr_edge_tag = cpp_type_to_currency_tag("CorridorEdgeResult", enums, structs, expand_struct=True)
    corr_edge_fields = get_return_fields("CorridorEdgeResult", enums, structs, all_field_docs)
    four_edge_tag = cpp_type_to_currency_tag("FourSideEdgeResult", enums, structs, expand_struct=True)
    four_edge_fields = get_return_fields("FourSideEdgeResult", enums, structs, all_field_docs)

    return [
        entry(
            "fia_read_image", "io",
            "Read a PNG, JPEG, or 32-bit float TIFF directly into C++ memory (color images auto-split into r, g, b channels; grayscale loads as m).",
            [{"name": "path", "type": "chr", "default": None, "required": True, "doc": "Path to PNG, JPEG, or TIFF image file"},
             {"name": "dtype", "type": '"f32"|"u8"', "default": '"f32"', "required": False, "doc": "In-memory pixel storage dtype: f32 (float32, default) or u8 (compact 8-bit)"}],
            "fia_image",
            [{"name": "r", "type": "fia_image(1ch)", "doc": "Red channel (color images)"},
             {"name": "g", "type": "fia_image(1ch)", "doc": "Green channel (color images)"},
             {"name": "b", "type": "fia_image(1ch)", "doc": "Blue channel (color images)"},
             {"name": "m", "type": "fia_image(1ch)", "doc": "Mono channel (grayscale images)"}],
            cpp_name="wrap_io::fia_read_image",
        ),
        entry(
            "fia_write_image", "io",
            "Write a fia_image, fia_mask, or fia_labels directly from C++ memory to lossless PNG or exact 32-bit TIFF (format inferred from file extension).",
            [{"name": "x", "type": "fia_image|fia_mask|fia_labels", "default": None, "required": True},
             {"name": "path", "type": "chr", "default": None, "required": True, "doc": "Output file path (.png or .tif/.tiff)"},
             {"name": "auto_contrast", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE rescales float32 images to 0..255 when saving as 8-bit PNG; ignored for lossless TIFF"}],
            "chr",
            cpp_name="wrap_io::fia_write_image",
        ),
        entry(
            "fia_combine", "io",
            "Combine multiple single-channel fia_image objects into one named multi-channel fia_image (e.g. r, g, b).",
            [{"name": "...", "type": "fia_image(1ch)", "default": None, "required": True}],
            "fia_image",
        ),
        # --- Homography & Warping (Native 3x3 Numeric Matrix) ---
        entry(
            "fia_homography_from_4pts", "geometry.hpp",
            "Solve a 3x3 projective homography matrix mapping 4 source points to 4 destination points (DLT).",
            [{"name": "src_pts", "type": "dt(x<num>, y<num>)[4]", "default": None, "required": True},
             {"name": "dst_pts", "type": "dt(x<num>, y<num>)[4]", "default": None, "required": True}],
            "matrix(3x3)<num>",
            cpp_name="fia::tools::Homography3x3::solveFrom4Points",
        ),
        entry(
            "fia_homography_from_quad", "geometry.hpp",
            "Build a 3x3 output-to-quad homography matrix mapping [0..out_w-1, 0..out_h-1] to raw quad [TL, TR, BL, BR].",
            [{"name": "quad", "type": "dt(x<num>, y<num>)[4]", "default": None, "required": True},
             {"name": "out_w", "type": "int", "default": "0", "required": False},
             {"name": "out_h", "type": "int", "default": "0", "required": False}],
            "matrix(3x3)<num>",
            cpp_name="fia::tools::Homography3x3::fromOutputToQuad",
        ),
        entry(
            "fia_apply_homography", "geometry.hpp",
            "Apply a 3x3 homography matrix to warp a fia_image (1ch/RGB), fia_mask, or fia_labels, or map points/ROIs.",
            [{"name": "x", "type": "fia_image|fia_mask|fia_labels|c(x,y)<num>|dt(x<num>, y<num>)|fia_roi", "default": None, "required": True},
             {"name": "H", "type": "matrix(3x3)<num>", "default": None, "required": True},
             {"name": "out_w", "type": "int", "default": "NULL", "required": False},
             {"name": "out_h", "type": "int", "default": "NULL", "required": False},
             {"name": "fill_value", "type": "num", "default": "0", "required": False}],
            "<same currency as x>",
            cpp_name="fia::tools::warpImageHomography",
        ),
        entry(
            "fia_homography_map", "geometry.hpp",
            "Map one point c(x,y)<num> or a table dt(x<num>, y<num>) through a 3x3 homography matrix.",
            [{"name": "H", "type": "matrix(3x3)<num>", "default": None, "required": True},
             {"name": "pts", "type": "c(x,y)<num>|dt(x<num>, y<num>)", "default": None, "required": True}],
            "c(x,y)<num>|dt(x<num>, y<num>)",
            cpp_name="fia::tools::Homography3x3::map",
        ),
        # --- ROI & Region Measurement ---
        entry(
            "fia_measure_regions", "roi.hpp",
            "Measure shape, intensity, moment, and custom R features per labeled region (multi-threaded in C++).",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "region", "type": "fia_labels|fia_mask|fia_roi_set", "default": None, "required": True, "doc": "Label map, binary mask, or ROI set defining regions to measure"},
             {"name": "features", "type": "fia_features", "default": "NULL", "required": False},
             {"name": "threads", "type": "int", "default": "0", "required": False, "doc": "Worker thread count (0 = auto; 1 = single-threaded)"}],
            "dt(label_id<int>, area<int>, perimeter<num>, centroid_x<num>, centroid_y<num>, ...)",
            [{"name": "label_id", "type": "int", "doc": "Region ID"},
             {"name": "area", "type": "int", "doc": "Pixel count"},
             {"name": "perimeter", "type": "num", "doc": "Boundary perimeter"},
             {"name": "centroid_x", "type": "num", "doc": "X centroid (px)"},
             {"name": "centroid_y", "type": "num", "doc": "Y centroid (px)"},
             {"name": "circularity", "type": "num", "doc": "4*pi*area/perimeter^2"},
             {"name": "solidity", "type": "num", "doc": "area / convex_hull_area"}],
            cpp_name="fia::tools::measureRegions",
        ),
        entry(
            "fia_measure_mean", "roi.hpp",
            "Compute mean intensity inside a mask/ROI (or whole image when region is NULL).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "region", "type": "fia_mask|fia_labels|fia_roi|NULL", "default": "NULL", "required": False}],
            "num",
            cpp_name="fia::tools::computeRegionMean",
        ),
        entry(
            "fia_measure_sum", "roi.hpp",
            "Compute sum of intensities inside a mask/ROI (or whole image when region is NULL).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "region", "type": "fia_mask|fia_labels|fia_roi|NULL", "default": "NULL", "required": False}],
            "num",
            cpp_name="fia::tools::computeRegionSum",
        ),
        entry(
            "fia_measure_median", "roi.hpp",
            "Compute median intensity inside a mask/ROI (or whole image when region is NULL).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "region", "type": "fia_mask|fia_labels|fia_roi|NULL", "default": "NULL", "required": False}],
            "num",
            cpp_name="fia::tools::computeRegionMedian",
        ),
        entry(
            "fia_measure_focus", "color.hpp",
            "Measure exposure-invariant, noise-guarded optical focus within a region (or auto non-background foreground when NULL).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True,
              "doc": "Single-channel image to evaluate for optical sharpness"},
             {"name": "region", "type": "fia_mask|fia_labels|fia_roi|fia_roi_set|fia_blob_snap_result|NULL", "default": "NULL", "required": False,
              "label": "Evaluation Region",
              "doc": "Optional mask, labels, ROI, or fia_blob_snap_result restricting focus evaluation (NULL auto-evaluates non-background foreground pixels)"},
             {"name": "noise_region", "type": "fia_mask|fia_labels|fia_roi|fia_roi_set|NULL", "default": "NULL", "required": False,
              "label": "Noise Reference Region",
              "doc": "Optional mask, labels, or ROI marking flat background for gradient noise estimation (NULL auto-samples the lowest 5% paraboloid rolling-ball background)"},
             {"name": "noise_radius", "type": "num", "default": "1.5", "required": False},
             {"name": "min_snr", "type": "num", "default": "2.5", "required": False}],
            "fia_focus_result",
            [{"name": "focus", "type": "num", "doc": "Contrast-normalized bandpass gradient RMS around background mode (1/px; higher = sharper)"},
             {"name": "snr", "type": "num", "doc": "Top-edge gradient SNR relative to background noise floor"},
             {"name": "low_signal", "type": "lgl", "doc": "TRUE when signal is too weak or noisy (snr < min_snr or < 32 pixels) to trust focus"}],
            cpp_name="fia::tools::measureFocus",
        ),
        # --- Unified Polymorphic Mask & Label Operations (fia_mask_*) ---
        entry(
            "fia_mask_erode", "morphology.hpp",
            "Morphological erosion on a binary fia_mask or per-label fia_labels (preserves input class).",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "radius", "type": "int", "default": "1", "required": False},
             {"name": "shape", "type": '"disk"|"box"|"cross"', "default": '"disk"', "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::erodeMask / erodeLabels",
        ),
        entry(
            "fia_mask_dilate", "morphology.hpp",
            "Morphological dilation on fia_mask or non-overlapping Voronoi dilation on fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "radius", "type": "int", "default": "1", "required": False},
             {"name": "shape", "type": '"disk"|"box"|"cross"', "default": '"disk"', "required": False},
             {"name": "restrict_mask", "type": "fia_mask|fia_labels|NULL", "default": "NULL", "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::dilateMask / dilateLabelsShape",
        ),
        entry(
            "fia_mask_open", "morphology.hpp",
            "Morphological opening (erode then dilate) on fia_mask or per-label fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "radius", "type": "int", "default": "1", "required": False},
             {"name": "shape", "type": '"disk"|"box"|"cross"', "default": '"disk"', "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::morphOpenMask / morphOpenLabels",
        ),
        entry(
            "fia_mask_close", "morphology.hpp",
            "Morphological closing (dilate then erode) on fia_mask or per-label fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "radius", "type": "int", "default": "1", "required": False},
             {"name": "shape", "type": '"disk"|"box"|"cross"', "default": '"disk"', "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::morphCloseMask / morphCloseLabels",
        ),
        entry(
            "fia_mask_gradient", "morphology.hpp",
            "Morphological gradient (boundary ring) on fia_mask or label-ID-preserving fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "radius", "type": "int", "default": "1", "required": False},
             {"name": "shape", "type": '"disk"|"box"|"cross"', "default": '"disk"', "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::morphGradientMask / morphGradientLabels",
        ),
        entry(
            "fia_mask_top_hat", "morphology.hpp",
            "Morphological top-hat (x - open(x)) on fia_mask or fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "radius", "type": "int", "default": "3", "required": False},
             {"name": "shape", "type": '"disk"|"box"|"cross"', "default": '"disk"', "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::topHatMask / topHatLabels",
        ),
        entry(
            "fia_mask_black_hat", "morphology.hpp",
            "Morphological black-hat (close(x) - x) on fia_mask or fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "radius", "type": "int", "default": "3", "required": False},
             {"name": "shape", "type": '"disk"|"box"|"cross"', "default": '"disk"', "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::blackHatMask / blackHatLabels",
        ),
        entry(
            "fia_mask_fill_holes", "morphology.hpp",
            "Fill all enclosed interior holes in a fia_mask or fia_labels (preserving enclosing label IDs).",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::fillHolesMask / fillHolesLabels",
        ),
        entry(
            "fia_mask_clear_border", "morphology.hpp",
            "Remove border-touching foreground components or label IDs from a fia_mask or fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "eight_connected", "type": "lgl", "default": "TRUE", "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::clearBorderMask / clearBorderLabels",
        ),
        entry(
            "fia_mask_remove_small_objects", "morphology.hpp",
            "Remove foreground objects or label IDs with pixel area < min_area.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "min_area", "type": "int", "default": "20", "required": False},
             {"name": "eight_connected", "type": "lgl", "default": "TRUE", "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::removeSmallObjectsMask / removeSmallObjectsLabels",
        ),
        entry(
            "fia_mask_remove_small_holes", "morphology.hpp",
            "Fill enclosed holes with area <= max_hole_area in a fia_mask or fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "max_hole_area", "type": "int", "default": "20", "required": False}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::removeSmallHolesMask / removeSmallHolesLabels",
        ),
        entry(
            "fia_mask_and", "morphology.hpp",
            "Pixelwise intersection / clipping (a & b) on fia_mask or fia_labels (preserves class of a).",
            [{"name": "a", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "b", "type": "fia_mask|fia_labels", "default": None, "required": True}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::maskAnd / labelsAndMask",
        ),
        entry(
            "fia_mask_or", "morphology.hpp",
            "Pixelwise union (a | b) on fia_mask or fia_labels (preserves class of a).",
            [{"name": "a", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "b", "type": "fia_mask|fia_labels", "default": None, "required": True}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::maskOr / labelsOrLabels",
        ),
        entry(
            "fia_mask_xor", "morphology.hpp",
            "Pixelwise symmetric difference (a ^ b) on fia_mask or fia_labels.",
            [{"name": "a", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "b", "type": "fia_mask|fia_labels", "default": None, "required": True}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::maskXor / labelsXorLabels",
        ),
        entry(
            "fia_mask_subtract", "morphology.hpp",
            "Pixelwise set difference (a & !b) removing b from a (preserves class and label IDs of a).",
            [{"name": "a", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "b", "type": "fia_mask|fia_labels", "default": None, "required": True}],
            "fia_mask|fia_labels",
            cpp_name="fia::tools::maskSubtract / labelsSubtractMask",
        ),
        entry(
            "fia_mask_not", "morphology.hpp",
            "Pixelwise logical inversion (!x) returning a binary fia_mask.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True}],
            "fia_mask",
            cpp_name="fia::tools::maskNot",
        ),
        entry(
            "fia_mask_distance_transform", "morphology.hpp",
            "Exact 2D Euclidean distance transform of a fia_mask or per-label fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True}],
            "fia_image(1ch)",
            cpp_name="fia::tools::distanceTransformMask / distanceTransformLabels",
        ),
        entry(
            "fia_mask_connected", "morphology.hpp",
            "Label connected foreground components into sequential integer IDs 1..K (fia_labels).",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "eight_connected", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "min_area", "type": "int", "default": "1", "required": False}],
            "fia_labels",
            cpp_name="fia::tools::labelConnectedComponents",
        ),
        entry(
            "fia_mask_watershed_distance", "morphology.hpp",
            "Distance-transform seeded Meyer watershed splitting touching objects into fia_labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "min_peak_distance", "type": "int", "default": "5", "required": False},
             {"name": "min_peak_height", "type": "num", "default": "2", "required": False},
             {"name": "eight_connected", "type": "lgl", "default": "TRUE", "required": False}],
            "fia_labels",
            cpp_name="fia::tools::watershedDistanceLabels",
        ),
        entry(
            "fia_mask_watershed_seeded", "morphology.hpp",
            "Marker-seeded Meyer watershed flooding foreground x from seed labels.",
            [{"name": "x", "type": "fia_mask|fia_labels", "default": None, "required": True},
             {"name": "seeds", "type": "fia_labels|fia_mask", "default": None, "required": True},
             {"name": "elevation", "type": "fia_image(1ch)|NULL", "default": "NULL", "required": False},
             {"name": "invert_elevation", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "eight_connected", "type": "lgl", "default": "TRUE", "required": False}],
            "fia_labels",
            cpp_name="fia::tools::watershedSeededLabels",
        ),
        entry(
            "fia_mask_filter", "morphology.hpp",
            "Retain only selected integer label IDs from a fia_labels map.",
            [{"name": "x", "type": "fia_labels", "default": None, "required": True},
             {"name": "keep_ids", "type": "vec<int>", "default": None, "required": True},
             {"name": "relabel", "type": "lgl", "default": "FALSE", "required": False}],
            "fia_labels",
            cpp_name="fia::tools::filterLabels",
        ),
        entry(
            "fia_mask_relabel", "morphology.hpp",
            "Relabel a fia_labels sequentially 1..K (or label connected components of a fia_mask).",
            [{"name": "x", "type": "fia_labels|fia_mask", "default": None, "required": True}],
            "fia_labels",
            cpp_name="fia::tools::relabelSequential",
        ),
        entry(
            "fia_mask_to_binary", "morphology.hpp",
            "Convert a fia_labels (all labels or one label_id) to a binary fia_mask.",
            [{"name": "x", "type": "fia_labels|fia_mask", "default": None, "required": True},
             {"name": "label_id", "type": "int", "default": "0", "required": False}],
            "fia_mask",
            cpp_name="fia::tools::labelsToMask",
        ),
        entry(
            "fia_mask_to_rois", "roi.hpp",
            "Trace outer vector polygon ROIs from a fia_labels or fia_mask into a fia_roi_set.",
            [{"name": "x", "type": "fia_labels|fia_mask", "default": None, "required": True},
             {"name": "simplify", "type": "lgl", "default": "TRUE", "required": False}],
            "fia_roi_set",
            cpp_name="fia::tools::labelsToRois",
        ),
        entry(
            "fia_mask_pixels", "roi.hpp",
            "Extract raw foreground pixel values inside a fia_mask, fia_labels, or fia_roi.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "x", "type": "fia_mask|fia_labels|fia_roi|fia_roi_set", "default": None, "required": True},
             {"name": "label_id", "type": "int", "default": "0", "required": False}],
            "vec<num>",
            cpp_name="fia::tools::extractMaskPixels / extractMaskedPixels",
        ),
        entry(
            "fia_mask_from_matrix", "io",
            "Create a binary fia_mask from an R numeric/logical matrix (> 0 becomes 1).",
            [{"name": "mat", "type": "matrix<num>", "default": None, "required": True}],
            "fia_mask",
            cpp_name="wrap_io::fia_mask_from_matrix",
        ),
        entry(
            "fia_mask_labels_from_matrix", "io",
            "Create an integer fia_labels map from an R integer matrix (0 = bg, 1..N = IDs).",
            [{"name": "mat", "type": "matrix<int>", "default": None, "required": True}],
            "fia_labels",
            cpp_name="wrap_io::fia_mask_labels_from_matrix",
        ),
        # --- Native C++17 Grayscale & Multi-Channel Image Math (fia_math_*) ---
        entry(
            "fia_math_add", "math.hpp",
            "Pixelwise image addition (img + b) with a scalar or another fia_image (1ch or RGB).",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "b", "type": "num|fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathAddScalar / mathAddImage",
        ),
        entry(
            "fia_math_subtract", "math.hpp",
            "Pixelwise image subtraction (img - b) with a scalar or another fia_image.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "b", "type": "num|fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathSubtractScalar / mathSubtractImage",
        ),
        entry(
            "fia_math_multiply", "math.hpp",
            "Pixelwise image multiplication (img * b) with a scalar or another fia_image.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "b", "type": "num|fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathMultiplyScalar / mathMultiplyImage",
        ),
        entry(
            "fia_math_divide", "math.hpp",
            "Pixelwise safe image division (img / b) substituting div_zero where b == 0.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "b", "type": "num|fia_image", "default": None, "required": True},
             {"name": "div_zero", "type": "num", "default": "0", "required": False}],
            "fia_image",
            cpp_name="fia::tools::mathDivideScalar / mathDivideImage",
        ),
        entry(
            "fia_math_min", "math.hpp",
            "Pixelwise minimum min(img, b) against a scalar or another fia_image.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "b", "type": "num|fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathMinScalar / mathMinImage",
        ),
        entry(
            "fia_math_max", "math.hpp",
            "Pixelwise maximum max(img, b) against a scalar or another fia_image.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "b", "type": "num|fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathMaxScalar / mathMaxImage",
        ),
        entry(
            "fia_math_average", "math.hpp",
            "Pixelwise average 0.5 * (img + b) with a scalar or another fia_image.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "b", "type": "num|fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathAverageScalar / mathAverageImage",
        ),
        entry(
            "fia_math_difference", "math.hpp",
            "Pixelwise absolute difference |img - b| with a scalar or another fia_image.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "b", "type": "num|fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathDifferenceScalar / mathDifferenceImage",
        ),
        entry(
            "fia_math_clamp", "math.hpp",
            "Clamp pixel values of img into [lo, hi].",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "lo", "type": "num", "default": None, "required": True},
             {"name": "hi", "type": "num", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathClamp",
        ),
        entry(
            "fia_math_abs", "math.hpp",
            "Pixelwise absolute value |img|.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathAbs",
        ),
        entry(
            "fia_math_gamma", "math.hpp",
            "Pixelwise gamma transform (defaults to [0, 255] for 8-bit, [0, 65535] for 16-bit, or [min, max] for float32).",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "gamma", "type": "num", "default": None, "required": True},
             {"name": "min_val", "type": "num", "default": "NULL", "required": False},
             {"name": "max_val", "type": "num", "default": "NULL", "required": False}],
            "fia_image",
            cpp_name="fia::tools::mathGamma",
        ),
        entry(
            "fia_math_exp", "math.hpp",
            "Pixelwise exponential exp(img).",
            [{"name": "img", "type": "fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathExp",
        ),
        entry(
            "fia_math_log", "math.hpp",
            "Pixelwise natural logarithm log(max(img, eps)).",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "eps", "type": "num", "default": "0", "required": False}],
            "fia_image",
            cpp_name="fia::tools::mathLog",
        ),
        entry(
            "fia_math_square", "math.hpp",
            "Pixelwise square (img^2).",
            [{"name": "img", "type": "fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathSquare",
        ),
        entry(
            "fia_math_sqrt", "math.hpp",
            "Pixelwise square root sqrt(max(img, 0)).",
            [{"name": "img", "type": "fia_image", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathSqrt",
        ),
        entry(
            "fia_math_reciprocal", "math.hpp",
            "Pixelwise safe reciprocal (1 / img) substituting div_zero where img == 0.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "div_zero", "type": "num", "default": "0", "required": False}],
            "fia_image",
            cpp_name="fia::tools::mathReciprocal",
        ),
        entry(
            "fia_math_pow", "math.hpp",
            "Pixelwise power (img^exponent).",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "exponent", "type": "num", "default": None, "required": True}],
            "fia_image",
            cpp_name="fia::tools::mathPow",
        ),
        entry(
            "fia_math_set", "math.hpp",
            "Set pixel values everywhere (mask = NULL) or inside/outside a fia_mask, fia_labels, or fia_roi to a scalar or image.",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "value", "type": "num|fia_image", "default": None, "required": True},
             {"name": "mask", "type": "fia_mask|fia_labels|fia_roi|fia_roi_set|NULL", "default": "NULL", "required": False},
             {"name": "invert", "type": "lgl", "default": "FALSE", "required": False}],
            "fia_image",
            cpp_name="fia::tools::mathSetScalar / mathSetImage",
        ),
        entry(
            "fia_math_adjust", "math.hpp",
            "Affine intensity remapping [old_min, old_max] -> [new_min, new_max] with optional gamma and clipping (type-aware defaults).",
            [{"name": "img", "type": "fia_image", "default": None, "required": True},
             {"name": "old_min", "type": "num", "default": "NULL", "required": False},
             {"name": "old_max", "type": "num", "default": "NULL", "required": False},
             {"name": "new_min", "type": "num", "default": "0", "required": False},
             {"name": "new_max", "type": "num", "default": "255", "required": False},
             {"name": "gamma", "type": "num", "default": "1", "required": False},
             {"name": "clip", "type": "lgl", "default": "FALSE", "required": False}],
            "fia_image",
            cpp_name="fia::tools::mathAdjust",
        ),
        # --- Weighted Mean Background Filter & TIE Phase Retrieval ---
        entry(
            "fia_filter_weighted_mean", "background.hpp",
            "Variance-weighted (or mask-weighted) Gaussian background subtraction, division flat-fielding, and local SNR thresholding.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "operation", "type": '"subtract"|"background"|"divide"|"threshold"|"subtract_and_threshold"|"divide_and_threshold"', "default": '"subtract"', "required": False},
             {"name": "mean_radius", "type": "num", "default": "50", "required": False},
             {"name": "var_radius", "type": "num", "default": "2", "required": False},
             {"name": "sub_scale", "type": "num", "default": "2", "required": False},
             {"name": "thresh_scale", "type": "num", "default": "0.75", "required": False},
             {"name": "nominal", "type": "num", "default": "0", "required": False},
             {"name": "threshold_sigma", "type": "num", "default": "0", "required": False},
             {"name": "darkfield", "type": "num", "default": "0", "required": False},
             {"name": "mean_outer_radius", "type": "num", "default": "0", "required": False},
             {"name": "filter_sd_zeros", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "mask", "type": "fia_mask|fia_labels|fia_image(1ch)|NULL", "default": "NULL", "required": False},
             {"name": "invert_mask", "type": "lgl", "default": "FALSE", "required": False, "doc": "TRUE treats mask > 0 as background (weight = 1); FALSE treats mask > 0 as foreground objects (weight = 1e-7)"},
             {"name": "flat_field", "type": "fia_image(1ch)|NULL", "default": "NULL", "required": False}],
            "list(image<fia_image(1ch)>, background<fia_image(1ch)>, snr<fia_image(1ch)>, mask<fia_mask>, var_weights<fia_image(1ch)>)",
            [{"name": "image", "type": "fia_image(1ch)", "doc": "Corrected image (or background)"},
             {"name": "background", "type": "fia_image(1ch)", "doc": "Estimated weighted Gaussian background"},
             {"name": "snr", "type": "fia_image(1ch)", "doc": "Local signal-to-noise ratio image"},
             {"name": "mask", "type": "fia_mask", "doc": "Binary foreground mask"},
             {"name": "var_weights", "type": "fia_image(1ch)", "doc": "Continuous variance (or custom) background weights"}],
            cpp_name="fia::tools::weightedMeanFilter",
        ),
        entry(
            "fia_filter_tie_phase", "tie.hpp",
            "Boundary-artifact-free mirror-FFT Transport of Intensity Equation (TIE) quantitative phase retrieval (2- or 3-plane).",
            [{"name": "lo", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "hi", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "mid", "type": "fia_image(1ch)|NULL", "default": "NULL", "required": False},
             {"name": "simple", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "dz_um", "type": "num", "default": "3", "required": False},
             {"name": "pixel_size_um", "type": "num", "default": "6.45", "required": False},
             {"name": "magnification", "type": "num", "default": "20", "required": False},
             {"name": "wavelength_nm", "type": "num", "default": "600", "required": False},
             {"name": "cutoff_px", "type": "num", "default": "250", "required": False},
             {"name": "bg_method", "type": '"combo_weighted"|"none"|"rolling_ball"|"rbf_weighted"|"var_weighted"', "default": '"combo_weighted"', "required": False},
             {"name": "rbf_radius", "type": "num", "default": "5", "required": False},
             {"name": "rbf_paraboloid", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "rbf_presmooth", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "rbf_percentile", "type": "num", "default": "0.5", "required": False},
             {"name": "var_radius", "type": "num", "default": "4", "required": False},
             {"name": "var_sigma", "type": "num", "default": "1", "required": False},
             {"name": "filter_sd_zeros", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "decay_radius", "type": "num", "default": "5", "required": False},
             {"name": "decay_power", "type": "num", "default": "3.5", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "TieConfig"}],
            "list(phase<fia_image(1ch)>, background<fia_image(1ch)>, bg_mask<fia_mask>, var_weights<fia_image(1ch)>, var_mask<fia_mask>, rbf_mask<fia_mask>)",
            [{"name": "phase", "type": "fia_image(1ch)", "doc": "Retrieved optical phase shift (radians)"},
             {"name": "background", "type": "fia_image(1ch)", "doc": "Estimated phase background (when bg_method != none)"},
             {"name": "bg_mask", "type": "fia_mask", "doc": "Final combined background weight mask (weighted bg_methods)"},
             {"name": "var_weights", "type": "fia_image(1ch)", "doc": "Continuous variance weights on hi (var_weighted / combo_weighted)"},
             {"name": "var_mask", "type": "fia_mask", "doc": "Opened variance-only background mask (var_weighted / combo_weighted)"},
             {"name": "rbf_mask", "type": "fia_mask", "doc": "RBF-percentile-only background mask (rbf_weighted / combo_weighted)"}],
            cpp_name="fia::tools::computeTiePhase",
        ),
        # --- Radon & Symmetry Alignment ---
        entry(
            "fia_radon_transform", "radon.hpp",
            "Compute a 2D or Annular Radon sinogram around center (optionally restricted to [r_min, r_max] and mask).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True, "doc": "Single-channel input image to project into Radon (angle, rho) space"},
             {"name": "center", "type": "c(x,y)<num>", "default": "NULL", "required": False},
             {"name": "angle_start_deg", "type": "num", "default": "0", "required": False},
             {"name": "angle_end_deg", "type": "num", "default": "180", "required": False},
             {"name": "angle_step_deg", "type": "num", "default": "1", "required": False, "min": 0.25, "max": 45, "step": 0.25},
             {"name": "rho_min", "type": "num", "default": "-40", "required": False},
             {"name": "rho_max", "type": "num", "default": "40", "required": False},
             {"name": "rho_step", "type": "num", "default": "1", "required": False, "min": 0.25, "max": 20, "step": 0.25},
             {"name": "r_min", "type": "num", "default": "0", "required": False, "min": 0, "max": 2000, "step": 1},
             {"name": "r_max", "type": "num", "default": "0", "required": False, "min": 0, "max": 4000, "step": 1},
             {"name": "sample_step_px", "type": "num", "default": "1", "required": False, "min": 0.5, "max": 10, "step": 0.5},
             {"name": "reduction", "type": '"mean"|"sum"|"trimmed_mean"|"median"', "default": '"mean"', "required": False},
             {"name": "mask", "type": "fia_mask|NULL", "default": "NULL", "required": False}],
            "fia_radon_result",
            [{"name": "sinogram", "type": "fia_image(1ch)", "doc": "Radon sinogram (x = angle, y = rho)"},
             {"name": "sample_counts", "type": "fia_image(1ch)", "doc": "Valid sample count per (angle, rho)"}],
            cpp_name="fia::tools::radonTransform",
        ),
        entry(
            "fia_radon_edge_transform", "radon.hpp",
            "Exposure-invariant directional normal-gradient Annular Radon sinogram (auto-adapting soft saturation).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True, "doc": "Single-channel image whose directional normal gradients are projected into Radon space"},
             {"name": "center", "type": "c(x,y)<num>", "default": "NULL", "required": False},
             {"name": "angle_start_deg", "type": "num", "default": "0", "required": False},
             {"name": "angle_end_deg", "type": "num", "default": "180", "required": False},
             {"name": "angle_step_deg", "type": "num", "default": "1", "required": False, "min": 0.25, "max": 45, "step": 0.25},
             {"name": "rho_min", "type": "num", "default": "-40", "required": False},
             {"name": "rho_max", "type": "num", "default": "40", "required": False},
             {"name": "rho_step", "type": "num", "default": "1", "required": False, "min": 0.25, "max": 20, "step": 0.25},
             {"name": "r_min", "type": "num", "default": "0", "required": False, "min": 0, "max": 2000, "step": 1},
             {"name": "r_max", "type": "num", "default": "0", "required": False, "min": 0, "max": 4000, "step": 1},
             {"name": "sample_step_px", "type": "num", "default": "1", "required": False, "min": 0.5, "max": 10, "step": 0.5},
             {"name": "grad_sigma", "type": "num", "default": "1.2", "required": False, "min": 0.2, "max": 10, "step": 0.1},
             {"name": "edge_saturation", "type": "num", "default": "0", "required": False, "min": 0, "max": 200, "step": 1},
             {"name": "signed_grad", "type": "lgl", "default": "FALSE", "required": False},
             {"name": "mask", "type": "fia_mask|NULL", "default": "NULL", "required": False}],
            "fia_radon_result",
            [{"name": "sinogram", "type": "fia_image(1ch)", "doc": "Edge Radon sinogram"}],
            cpp_name="fia::tools::radonEdgeTransform",
        ),
        entry(
            "fia_radon_matched_filter", "radon.hpp",
            "Apply a 1D strip or dual-edge matched filter along the rho axis of every angle column in a Radon sinogram.",
            [{"name": "sinogram", "type": "fia_image(1ch)", "default": None, "required": True, "doc": "Input 1-channel Radon sinogram or fia_radon_result object"},
             {"name": "rho_step", "type": "num", "default": "NULL", "required": False, "min": 0.25, "max": 20, "step": 0.25},
             {"name": "width_px", "type": "num", "default": "40", "required": False, "min": 1, "max": 300, "step": 1},
             {"name": "kernel", "type": '"boxcar_core"|"boxcar_contrast"|"dual_edge_pair"', "default": '"boxcar_core"', "required": False},
             {"name": "margin_px", "type": "num", "default": "2.5", "required": False, "min": 0, "max": 50, "step": 0.5},
             {"name": "flank_px", "type": "num", "default": "8", "required": False, "min": 0, "max": 100, "step": 1}],
            "fia_image(1ch)",
            [],
            cpp_name="fia::tools::radonMatchedFilter",
        ),
        entry(
            "fia_align_radial_dividers", "radon.hpp",
            "Exposure-invariant 3-DOF Annular Radon + concurrency + dihedral-symmetry solver for N concurrent finite-width radial dividers.",
            [{"name": "wall_evidence", "type": "fia_wall_evidence_result|fia_image(1ch)", "default": None, "required": True,
              "doc": "Smooth autofluorescent wall-evidence map (pass wall_ev directly to auto-inherit its search annulus [r_in, r_out], or pass wall_ev$wall_map)"},
             {"name": "raw_img", "type": "fia_image(1ch)|NULL", "default": "NULL", "required": False,
              "doc": "Optional raw fluorescence image used to score exposure-invariant parallel wall-face edges at +/- divider_width/2"},
             {"name": "center_prior", "type": "fia_blob_snap_result|c(x,y)", "default": None, "required": True,
              "doc": "Detected tube circle (fia_snap_circle result) supplying the heat-block hole center and reference radius R"},
             {"name": "n_lines", "type": "int", "default": "3L", "required": False, "min": 1, "max": 12, "step": 1, "strict_min": True},
             {"name": "divider_width_frac", "type": "num", "default": "0.20", "required": False, "min": 0.02, "max": 0.6, "step": 0.01, "strict_min": True,
              "label": "Divider Width (frac R)",
              "doc": "Physical parallel divider wall thickness expressed as a fraction of detected tube radius R (magnification-agnostic; ~0.20 for 6-well tubes). Override in pixels via opts = list(divider_width = ...)."},
             {"name": "max_shift_frac", "type": "num", "default": "0.06", "required": False, "min": 0.0, "max": 0.3, "step": 0.01, "strict_min": True,
              "label": "Max Center Shift (frac R)",
              "doc": "Maximum allowed offset between the concurrent divider intersection and the heat-block hole center, as a fraction of R (accommodates tube clearance & molding eccentricity)."},
             {"name": "angle_prior_deg", "type": "num", "default": "0", "required": False, "min": -180, "max": 180, "step": 1},
             {"name": "edge_weight", "type": "num", "default": "0.75", "required": False, "min": 0, "max": 5, "step": 0.1, "strict_min": True},
             {"name": "shift_penalty", "type": "num", "default": "0.08", "required": False, "min": 0, "max": 2, "step": 0.01, "strict_min": True},
             {"name": "opts", "type": "json|NULL", "default": "NULL", "required": False, "config_struct": "RadialDividerConfig",
              "doc": "Optional named list of advanced overrides (r_in_frac, r_out_frac, divider_width, max_shift_px, angle_search_half_deg, wall_weight, sym_weight, angle_penalty, grad_sigma, polish)."}],
            "fia_radial_divider_result",
            [{"name": "sinogram_wall", "type": "fia_image(1ch)", "doc": "Annular Radon sinogram of wall_evidence"},
             {"name": "sinogram_edge", "type": "fia_image(1ch)", "doc": "Annular Radon sinogram of normal edges"},
             {"name": "divider_rois", "type": "fia_roi_set", "doc": "Aligned divider centerlines & parallel wall faces"}],
            cpp_name="fia::tools::alignRadialDividers",
            source_struct="RadialDividerConfig",
        ),
        entry(
            "fia_make_sector_wells", "radon.hpp",
            "Build exact annular-sector well labels (1 at top, clockwise by default), divider spoke labels, exterior background donut, and vector ROIs.",
            [{"name": "dim", "type": "fia_image|c(w,h)", "default": None, "required": True,
              "doc": "Reference image, mask, or c(width, height) defining the output label-map dimensions"},
             {"name": "tube_circle", "type": "fia_blob_snap_result|list", "default": None, "required": True,
              "doc": "Detected outer heat-block hole circle from fia_snap_circle() (defines outer arc center & reference radius R)"},
             {"name": "divider_pose", "type": "fia_radial_divider_result|list", "default": None, "required": True,
              "doc": "Aligned divider pose from fia_align_radial_dividers() (auto-inherits divider center, angle_deg, n_lines, and divider_width)"},
             {"name": "inner_radius_frac", "type": "num", "default": "0.58", "required": False, "min": 0.0, "max": 0.9, "step": 0.02, "strict_min": True,
              "label": "Inner Cavity Radius (frac R)",
              "doc": "Inner exclusion radius around the divider center as a fraction of R; increase slightly to exclude dark magnet-cavity blur"},
             {"name": "outer_inset_px", "type": "num", "default": "4", "required": False, "min": 0, "max": 40, "step": 1, "strict_min": True},
             {"name": "well_margin_px", "type": "num", "default": "2", "required": False, "min": 0, "max": 25, "step": 1, "strict_min": True},
             {"name": "corner_radius_px", "type": "num", "default": "12", "required": False, "min": 0, "max": 50, "step": 1, "strict_min": True,
              "label": "Corner Fillet Radius (px)",
              "doc": "Circular fillet radius in pixels rounding all 4 internal molded corners of each sector well (0 = sharp corners; ~10-14 px trims plastic corner autofluorescence cleanly)"},
             {"name": "numbering_start_deg", "type": "num", "default": "-90", "required": False, "min": -180, "max": 180, "step": 15},
             {"name": "clockwise", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "opts", "type": "json|NULL", "default": "NULL", "required": False, "config_struct": "SectorWellsConfig",
              "doc": "Optional named list of advanced overrides (n_lines, divider_width_frac, divider_width, inner_radius, divider_inset_px, ext_donut_gap_frac, ext_donut_width_frac)."}],
            "fia_sector_wells_result",
            [{"name": "well_labels", "type": "fia_labels", "doc": "Numbered sector well label map (1..2N)"},
             {"name": "divider_labels", "type": "fia_labels", "doc": "Numbered divider spoke label map (1..2N)"},
             {"name": "exterior_donut_mask", "type": "fia_mask", "doc": "Exterior background reference ring"},
             {"name": "well_rois", "type": "fia_roi_set", "doc": "Analytical closed polygon ROIs for wells"},
             {"name": "divider_rois", "type": "fia_roi_set", "doc": "Analytical closed polygon ROIs for dividers"}],
            cpp_name="fia::tools::buildSectorWells",
            source_struct="SectorWellsConfig",
        ),
        entry(
            "fia_symmetry_harmonics", "symmetry.hpp",
            "Exposure-invariant single-pass m-fold angular Fourier harmonic analysis (C++17 port of JEX DefaultSymmetryLineAngle).",
            [{"name": "img", "type": "fia_image(1ch)|NULL", "default": "NULL", "required": False, "doc": "Single-channel intensity image (or NULL to analyze pure binary shape symmetry of mask)"},
             {"name": "mask", "type": "fia_mask|NULL", "default": "NULL", "required": False},
             {"name": "center", "type": "c(x,y)|NULL", "default": "NULL", "required": False},
             {"name": "max_fold", "type": "int", "default": "6L", "required": False, "min": 1, "max": 24, "step": 1, "strict_min": True},
             {"name": "r_min", "type": "num", "default": "0", "required": False, "min": 0, "max": 2000, "step": 1},
             {"name": "r_max", "type": "num", "default": "0", "required": False, "min": 0, "max": 4000, "step": 1},
             {"name": "baseline_mode", "type": '"min"|"mean"|"none"', "default": '"min"', "required": False},
             {"name": "radial_power", "type": "num", "default": "0", "required": False, "min": -2, "max": 4, "step": 0.5}],
            "fia_symmetry_harmonics_result",
            [{"name": "folds", "type": "data.table", "doc": "Per-fold angle_deg, amplitude, cos_mean, sin_mean, magnitude"}],
            cpp_name="fia::tools::computeAngularHarmonics",
        ),
        entry(
            "fia_symmetry_reflection", "symmetry.hpp",
            "Exposure-invariant affine-reflection symmetry correlation across user-specified mirror axes (C++17 port of JEX MirroredLabelRegionCursor).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True, "doc": "Single-channel image whose mirrored pixel pairs are correlated"},
             {"name": "angles_deg", "type": "num[]", "default": None, "required": True},
             {"name": "center", "type": "c(x,y)|NULL", "default": "NULL", "required": False},
             {"name": "mask", "type": "fia_mask|NULL", "default": "NULL", "required": False},
             {"name": "r_min", "type": "num", "default": "0", "required": False, "min": 0, "max": 2000, "step": 1},
             {"name": "r_max", "type": "num", "default": "0", "required": False, "min": 0, "max": 4000, "step": 1},
             {"name": "metric", "type": '"spearman"|"pearson"|"l1_centered"', "default": '"spearman"', "required": False},
             {"name": "paired_inside_only", "type": "lgl", "default": "FALSE", "required": False},
             {"name": "weights", "type": "fia_image(1ch)|NULL", "default": "NULL", "required": False}],
            "fia_symmetry_reflection_result",
            [{"name": "axes", "type": "data.table", "doc": "Per-axis angle_deg, score, pair_count"}],
            cpp_name="fia::tools::computeReflectionSymmetry",
        ),
        entry(
            "fia_symmetry_rotational", "symmetry.hpp",
            "Exposure-invariant rotational C_m self-symmetry correlation for one or more fold orders.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True, "doc": "Single-channel image whose rotated pixel pairs are correlated"},
             {"name": "folds", "type": "int[]", "default": "c(2L, 3L, 4L, 6L)", "required": False},
             {"name": "center", "type": "c(x,y)|NULL", "default": "NULL", "required": False},
             {"name": "mask", "type": "fia_mask|NULL", "default": "NULL", "required": False},
             {"name": "r_min", "type": "num", "default": "0", "required": False, "min": 0, "max": 2000, "step": 1},
             {"name": "r_max", "type": "num", "default": "0", "required": False, "min": 0, "max": 4000, "step": 1},
             {"name": "metric", "type": '"spearman"|"pearson"|"l1_centered"', "default": '"spearman"', "required": False},
             {"name": "weights", "type": "fia_image(1ch)|NULL", "default": "NULL", "required": False}],
            "data.table",
            [],
            cpp_name="fia::tools::computeRotationalSymmetry",
        ),
        entry(
            "fia_symmetry_features", "symmetry.hpp",
            "Comprehensive exposure-invariant m-fold symmetry descriptor (harmonics + per-axis reflection + rotational fold correlations; C++17 port of JEX DefaultSymmetryCoefficients).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True, "doc": "Single-channel image analyzed for m-fold angular, reflectional, and rotational symmetry"},
             {"name": "mask", "type": "fia_mask|NULL", "default": "NULL", "required": False},
             {"name": "center", "type": "c(x,y)|NULL", "default": "NULL", "required": False},
             {"name": "max_fold", "type": "int", "default": "6L", "required": False, "min": 1, "max": 12, "step": 1, "strict_min": True},
             {"name": "r_min", "type": "num", "default": "0", "required": False, "min": 0, "max": 2000, "step": 1},
             {"name": "r_max", "type": "num", "default": "0", "required": False, "min": 0, "max": 4000, "step": 1},
             {"name": "metric", "type": '"spearman"|"pearson"|"l1_centered"', "default": '"spearman"', "required": False},
             {"name": "baseline_mode", "type": '"min"|"mean"|"none"', "default": '"min"', "required": False},
             {"name": "paired_inside_only", "type": "lgl", "default": "FALSE", "required": False}],
            "fia_symmetry_features_result",
            [{"name": "harmonics", "type": "data.table", "doc": "Per-fold harmonic orientation & amplitude"},
             {"name": "axis_corrs", "type": "data.table", "doc": "Per-fold, per-axis reflection correlations"},
             {"name": "summary", "type": "data.table", "doc": "Per-fold summary table (amplitude, mean/min reflection, rotational)"}],
            cpp_name="fia::tools::computeSymmetryFeatures",
        ),
        entry(
            "fia_radial_localization", "symmetry.hpp",
            "Exposure-invariant per-label Radius of Gyration Squared and Radial Localization ratio (C++17 port of JEX DefaultRadialLocalization).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True, "doc": "Single-channel intensity image measured over each labeled region"},
             {"name": "labels", "type": "fia_labels|fia_mask", "default": None, "required": True},
             {"name": "center", "type": "c(x,y)|NULL", "default": "NULL", "required": False},
             {"name": "subtract_min", "type": "lgl", "default": "TRUE", "required": False}],
            "data.table",
            [],
            cpp_name="fia::tools::computeRadialLocalization",
        ),
        entry(
            "fia_wall_evidence_map", "radon.hpp",
            "Build an exposure-invariant smooth-autofluorescence divider-wall evidence map inside a tube annulus.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True,
              "doc": "Single-channel fluorescence image of the tube bottom"},
             {"name": "tube_circle", "type": "fia_blob_snap_result|list", "default": None, "required": True,
              "doc": "Detected tube hole circle from fia_snap_circle() providing center and radius R"},
             {"name": "var_radius", "type": "num", "default": "2", "required": False, "min": 1, "max": 15, "step": 0.5, "strict_min": True,
              "label": "Smoothness Radius (px)",
              "doc": "Circular disk radius in pixels for measuring local intensity SD; smooth autofluorescent plastic has low local SD and high weight"},
             {"name": "var_scale", "type": "num", "default": "2", "required": False, "min": 0.25, "max": 6, "step": 0.25, "strict_min": True,
              "label": "Smoothness Sharpness",
              "doc": "Inverse-variance weight sharpness exponent (higher suppresses textured fluid edges more strongly while highlighting smooth plastic dividers)"},
             {"name": "r_in_frac", "type": "num", "default": "0.56", "required": False, "min": 0, "max": 0.9, "step": 0.02, "strict_min": True,
              "label": "Inner Annulus (frac R)",
              "doc": "Inner radius of the divider search annulus as a fraction of R (excludes dark central magnet cavity and blur); automatically inherited by fia_align_radial_dividers()"},
             {"name": "r_out_frac", "type": "num", "default": "0.94", "required": False, "min": 0.2, "max": 1.0, "step": 0.02, "strict_min": True,
              "label": "Outer Annulus (frac R)",
              "doc": "Outer radius of the divider search annulus as a fraction of R (stays inside the heat-block hole rim)"},
             {"name": "floor_mad_mult", "type": "num", "default": "2.5", "required": False, "min": 0, "max": 10, "step": 0.25, "strict_min": True,
              "label": "Background Floor (MAD)",
              "doc": "Minimum autofluorescence elevation above exterior heat-block median (in exterior MAD units; strictly exposure-invariant). Sigmoid softness auto-scales as 0.6 * floor_mad_mult."},
             {"name": "opts", "type": "json|NULL", "default": "NULL", "required": False,
              "doc": "Optional named list of advanced overrides (r_in, r_out in px, floor_soft_mad, ext_gap_frac, ext_width_frac)."}],
            "fia_wall_evidence_result",
            [{"name": "wall_map", "type": "fia_image(1ch)", "doc": "Annular smooth-autofluorescence wall-likelihood evidence map [0..1]"},
             {"name": "var_weights", "type": "fia_image(1ch)", "doc": "Local inverse-variance smoothness weights [0..1]"},
             {"name": "above_bg", "type": "fia_image(1ch)", "doc": "Smooth above-exterior-background floor gate [0..1]"},
             {"name": "ext_mask", "type": "fia_mask", "doc": "Exterior heat-block background reference donut mask"}],
        ),
        entry(
            "fia_detect_well_beads", "radon.hpp",
            "Exposure-invariant 2-predictor (Bead-vs-Plastic + Dark-vs-Variable-Fluid) per-well bead-packet segmentation and bead-free fluorescence quantification.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True,
              "doc": "Raw single-channel fluorescence image"},
             {"name": "wells", "type": "fia_sector_wells_result|fia_labels", "default": None, "required": True,
              "doc": "Result of fia_make_sector_wells() (provides both well_labels and divider_labels for plastic discrimination) or a bare well_labels map"},
             {"name": "tube_circle", "type": "fia_blob_snap_result|list", "default": None, "required": True,
              "doc": "Detected tube circle from fia_snap_circle() (provides outer rim center and radius R)"},
             {"name": "wall_ev", "type": "fia_wall_evidence_result|fia_image|NULL", "default": "NULL", "required": False,
              "doc": "Optional fia_wall_evidence_map() result supplying smooth plastic wall_map plus exterior median & MAD (auto-computed if omitted)"},
             {"name": "method", "type": '"threshold_otsu"|"hybrid"|"blob_snap"|"threshold_fwhm"|"threshold"', "default": '"threshold_otsu"', "required": False,
              "label": "Segmentation Method",
              "doc": "Primary bead segmentation mode: threshold_otsu (default: 2-predictor Bead-vs-Plastic * Fluid-Otsu score + Open->Close), hybrid (blob_snap with 2-predictor fallback), blob_snap, threshold_fwhm, or threshold (diffuse hysteresis)"},
             {"name": "dust_radius", "type": "int", "default": "3L", "required": False, "min": 0, "max": 15, "step": 1, "strict_min": True,
              "label": "Dust Line Radius (px)",
              "doc": "Circular pixel radius for well-clamped grayscale opening (erases thin bright dust/fiber lines up to 2*dust_radius px wide without blurring edges) and post-trim binary closing to seal narrow cracks (0 = disabled)"},
             {"name": "trim_radius", "type": "int", "default": "0L", "required": False, "min": 0, "max": 15, "step": 1, "strict_min": True,
              "label": "Edge Trim Radius (px)",
              "doc": "Circular pixel radius for binary opening (min->max) that trims thin dark meniscus/shoulder arms along divider walls and breaks perimeter rings (0 = disabled by default)"},
             {"name": "otsu_mult", "type": "num", "default": "0.85", "required": False, "min": 0.4, "max": 1.5, "step": 0.05, "strict_min": True,
              "label": "Fluid Threshold Factor",
              "doc": "Multiplicative adjustment on Predictor 2's per-well exposure-invariant Otsu cutoff separating dark objects from variable fluid (higher expands into dimmer fringe; lower tightens to dark core)"},
             {"name": "plastic_weight", "type": "num", "default": "0.5", "required": False, "min": 0, "max": 3, "step": 0.1, "strict_min": True,
              "label": "Plastic Rejection Weight",
              "doc": "Strength of Predictor 1 (Bead vs Autofluorescent Plastic, anchored to exterior floor + flanking divider plastic + wall_map, completely independent of fluid intensity). 0 = pure fluid Otsu; 0.5 = default; >=1 = stricter rejection for defocused plastic shoulders."},
             {"name": "min_bead_area_frac", "type": "num", "default": "0.008", "required": False, "min": 0.001, "max": 0.2, "step": 0.002, "strict_min": True,
              "label": "Min Bead Area (frac well)",
              "doc": "Minimum dark component area as a fraction of the well's pixel area required to call a bead packet present (rejects tiny specks and empty wells)"},
             {"name": "max_outer_dist_px", "type": "num", "default": "16", "required": False, "min": 2, "max": 80, "step": 2, "strict_min": True,
              "label": "Max Rim Distance (px)",
              "doc": "Maximum radial distance in pixels from the well's outer rim for a dark component to qualify as a magnet-pulled bead packet (rejects inner cavity shadows)"},
             {"name": "fluid_bead_margin", "type": "int", "default": "3L", "required": False, "min": 0, "max": 20, "step": 1, "strict_min": True,
              "label": "Fluid Exclusion Margin (px)",
              "doc": "Exclusion margin in pixels applied to BOTH the well walls (erodes well_labels inward) and detected beads (dilates bead_labels outward) before measuring bead-free fluid fluorescence in fluid_labels"},
             {"name": "opts", "type": "json|NULL", "default": "NULL", "required": False,
              "doc": "Optional named list of secondary/micro-tuning overrides (divider_labels, ext_median, ext_mad, fwhm_alpha, core_dark_frac, fringe_dark_frac, min_contrast_mad, min_well_snr, min_contrast_abs, allow_multi_component, snap_max_radius_frac, snap_handle_spacing, snap_grad_sigma, snap_multi_seed, snap_seed_jitter_px, snap_combine, quantile_lo, quantile_hi, ext_gap_frac, ext_width_frac)."}],
            "fia_well_beads_result",
            [{"name": "bead_labels", "type": "fia_labels", "doc": "Primary bead-packet labels from selected method (1..N)"},
             {"name": "bead_diffuse_labels", "type": "fia_labels", "doc": "Diffuse hysteresis dark bead-packet labels (1..N)"},
             {"name": "fluid_labels", "type": "fia_labels", "doc": "Bead-free well fluid labels for downstream fluorescence quantification"},
             {"name": "bead_score_map", "type": "fia_image(1ch)", "doc": "Combined 2-predictor Bead Likelihood Score [0..1] (Predictor 1 * Predictor 2)"},
             {"name": "plastic_score_map", "type": "fia_image(1ch)", "doc": "Predictor 1: fluid-agnostic Bead-vs-Plastic probability [0..1] (anchored to dividers + wall_map)"},
             {"name": "fluid_score_map", "type": "fia_image(1ch)", "doc": "Predictor 2: per-well Dark-vs-Variable-Fluid probability [0..1]"},
             {"name": "bead_clean_map", "type": "fia_image(1ch)", "doc": "Well-clamped grayscale-opened normalized [0..100] map for inspecting dust-line erasure"},
             {"name": "darkness_map", "type": "fia_image(1ch)", "doc": "Exposure-invariant per-well normalized darkness map [0..1]"},
             {"name": "bead_rois", "type": "fia_roi_set", "doc": "Detected bead-packet contours"},
             {"name": "seed_rois", "type": "fia_roi_set", "doc": "Auto-detected interior core seed points"},
             {"name": "summary", "type": "data.table", "doc": "Per-well bead presence, otsu/snap/diffuse areas, bright quantile means, divider autofluor ref, radial localization"}],
        ),
        # --- Color / Intensity ---
        entry(
            "fia_downsample_to_max_dim", "color.hpp",
            "Downsample an image via area averaging so max(width, height) <= max_dim.",
            [{"name": "src", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "max_dim", "type": "int", "default": "1024", "required": False}],
            "list(image<fia_image(1ch)>, scale<num>)",
            [{"name": "image", "type": "fia_image(1ch)", "doc": "Downsampled image"},
             {"name": "scale", "type": "num", "doc": "Scale factor applied"}],
            cpp_name="fia::tools::downsampleToMaxDim",
        ),
        entry(
            "fia_signal_rescale", "color.hpp",
            "Linearly remap a 1D numeric signal from [old_min, old_max] to [new_min, new_max].",
            [{"name": "x", "type": "vec<num>", "default": None, "required": True},
             {"name": "old_min", "type": "num|vec<num>", "default": None, "required": True},
             {"name": "old_max", "type": "num", "default": None, "required": True},
             {"name": "new_min", "type": "num", "default": "0", "required": False},
             {"name": "new_max", "type": "num", "default": "255", "required": False},
             {"name": "clip", "type": "lgl", "default": "TRUE", "required": False}],
            "vec<num>",
            cpp_name="fia::tools::adjustIntensity",
        ),
        # --- Clean Image-Space Blob & Circle Snapping (Promoted Real Knobs + opts<json>) ---
        entry(
            "fia_snap_blob_from_seed", "blob_snap.hpp",
            "Snap a smooth closed blob boundary outward from an interior seed point (scale-invariant).",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "seed", "type": "c(x,y)<num>", "default": None, "required": True},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "max_radius", "type": "num", "default": "150", "required": False},
             {"name": "handle_spacing", "type": "num", "default": "12", "required": False},
             {"name": "grad_sigma", "type": "num", "default": "1.1", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "BlobSnapConfig"}],
            blob_ret_tag, blob_ret_fields,
            cpp_name="fia::tools::snapBlobFromSeed",
        ),
        entry(
            "fia_snap_blob_from_circle", "blob_snap.hpp",
            "Snap a smooth closed blob boundary outward or inward starting from a circle ROI.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "center", "type": "c(x,y)<num>", "default": None, "required": True},
             {"name": "radius", "type": "num", "default": None, "required": True},
             {"name": "outward", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "handle_spacing", "type": "num", "default": "12", "required": False},
             {"name": "grad_sigma", "type": "num", "default": "1.1", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "BlobSnapConfig"}],
            blob_ret_tag, blob_ret_fields,
            cpp_name="fia::tools::snapBlobFromCircle",
        ),
        entry(
            "fia_snap_blob_from_contour", "blob_snap.hpp",
            "Snap a smooth closed blob boundary outward or inward starting from an initial closed contour.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "init_contour", "type": "dt(x<num>, y<num>)", "default": None, "required": True},
             {"name": "outward", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "handle_spacing", "type": "num", "default": "12", "required": False},
             {"name": "grad_sigma", "type": "num", "default": "1.1", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "BlobSnapConfig"}],
            blob_ret_tag, blob_ret_fields,
            cpp_name="fia::tools::snapBlobFromContour",
        ),
        entry(
            "fia_snap_blob_from_box", "blob_snap.hpp",
            "Snap a smooth closed blob boundary outward or inward starting from a bounding box ROI.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "roi", "type": "c(x,y,w,h)<int>", "default": None, "required": True},
             {"name": "outward", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "handle_spacing", "type": "num", "default": "12", "required": False},
             {"name": "grad_sigma", "type": "num", "default": "1.1", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "BlobSnapConfig"}],
            blob_ret_tag, blob_ret_fields,
            cpp_name="fia::tools::snapBlobFromBox",
        ),
        entry(
            "fia_snap_circle", "blob_snap.hpp",
            "Snap an exact 3-DOF circle (cx, cy, R) outward from center or inward from an enclosing circle.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "center", "type": "c(x,y)<num>", "default": None, "required": True},
             {"name": "radius", "type": "num", "default": "0", "required": False},
             {"name": "outward", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "max_radius", "type": "num", "default": "150", "required": False},
             {"name": "grad_sigma", "type": "num", "default": "1.1", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "BlobSnapConfig"}],
            blob_ret_tag, blob_ret_fields,
            cpp_name="fia::tools::snapCircle",
        ),
        # --- Clean Image-Space Edge & Four-Side Snapping (Promoted Real Knobs + opts<json>) ---
        entry(
            "fia_snap_single_edge", "edge_snap.hpp",
            "Snap a single straight line outward onto an image edge from a guess segment.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "guess_p0", "type": "c(x,y)<num>", "default": None, "required": True},
             {"name": "guess_p1", "type": "c(x,y)<num>", "default": None, "required": True},
             {"name": "search_dir", "type": "int", "default": "1", "required": False},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "max_offset", "type": "num", "default": "25", "required": False},
             {"name": "max_angle_deg", "type": "num", "default": "10", "required": False},
             {"name": "nearest_edge", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig"}],
            single_edge_tag, single_edge_fields,
            cpp_name="fia::tools::snapSingleEdge",
        ),
        entry(
            "fia_snap_corridor_edges", "edge_snap.hpp",
            "Snap two opposing corridor walls outward from a centerline guess segment.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "guess_p0", "type": "c(x,y)<num>", "default": None, "required": True},
             {"name": "guess_p1", "type": "c(x,y)<num>", "default": None, "required": True},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "max_offset", "type": "num", "default": "25", "required": False},
             {"name": "max_angle_deg", "type": "num", "default": "10", "required": False},
             {"name": "parallel", "type": "lgl", "default": "FALSE", "required": False},
             {"name": "nearest_edge", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig"}],
            corr_edge_tag, corr_edge_fields,
            cpp_name="fia::tools::snapCorridorEdges",
        ),
        entry(
            "fia_snap_four_side_edges", "edge_snap.hpp",
            "Snap all 4 sides of a quadrilateral, parallelogram, or rectangle onto image edges.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "guess", "type": "c(x,y,w,h)<int>|dt(x<num>, y<num>)[4]|json", "default": None, "required": True},
             {"name": "constraint", "type": '"free_quad"|"parallelogram"|"rectangle"', "default": '"free_quad"', "required": False},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "max_offset", "type": "num", "default": "25", "required": False},
             {"name": "max_angle_deg", "type": "num", "default": "10", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig"},
             {"name": "opts_axis2", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig", "doc": "Optional separate EdgeSnapConfig overrides for the second opposing edge pair"},
             {"name": "span_frac", "type": "num", "default": "0.72", "required": False}],
            four_edge_tag, four_edge_fields,
            cpp_name="fia::tools::snapFourSideEdges",
        ),
        entry(
            "fia_snap_quad_edges", "edge_snap.hpp",
            "Snap an 8-DOF free quadrilateral onto image edges.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "guess", "type": "c(x,y,w,h)<int>|dt(x<num>, y<num>)[4]|json", "default": None, "required": True},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "max_offset", "type": "num", "default": "25", "required": False},
             {"name": "max_angle_deg", "type": "num", "default": "10", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig"},
             {"name": "opts_axis2", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig", "doc": "Optional separate EdgeSnapConfig overrides for the second opposing edge pair"},
             {"name": "span_frac", "type": "num", "default": "0.72", "required": False}],
            four_edge_tag, four_edge_fields,
            cpp_name="fia::tools::snapQuadEdges / fia::tools::snapFourSideEdges",
        ),
        entry(
            "fia_snap_parallelogram_edges", "edge_snap.hpp",
            "Snap a 6-DOF parallelogram onto image edges.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "guess", "type": "c(x,y,w,h)<int>|dt(x<num>, y<num>)[4]|json", "default": None, "required": True},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "max_offset", "type": "num", "default": "25", "required": False},
             {"name": "max_angle_deg", "type": "num", "default": "10", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig"},
             {"name": "opts_axis2", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig", "doc": "Optional separate EdgeSnapConfig overrides for the second opposing edge pair"},
             {"name": "span_frac", "type": "num", "default": "0.72", "required": False}],
            four_edge_tag, four_edge_fields,
            cpp_name="fia::tools::snapParallelogramEdges / fia::tools::snapFourSideEdges",
        ),
        entry(
            "fia_snap_rectangle_edges", "edge_snap.hpp",
            "Snap a 5-DOF rectangle onto image edges.",
            [{"name": "img", "type": "fia_image(1ch)", "default": None, "required": True},
             {"name": "guess", "type": "c(x,y,w,h)<int>|dt(x<num>, y<num>)[4]|json", "default": None, "required": True},
             {"name": "polarity", "type": pol_tag, "default": '"start_any"', "required": False},
             {"name": "max_offset", "type": "num", "default": "25", "required": False},
             {"name": "max_angle_deg", "type": "num", "default": "10", "required": False},
             {"name": "opts", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig"},
             {"name": "opts_axis2", "type": "json", "default": "NULL", "required": False, "config_struct": "EdgeSnapConfig", "doc": "Optional separate EdgeSnapConfig overrides for the second opposing edge pair"},
             {"name": "span_frac", "type": "num", "default": "0.72", "required": False}],
            four_edge_tag, four_edge_fields,
            cpp_name="fia::tools::snapRectangleEdges / fia::tools::snapFourSideEdges",
        ),
        entry(
            "fia_get_user_roi", "roi.hpp",
            "Interactively create, edit, or C++-snap one or more vector ROIs on an image inside RStudio; omit img to compose multi-slot specs with + and *.",
            [{"name": "img", "type": "fia_image", "default": None, "required": False},
             {"name": "name", "type": "chr|fia_roi_spec", "default": '"roi"', "required": False},
             {"name": "type", "type": '"polygon"|"point"|"line"|"polyline"|"quad"|"rect"|"circle"|"ellipse"|"any"|"snap"|"snap.blob"|"snap.blob_circle"|"snap.blob_box"|"snap.blob_contour"|"snap.circle"|"snap.edge"|"snap.corridor"|"snap.quad"|"snap.rect"|"snap.parallelogram"', "default": '"polygon"', "required": False},
             {"name": "multi", "type": "lgl", "default": "FALSE", "required": False},
             {"name": "outward", "type": "lgl", "default": "NULL", "required": False},
             {"name": "polarity", "type": pol_tag, "default": "NULL", "required": False},
             {"name": "roi", "type": "fia_roi|fia_roi_set", "default": "NULL", "required": False},
             {"name": "force", "type": "lgl|vec<chr>", "default": "FALSE", "required": False},
             {"name": "sample_id", "type": "chr", "default": "NULL", "required": False},
             {"name": "roi_dir", "type": "chr", "default": "NULL", "required": False},
             {"name": "save", "type": "lgl", "default": "TRUE", "required": False},
             {"name": "overlays", "type": "list|fia_roi|fia_roi_set", "default": "NULL", "required": False, "doc": "Optional reference overlays rendered on the canvas"},
             {"name": "prompt", "type": "chr", "default": "NULL", "required": False, "doc": "Custom instructional prompt shown in the ROI picker banner"},
             {"name": "allow_empty", "type": "lgl", "default": "FALSE", "required": False, "doc": "TRUE permits saving with zero ROIs drawn"},
             {"name": "max_dim", "type": "int", "default": "1024", "required": False, "doc": "Max preview canvas dimension in pixels (ROI coordinates remain full-res)"},
             {"name": "viewer", "type": '"window"|"pane"|"dialog"|"browser"', "default": '"window"', "required": False, "doc": "Viewer display target"},
             {"name": "snap_channel", "type": "chr", "default": "NULL", "required": False},
             {"name": "spec", "type": "fia_roi_spec", "default": "NULL", "required": False}],
            "fia_roi|fia_roi_set|fia_roi_spec",
            [{"name": "kind", "type": "chr", "doc": "Geometry type (point/line/polyline/polygon/rect/circle/ellipse)"},
             {"name": "points", "type": "dt(x<num>, y<num>)", "doc": "Vertex coordinates (0,0 upper-left)"},
             {"name": "x", "type": "num", "doc": "Center or origin x"},
             {"name": "y", "type": "num", "doc": "Center or origin y"},
             {"name": "width", "type": "num", "doc": "Rectangle width"},
             {"name": "height", "type": "num", "doc": "Rectangle height"},
             {"name": "rx", "type": "num", "doc": "Radius or x semi-axis"},
             {"name": "ry", "type": "num", "doc": "y semi-axis"},
             {"name": "angle_deg", "type": "num", "doc": "Ellipse angle in degrees"}],
            cpp_name="rfia::fia_get_user_roi",
        ),
        entry(
            "fia_roi_spec", "roi.hpp",
            "Build a composable multi-slot ROI specification supporting + concatenation and n * spec replication for fia_get_user_roi(img, spec).",
            [{"name": "name", "type": "chr", "default": "NULL", "required": False},
             {"name": "type", "type": '"polygon"|"point"|"line"|"polyline"|"quad"|"rect"|"circle"|"ellipse"|"any"|"snap"|"snap.blob"|"snap.blob_circle"|"snap.blob_box"|"snap.blob_contour"|"snap.circle"|"snap.edge"|"snap.corridor"|"snap.quad"|"snap.rect"|"snap.parallelogram"', "default": '"polygon"', "required": False},
             {"name": "multi", "type": "lgl", "default": "FALSE", "required": False},
             {"name": "outward", "type": "lgl", "default": "NULL", "required": False},
             {"name": "polarity", "type": pol_tag, "default": "NULL", "required": False},
             {"name": "snap_channel", "type": "chr", "default": "NULL", "required": False},
             {"name": "prompt", "type": "chr", "default": "NULL", "required": False}],
            "fia_roi_spec",
            cpp_name="rfia::fia_roi_spec",
        ),
        entry(
            "fia_rois_to_mask", "roi.hpp",
            "Rasterize a fia_roi (or union of a fia_roi_set) into a binary fia_mask; accepts (width, height), an image/mask/labels, dim(img), or list(width=, height=).",
            [{"name": "rois", "type": "fia_roi|fia_roi_set", "default": None, "required": True},
             {"name": "width", "type": "int|fia_image|fia_mask|fia_labels|vec<int>|list", "default": "NULL", "required": False},
             {"name": "height", "type": "int", "default": "NULL", "required": False},
             {"name": "dim", "type": "fia_image|fia_mask|fia_labels|vec<int>|list", "default": "NULL", "required": False}],
            "fia_mask",
            cpp_name="fia::tools::roiToMask",
        ),
        entry(
            "fia_rois_to_labels", "roi.hpp",
            "Rasterize a fia_roi_set or fia_roi into a fia_labels map; accepts (width, height), an image/mask/labels, dim(img), or list(width=, height=).",
            [{"name": "rois", "type": "fia_roi_set|fia_roi", "default": None, "required": True},
             {"name": "width", "type": "int|fia_image|fia_mask|fia_labels|vec<int>|list", "default": "NULL", "required": False},
             {"name": "height", "type": "int", "default": "NULL", "required": False},
             {"name": "dim", "type": "fia_image|fia_mask|fia_labels|vec<int>|list", "default": "NULL", "required": False}],
            "fia_labels",
            cpp_name="fia::tools::roisToLabels",
        ),
        entry(
            "fia_write_roi", "roi.hpp",
            "Save a fia_roi or fia_roi_set to a lossless rfia_roi_v1 JSON file.",
            [{"name": "roi", "type": "fia_roi|fia_roi_set", "default": None, "required": True},
             {"name": "path", "type": "chr", "default": None, "required": True}],
            "chr",
            cpp_name="rfia::fia_write_roi",
        ),
        entry(
            "fia_read_roi", "roi.hpp",
            "Load a fia_roi or fia_roi_set from an rfia_roi_v1 JSON file.",
            [{"name": "path", "type": "chr", "default": None, "required": True}],
            "fia_roi|fia_roi_set",
            cpp_name="rfia::fia_read_roi",
        ),
        entry(
            "fia_image_table", "types.hpp",
            "Organize one or more folders of images into a filtered, grouped, and sorted data.table using expressive shorthand.",
            [{"name": "dir", "type": "chr|vec<chr>", "default": '"."', "required": False},
             {"name": "grp", "type": "list", "default": "list()", "required": False},
             {"name": "filters", "type": "vec<chr>", "default": 'c("png","tif","tiff")', "required": False},
             {"name": "include", "type": "chr", "default": "NULL", "required": False, "doc": "Optional regex/shorthand inclusion filter"},
             {"name": "exclude", "type": "chr", "default": "NULL", "required": False, "doc": "Optional regex/shorthand exclusion filter"},
             {"name": "replace", "type": "list", "default": "NULL", "required": False},
             {"name": "delete", "type": "chr|vec<chr>", "default": "NULL", "required": False},
             {"name": "recursive", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE scans subdirectories recursively"},
             {"name": "match_on", "type": '"filename"|"relpath"|"path"', "default": '"filename"', "required": False, "doc": "Path field matched against grp/include/exclude rules"},
             {"name": "unmatched", "type": "chr", "default": "NA", "required": False, "doc": "Fill value for unmatched grouping labels"},
             {"name": "drop_unmatched", "type": "lgl", "default": "FALSE", "required": False, "doc": "TRUE drops rows where any grp column is unmatched"},
             {"name": "natural_sort", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE sorts numbers naturally (e.g. img2 before img10)"},
             {"name": "sort", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE sorts output table by grp column order then filename"},
             {"name": "sample_id", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE synthesizes a unique sample_id column"}],
            "dt(folder<chr>, filename<chr>, ..., sample_id<chr>, path<chr>)",
            cpp_name="rfia::fia_image_table",
        ),
        entry(
            "fia_get_user_files", "types.hpp",
            "Interactively browse folders, tune grouping/filter rules live, and cache a sorted image data.table (skips UI unless force = TRUE).",
            [{"name": "name", "type": "chr", "default": '"files"', "required": False},
             {"name": "dir", "type": "chr", "default": '"."', "required": False},
             {"name": "grp", "type": "list", "default": "list()", "required": False},
             {"name": "filters", "type": "vec<chr>", "default": 'c("png","tif","tiff")', "required": False},
             {"name": "include", "type": "chr", "default": "NULL", "required": False, "doc": "Optional regex/shorthand inclusion filter"},
             {"name": "exclude", "type": "chr", "default": "NULL", "required": False, "doc": "Optional regex/shorthand exclusion filter"},
             {"name": "replace", "type": "list", "default": "NULL", "required": False},
             {"name": "delete", "type": "chr|vec<chr>", "default": "NULL", "required": False},
             {"name": "recursive", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE scans subdirectories recursively"},
             {"name": "match_on", "type": '"filename"|"relpath"|"path"', "default": '"filename"', "required": False, "doc": "Path field matched against grp/include/exclude rules"},
             {"name": "unmatched", "type": "chr", "default": "NA", "required": False, "doc": "Fill value for unmatched grouping labels"},
             {"name": "drop_unmatched", "type": "lgl", "default": "FALSE", "required": False, "doc": "TRUE drops rows where any grp column is unmatched"},
             {"name": "natural_sort", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE sorts numbers naturally"},
             {"name": "sort", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE sorts output table by grp column order then filename"},
             {"name": "sample_id", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE synthesizes a unique sample_id column"},
             {"name": "force", "type": "lgl", "default": "FALSE", "required": False, "doc": "TRUE forces opening the interactive UI even if cached"},
             {"name": "save", "type": "lgl", "default": "TRUE", "required": False, "doc": "TRUE caches the file list to disk for reuse"},
             {"name": "files_dir", "type": "chr", "default": "NULL", "required": False, "doc": "Optional directory for caching the saved file table"},
             {"name": "assign", "type": "lgl", "default": "FALSE", "required": False, "doc": "TRUE assigns the resulting data.table into the caller environment under `name`"},
             {"name": "viewer", "type": '"window"|"pane"|"dialog"|"browser"', "default": '"window"', "required": False, "doc": "Viewer display target"}],
            "dt(folder<chr>, filename<chr>, ..., sample_id<chr>, path<chr>)",
            cpp_name="rfia::fia_get_user_files",
        ),
    ]


def get_columnar_meta_fields(ret_t: str, enums: dict, structs: dict, all_field_docs: dict, columnar_structs: set) -> list:
    bt = base_type(ret_t)
    if bt not in columnar_structs or bt not in structs:
        return []
    out = []
    for ft, fn in structs[bt]:
        if ft.startswith("std::vector<"):
            continue
        raw_def, fdoc = all_field_docs.get((bt, fn), ("", ""))
        out.append({
            "name": fn,
            "type": cpp_type_to_currency_tag(ft, enums, structs, expand_struct=False, columnar_structs=columnar_structs),
            "cpp_type": ft,
            "default": parse_cpp_field_default(ft, raw_def, enums),
            "doc": fdoc,
        })
    return out


def generate_autogen_cpp(headers_used, enums, structs, funcs, all_func_docs, all_field_docs,
                         columnar_structs=None, all_func_param_specs=None, validated_funcs=None):
    columnar_structs = columnar_structs or set()
    all_func_param_specs = all_func_param_specs or {}
    validated_funcs = validated_funcs or {}
    # Count occurrences of each C++ function name to detect overloads
    counts = {}
    for f in funcs:
        counts[f["name"]] = counts.get(f["name"], 0) + 1

    lines = []
    lines.append("// AUTO-GENERATED by tools/autogen_rfia.py — DO NOT EDIT MANUALLY.")
    lines.append('#include "generated_convert.hpp"')
    lines.append("")

    wrapped = []
    skipped = []

    for f in funcs:
        fname = f["name"]
        if fname in CUSTOM_HANDLED_FUNCS:
            continue
        if counts[fname] > 1:
            skipped.append((f["header"], fname, "overloaded C++ function"))
            continue

        ret_mapped = map_return(f["ret"], enums, structs)
        if ret_mapped is None:
            skipped.append((f["header"], fname, f"unsupported return type '{f['ret']}'"))
            continue

        param_decls = []
        prep_lines = []
        call_args = []
        ok = True
        bad_reason = ""
        for p in f["params"]:
            mp = map_param(p, enums, structs)
            if mp is None:
                ok = False
                bad_reason = f"unsupported param '{p['type']} {p['name']}'"
                break
            param_decls.append(mp[0])
            prep_lines.extend(mp[1])
            call_args.append(mp[2])

        if not ok:
            skipped.append((f["header"], fname, bad_reason))
            continue

        r_name = resolve_r_name(fname)
        rcpp_ret, ret_tpl = ret_mapped

        lines.append(f"// [[Rcpp::export]]")
        lines.append(f"{rcpp_ret} {r_name}({', '.join(param_decls)}) {{")
        lines.extend(prep_lines)
        if fname in validated_funcs:
            v_args = []
            for pt, pn in validated_funcs[fname]:
                if pt == "float":
                    v_args.append(f"static_cast<float>({pn})")
                else:
                    v_args.append(pn)
            lines.append("    std::string _perr;")
            lines.append(f'    if (!fia::tools::validate_{fname}({", ".join(v_args)}, &_perr)) Rcpp::stop("%s", _perr.c_str());')
        lines.append(f"    auto _res = fia::tools::{fname}({', '.join(call_args)});")
        lines.append(f"    return {ret_tpl.format(RES='_res')};")
        lines.append("}")
        lines.append("")

        params_detailed = []
        sig_parts = []
        for p in f["params"]:
            ptag = cpp_type_to_currency_tag(p["type"], enums, structs, expand_struct=False)
            pdef = format_param_default_display(p["type"], p["default"], enums, structs)
            req = p["default"] is None and not p["type"].endswith("*")
            bt_p = base_type(p["type"])
            p_info = {
                "name": p["name"],
                "type": ptag,
                "cpp_type": p["type"],
                "default": pdef,
                "required": req,
            }
            if bt_p in structs:
                p_info["config_struct"] = bt_p
            apply_param_spec(p_info, all_func_param_specs.get((fname, p["name"])))
            params_detailed.append(p_info)
            opt = f" = {pdef}" if pdef is not None else ("?" if not req else "")
            sig_parts.append(f"{p['name']}<{ptag}{opt}>")

        ret_tag = cpp_type_to_currency_tag(f["ret"], enums, structs, expand_struct=True, columnar_structs=columnar_structs)
        ret_fields = get_return_fields(f["ret"], enums, structs, all_field_docs, columnar_structs=columnar_structs)
        ret_meta = get_columnar_meta_fields(f["ret"], enums, structs, all_field_docs, columnar_structs=columnar_structs)
        tool_type = "low_level" if (f["header"] in LOW_LEVEL_HEADERS or fname in LOW_LEVEL_FUNCS) else "workflow"
        raw_doc = all_func_docs.get(fname, "").strip()
        short_doc = raw_doc.splitlines()[0].strip() if raw_doc else ""

        wrapped.append({
            "r_name": r_name,
            "cpp_name": f"fia::tools::{fname}",
            "header": f["header"],
            "type": tool_type,
            "doc": short_doc,
            "return_type": f["ret"],
            "return_tag": ret_tag,
            "return_fields": ret_fields,
            "return_meta_fields": ret_meta,
            "primary_input_type": params_detailed[0]["type"] if params_detailed else "",
            "inputs_sig": ", ".join(sig_parts),
            "params": [p["name"] for p in f["params"]],
            "params_detailed": params_detailed,
        })

    return "\n".join(lines) + "\n", wrapped, skipped


def newest_cpp_mtime() -> float:
    latest = 0.0
    for folder in (TOOLS_INC, TOOLS_SRC, FIA_ROOT / "computers" / "lfa"):
        if not folder.exists():
            continue
        for p in folder.rglob("*"):
            if p.suffix in (".hpp", ".h", ".cpp"):
                mt = p.stat().st_mtime
                if mt > latest:
                    latest = mt
    return latest


def main():
    (headers_used, enums, structs, struct_headers, columnar_structs, funcs,
     all_func_docs, all_struct_docs, all_field_docs,
     all_func_param_specs, all_field_param_specs) = parse_headers()
    param_checks_code, validated_structs, validated_funcs = generate_param_checks_hpp(
        structs, struct_headers, funcs, all_func_param_specs, all_field_param_specs
    )
    conv_code = generate_convert_hpp(
        headers_used, enums, structs,
        columnar_structs=columnar_structs,
        validated_structs=validated_structs,
    )
    auto_code, wrapped, skipped = generate_autogen_cpp(
        headers_used, enums, structs, funcs, all_func_docs, all_field_docs,
        columnar_structs=columnar_structs,
        all_func_param_specs=all_func_param_specs,
        validated_funcs=validated_funcs,
    )

    funcs_by_rname = {}
    for f in funcs:
        rn = resolve_r_name(f["name"])
        if rn not in funcs_by_rname:
            funcs_by_rname[rn] = f

    OUT_PARAM_CHECKS.write_text(param_checks_code, encoding="utf-8")
    OUT_CONVERT.write_text(conv_code, encoding="utf-8")
    OUT_AUTOGEN.write_text(auto_code, encoding="utf-8")
    OUT_INST.mkdir(parents=True, exist_ok=True)

    write_autogen_rd_files(
        wrapped, funcs_by_rname, enums, structs, all_func_docs, all_struct_docs, all_field_docs,
        columnar_structs=columnar_structs,
        all_func_param_specs=all_func_param_specs,
        all_field_param_specs=all_field_param_specs,
    )

    struct_schemas = {}
    for sname in sorted(structs.keys()):
        s_low = camel_to_snake(sname)
        struct_schemas[sname] = {
            "r_class": f"fia_{s_low}",
            "doc": all_struct_docs.get(sname, ""),
            "tabular": struct_is_tabular(structs[sname], enums) or (sname in columnar_structs),
            "columnar": sname in columnar_structs,
            "fields": get_return_fields(sname, enums, structs, all_field_docs,
                                        columnar_structs=columnar_structs,
                                        all_field_param_specs=all_field_param_specs),
            "meta_fields": get_columnar_meta_fields(sname, enums, structs, all_field_docs, columnar_structs=columnar_structs),
        }

    custom_tools = build_custom_tools_catalog(
        enums, structs, all_field_docs,
        all_func_param_specs=all_func_param_specs,
        all_field_param_specs=all_field_param_specs,
    )
    all_tools = wrapped + custom_tools

    catalog = {
        "headers": headers_used,
        "enums": {k: [camel_to_snake(v) for v in enums[k]] for k in sorted(enums.keys())},
        "structs": sorted(structs.keys()),
        "struct_schemas": struct_schemas,
        "autogen_tools": wrapped,
        "custom_tools": custom_tools,
        "all_tools": all_tools,
        "skipped": [{"header": h, "cpp_name": n, "reason": r} for h, n, r in skipped],
    }
    (OUT_INST / "tools_catalog.json").write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")

    stamp = {
        "pkg_dir": str(PKG_DIR),
        "fia_root": str(FIA_ROOT),
        "cpp_mtime": newest_cpp_mtime(),
        "tool_count": len(all_tools),
    }
    (OUT_INST / "build_stamp.txt").write_text(json.dumps(stamp, indent=2) + "\n", encoding="utf-8")

    print(f"[rfia autogen] Scanned {len(headers_used)} headers: "
          f"{len(enums)} enums, {len(structs)} structs, {len(wrapped)} auto-wrapped + {len(custom_tools)} custom tools (+ {len(wrapped)} Rd help pages).")
    if skipped:
        for h, n, r in skipped:
            print(f"[rfia autogen]   skipped {h}::{n}() ({r})")


if __name__ == "__main__":
    main()
