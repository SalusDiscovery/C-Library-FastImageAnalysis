#!/usr/bin/env python3
"""
Full Spectral Forward Optical Model & Inverse Calibration Simulator
for Smartphone Lateral Flow Assay (LFA) Quantification.

Includes primary focus on DCN / Asahi Kasei NanoAct(TM) Red Cellulose Nanobeads
(340 nm, relative chromaticity 1.00) alongside 40-60 nm Colloidal Gold (AuNP),
Blue Latex, and Carbon Nanoparticles.

Zero external dependencies (pure Python 3 stdlib).

Outputs JSON + CSV files in ../data/ for R plotting and verification.
"""

import csv
import json
import math
import os

# Wavelength grid: 380 nm to 720 nm in 2 nm steps (171 samples)
LAMBDAS = [380 + 2 * i for i in range(171)]
DL = 2.0


def gauss(x, mu, sigma):
    z = (x - mu) / sigma
    return math.exp(-0.5 * z * z)


def planck_spd(lam_nm, T_kelvin):
    """Relative Planck blackbody spectral radiance normalized at 560 nm."""
    h = 6.62607015e-34
    c = 2.99792458e8
    k = 1.380649e-23
    lam = lam_nm * 1e-9
    val = (1.0 / (lam ** 5)) / (math.exp((h * c) / (lam * k * T_kelvin)) - 1.0)
    lam560 = 560e-9
    ref = (1.0 / (lam560 ** 5)) / (math.exp((h * c) / (lam560 * k * T_kelvin)) - 1.0)
    return val / ref


def build_illuminants():
    """Return normalized SPDs (unit integral) for 5 real-world lighting conditions."""
    spds = {}

    spds["D65_Daylight"] = [
        planck_spd(l, 6504.0) * (1.0 - 0.12 * gauss(l, 405, 18) + 0.08 * gauss(l, 465, 35))
        for l in LAMBDAS
    ]
    spds["Cloudy_7800K"] = [
        planck_spd(l, 7800.0) * (1.0 + 0.06 * gauss(l, 455, 45))
        for l in LAMBDAS
    ]
    spds["Incandescent_2856K"] = [planck_spd(l, 2856.0) for l in LAMBDAS]

    fluor = []
    for l in LAMBDAS:
        phosphor = (
            0.35 * gauss(l, 480, 40)
            + 0.72 * gauss(l, 578, 42)
            + 0.48 * gauss(l, 612, 16)
        )
        hg_spikes = (
            1.45 * gauss(l, 405, 3.0)
            + 2.40 * gauss(l, 436, 3.0)
            + 3.10 * gauss(l, 546, 3.2)   # 546 nm Hg green spike!
            + 1.25 * gauss(l, 578, 3.5)
        )
        fluor.append(phosphor + hg_spikes)
    spds["Fluorescent_Office"] = fluor

    spds["Phone_White_LED"] = [
        1.65 * gauss(l, 450, 11.5)
        + 0.88 * gauss(l, 565, 58.0)
        + 0.22 * gauss(l, 615, 38.0)
        for l in LAMBDAS
    ]

    for k, arr in spds.items():
        s = sum(arr) * DL
        spds[k] = [v / s for v in arr]
    return spds


def km_reflectance(k_over_s):
    ks = max(0.0, k_over_s)
    return 1.0 + ks - math.sqrt(ks * ks + 2.0 * ks)


def km_remission(R_inf):
    r = max(1e-4, min(0.99999, R_inf))
    return ((1.0 - r) ** 2) / (2.0 * r)


def saunderson_forward(R_inf, k1=0.035, k2=0.55):
    return k1 + ((1.0 - k1) * (1.0 - k2) * R_inf) / (1.0 - k2 * R_inf)


def saunderson_inverse(R_m, k1=0.035, k2=0.55):
    num = max(1e-4, R_m - k1)
    den = (1.0 - k1) * (1.0 - k2) + k2 * num
    return max(1e-4, min(0.99999, num / den))


def conjugate_absorption_spectrum(conjugate_type):
    """Normalized particle extinction spectrum epsilon(lambda), peak = 1.0."""
    spec = []
    for l in LAMBDAS:
        if conjugate_type == "NanoAct_Red":
            # DCN / Asahi Kasei NanoAct Red Cellulose Nanobeads (340 nm, RE1/RE2 reactive azo dye):
            # Strong crimson-red absorption across green + blue (peak ~545 nm, broad shoulder 475-525 nm),
            # steep long-wavelength cutoff climbing to high red reflectance >605 nm,
            # with a subtle residual tail (~8-10% around 595-615 nm) enabling Red-channel HDR at ultra-high OD.
            main_band = 0.94 * gauss(l, 545.0, 34.0)
            blue_green = 0.62 * gauss(l, 488.0, 42.0) + 0.36 * gauss(l, 420.0, 38.0)
            red_tail = 0.14 * gauss(l, 588.0, 18.0)
            val = main_band + blue_green + red_tail
        elif conjugate_type == "AuNP_40nm":
            # 40 nm spherical gold NP: LSPR peak ~528 nm + Au interband absorption below 480 nm
            lspr = 0.92 * gauss(l, 528.0, 25.0) + 0.14 * gauss(l, 560.0, 40.0)
            interband = 0.42 / (1.0 + math.exp((l - 472.0) / 18.0))
            val = lspr + interband
        elif conjugate_type == "Blue_Latex":
            val = 0.95 * gauss(l, 615.0, 36.0) + 0.30 * gauss(l, 565.0, 25.0) + 0.08 * gauss(l, 400.0, 30.0)
        elif conjugate_type == "Carbon_NP":
            val = 0.92 + 0.08 * ((550.0 - l) / 200.0)
        else:
            raise ValueError(conjugate_type)
        spec.append(max(0.0, val))
    mx = max(spec)
    return [v / mx for v in spec]


def membrane_reflectance_spectrum(conc, conjugate_type="NanoAct_Red", wet=False, k1=0.035, k2=0.55):
    """
    Physical spectral reflectance R_m(lambda) of a nitrocellulose LFA strip line
    with surface concentration `conc` (dry K/S units at peak absorption wavelength).

    For 340 nm NanoAct cellulose nanobeads, includes a small realistic Mie particle
    scattering contribution s_bead * conc (s_bead = 0.035) that gently softens extreme
    high-density loadings (c > 3.0).
    """
    eps = conjugate_absorption_spectrum(conjugate_type)
    S_nc = 0.38 if wet else 1.00
    s_bead = 0.035 if conjugate_type == "NanoAct_Red" else 0.0
    k1_eff = 0.045 if wet else k1

    R_spec = []
    for i, l in enumerate(LAMBDAS):
        K_blank = 0.0045 + 0.006 * math.exp(-(l - 380.0) / 45.0)
        K_total = K_blank + conc * eps[i]
        # 340 nm bead scattering has gentle Mie wavelength dependence (~1/lambda^0.7)
        S_total = S_nc + s_bead * conc * ((550.0 / l) ** 0.7)
        ks = K_total / S_total
        R_inf = km_reflectance(ks)
        R_m = saunderson_forward(R_inf, k1=k1_eff, k2=k2)
        R_spec.append(R_m)
    return R_spec


def build_reference_label_patches():
    """
    Reference patches printed on an adjacent matte calibration label:
      - 6 matte neutral gray reflectance steps: nominal R = 0.90, 0.72, 0.52, 0.34, 0.18, 0.05
      - 7 chromatic matte ink patches (Magenta, Pink, Red, Green, Blue, Yellow, Cyan)
      - Plus optional spectrally matched witnesses for NanoAct Red & AuNP
    """
    patches = {}

    neutral_levels = [0.90, 0.72, 0.52, 0.34, 0.18, 0.05]
    for idx, R_nom in enumerate(neutral_levels):
        spec = [
            max(0.02, min(0.96, R_nom * (1.0 - 0.015 * math.exp(-(l - 380.0) / 40.0))))
            for l in LAMBDAS
        ]
        patches[f"Gray_{idx+1}_{int(R_nom*100)}"] = {"type": "neutral", "R_nom": R_nom, "spec": spec}

    def ink_spec(r_base, dips):
        out = []
        for l in LAMBDAS:
            k_abs = 0.03
            for mu, sig, amp in dips:
                k_abs += amp * gauss(l, mu, sig)
            r_inf = km_reflectance(k_abs)
            out.append(saunderson_forward(r_inf * r_base, k1=0.035, k2=0.50))
        return out

    patches["Color_Magenta"] = {"type": "color", "spec": ink_spec(0.95, [(548.0, 34.0, 2.8)])}
    patches["Color_Pink"]    = {"type": "color", "spec": ink_spec(0.95, [(542.0, 32.0, 0.75)])}
    patches["Color_Red"]     = {"type": "color", "spec": ink_spec(0.95, [(515.0, 56.0, 3.6), (425.0, 45.0, 2.4)])}
    patches["Color_Green"]   = {"type": "color", "spec": ink_spec(0.95, [(435.0, 40.0, 3.0), (645.0, 50.0, 3.4)])}
    patches["Color_Blue"]    = {"type": "color", "spec": ink_spec(0.95, [(595.0, 65.0, 3.5), (670.0, 45.0, 2.5)])}
    patches["Color_Yellow"]  = {"type": "color", "spec": ink_spec(0.96, [(440.0, 44.0, 4.2)])}
    patches["Color_Cyan"]    = {"type": "color", "spec": ink_spec(0.95, [(635.0, 52.0, 3.5)])}

    patches["Ref_AuNP_Matched"] = {
        "type": "matched_aunp",
        "spec": membrane_reflectance_spectrum(0.65, "AuNP_40nm", wet=False),
    }
    patches["Ref_NanoAct_Matched"] = {
        "type": "matched_nanoact",
        "spec": membrane_reflectance_spectrum(0.65, "NanoAct_Red", wet=False),
    }
    return patches


def build_cie_cmf():
    """Wyman-Sloan-Shirley (2013) piecewise-Gaussian CIE 1931 2-deg XYZ color matching functions."""
    x_bar, y_bar, z_bar = [], [], []
    for l in LAMBDAS:
        t1 = (l - 442.0) * (0.0624 if l < 442.0 else 0.0374)
        t2 = (l - 599.8) * (0.0264 if l < 599.8 else 0.0323)
        t3 = (l - 501.1) * (0.0490 if l < 501.1 else 0.0382)
        x = 0.362 * math.exp(-0.5 * t1 * t1) + 1.056 * math.exp(-0.5 * t2 * t2) - 0.065 * math.exp(-0.5 * t3 * t3)

        u1 = (l - 568.8) * (0.0213 if l < 568.8 else 0.0247)
        u2 = (l - 530.9) * (0.0613 if l < 530.9 else 0.0322)
        y = 0.821 * math.exp(-0.5 * u1 * u1) + 0.286 * math.exp(-0.5 * u2 * u2)

        v1 = (l - 437.0) * (0.0845 if l < 437.0 else 0.0278)
        v2 = (l - 459.0) * (0.0385 if l < 459.0 else 0.0725)
        z = 1.217 * math.exp(-0.5 * v1 * v1) + 0.681 * math.exp(-0.5 * v2 * v2)

        x_bar.append(max(0.0, x))
        y_bar.append(max(0.0, y))
        z_bar.append(max(0.0, z))
    return x_bar, y_bar, z_bar


def build_cameras():
    cams = {}

    def make_ssf(mu_r, sig_r, mu_g, sig_g, mu_b, sig_b, ir_cut=685.0):
        R, G, B = [], [], []
        for l in LAMBDAS:
            irc = 1.0 / (1.0 + math.exp((l - ir_cut) / 8.0))
            uvc = 1.0 / (1.0 + math.exp((405.0 - l) / 8.0))
            r = (0.95 * gauss(l, mu_r, sig_r) + 0.10 * gauss(l, 535, 30)) * irc * uvc
            g = (1.00 * gauss(l, mu_g, sig_g) + 0.08 * gauss(l, 470, 22)) * irc * uvc
            b = (0.92 * gauss(l, mu_b, sig_b) + 0.06 * gauss(l, 525, 22)) * irc * uvc
            R.append(r)
            G.append(g)
            B.append(b)
        return R, G, B

    cams["Phone_A_Neutral"] = {
        "ssf": make_ssf(605, 34, 534, 38, 458, 28, ir_cut=685),
        "ccm_base": [
            [1.35, -0.25, -0.10],
            [-0.12, 1.24, -0.12],
            [-0.04, -0.22, 1.26],
        ],
        "tone_type": "srgb",
    }
    cams["Phone_B_Punchy"] = {
        "ssf": make_ssf(614, 36, 526, 42, 452, 30, ir_cut=695),
        "ccm_base": [
            [1.68, -0.52, -0.16],
            [-0.26, 1.54, -0.28],
            [-0.08, -0.38, 1.46],
        ],
        "tone_type": "scurve",
    }
    cams["Phone_C_CoolFlat"] = {
        "ssf": make_ssf(598, 32, 544, 35, 464, 26, ir_cut=672),
        "ccm_base": [
            [1.22, -0.16, -0.06],
            [-0.08, 1.16, -0.08],
            [-0.05, -0.14, 1.19],
        ],
        "tone_type": "filmic_knee",
    }
    return cams


def apply_tone_curve(x_lin, tone_type):
    x = max(0.0, x_lin)
    if tone_type == "srgb":
        xc = min(1.0, x)
        return 12.92 * xc if xc <= 0.0031308 else 1.055 * (xc ** (1.0 / 2.4)) - 0.055
    elif tone_type == "scurve":
        xc = min(1.0, x)
        s = 12.92 * xc if xc <= 0.0031308 else 1.055 * (xc ** (1.0 / 2.4)) - 0.055
        s_boost = s + 0.11 * math.sin(2.0 * math.pi * (s - 0.5))
        return max(0.0, min(1.0, s_boost))
    elif tone_type == "filmic_knee":
        xr = (1.18 * x) / (1.0 + 0.25 * x)
        return min(1.0, xr) ** (1.0 / 2.05)
    raise ValueError(tone_type)


def inv_srgb(y):
    yc = max(0.0, min(1.0, y))
    return yc / 12.92 if yc <= 0.04045 else ((yc + 0.055) / 1.055) ** 2.4


def mat3_vec(M, v):
    return [
        M[0][0] * v[0] + M[0][1] * v[1] + M[0][2] * v[2],
        M[1][0] * v[0] + M[1][1] * v[1] + M[1][2] * v[2],
        M[2][0] * v[0] + M[2][1] * v[1] + M[2][2] * v[2],
    ]


def solve_linear_system(A, b):
    n = len(b)
    M = [row[:] + [b[i]] for i, row in enumerate(A)]
    for col in range(n):
        piv = max(range(col, n), key=lambda r: abs(M[r][col]))
        M[col], M[piv] = M[piv], M[col]
        if abs(M[col][col]) < 1e-12:
            M[col][col] = 1e-12
        for r in range(col + 1, n):
            fac = M[r][col] / M[col][col]
            for c in range(col, n + 1):
                M[r][c] -= fac * M[col][c]
    x = [0.0] * n
    for r in range(n - 1, -1, -1):
        s = M[r][n] - sum(M[r][c] * x[c] for c in range(r + 1, n))
        x[r] = s / M[r][r]
    return x


def ridge_regression(X, Y, lam=1e-4):
    N = len(X)
    P = len(X[0])
    D = len(Y[0])
    XtX = [[0.0] * P for _ in range(P)]
    for i in range(P):
        for j in range(P):
            XtX[i][j] = sum(X[n][i] * X[n][j] for n in range(N))
        XtX[i][i] += lam
    W = [[0.0] * D for _ in range(P)]
    for d in range(D):
        Xty = [sum(X[n][i] * Y[n][d] for n in range(N)) for i in range(P)]
        w_d = solve_linear_system(XtX, Xty)
        for i in range(P):
            W[i][d] = w_d[i]
    return W


def pchip_eval(x_val, xs, ys):
    """Fritsch-Carlson Monotone Piecewise Cubic Hermite Interpolation (PCHIP)."""
    pairs = sorted(zip(xs, ys), key=lambda t: t[0])
    X = [p[0] for p in pairs]
    Y = [p[1] for p in pairs]
    n = len(X)

    h = [X[i + 1] - X[i] for i in range(n - 1)]
    delta = [(Y[i + 1] - Y[i]) / max(1e-8, h[i]) for i in range(n - 1)]

    m = [0.0] * n
    for i in range(1, n - 1):
        if delta[i - 1] * delta[i] > 0.0:
            w1 = 2.0 * h[i] + h[i - 1]
            w2 = h[i] + 2.0 * h[i - 1]
            m[i] = (w1 + w2) / (w1 / delta[i - 1] + w2 / delta[i])
        else:
            m[i] = 0.0

    m[0] = ((2.0 * h[0] + h[1]) * delta[0] - h[0] * delta[1]) / max(1e-8, h[0] + h[1])
    if m[0] * delta[0] <= 0.0:
        m[0] = 0.0
    elif abs(m[0]) > 3.0 * abs(delta[0]):
        m[0] = 3.0 * delta[0]

    m[-1] = ((2.0 * h[-1] + h[-2]) * delta[-1] - h[-1] * delta[-2]) / max(1e-8, h[-1] + h[-2])
    if m[-1] * delta[-1] <= 0.0:
        m[-1] = 0.0
    elif abs(m[-1]) > 3.0 * abs(delta[-1]):
        m[-1] = 3.0 * delta[-1]

    if x_val <= X[0]:
        return max(0.005, Y[0] + m[0] * (x_val - X[0]))
    if x_val >= X[-1]:
        return min(0.995, Y[-1] + m[-1] * (x_val - X[-1]))

    i = 0
    for k in range(n - 1):
        if X[k] <= x_val <= X[k + 1]:
            i = k
            break

    t = (x_val - X[i]) / max(1e-8, h[i])
    t2 = t * t
    t3 = t2 * t
    h00 = 2.0 * t3 - 3.0 * t2 + 1.0
    h10 = t3 - 2.0 * t2 + t
    h01 = -2.0 * t3 + 3.0 * t2
    h11 = t3 - t2
    val = h00 * Y[i] + h10 * h[i] * m[i] + h01 * Y[i + 1] + h11 * h[i] * m[i + 1]
    return max(0.005, min(0.995, val))


def capture_pixel(R_spec, E_spd, camera, exposure_gain=0.90, glare_frac=0.0,
                  awb_gains=None, ccm_override=None):
    R_ssf, G_ssf, B_ssf = camera["ssf"]
    raw_r = sum(E_spd[i] * (R_spec[i] + glare_frac) * R_ssf[i] for i in range(len(LAMBDAS))) * DL
    raw_g = sum(E_spd[i] * (R_spec[i] + glare_frac) * G_ssf[i] for i in range(len(LAMBDAS))) * DL
    raw_b = sum(E_spd[i] * (R_spec[i] + glare_frac) * B_ssf[i] for i in range(len(LAMBDAS))) * DL

    if awb_gains is None:
        w_r = sum(E_spd[i] * R_ssf[i] for i in range(len(LAMBDAS))) * DL
        w_g = sum(E_spd[i] * G_ssf[i] for i in range(len(LAMBDAS))) * DL
        w_b = sum(E_spd[i] * B_ssf[i] for i in range(len(LAMBDAS))) * DL
        awb_gains = [1.0 / w_r, 1.0 / w_g, 1.0 / w_b]

    wb = [
        raw_r * awb_gains[0] * exposure_gain,
        raw_g * awb_gains[1] * exposure_gain,
        raw_b * awb_gains[2] * exposure_gain,
    ]
    ccm = ccm_override if ccm_override is not None else camera["ccm_base"]
    lin_rgb = mat3_vec(ccm, wb)
    enc = [apply_tone_curve(c, camera["tone_type"]) for c in lin_rgb]
    return [round(c * 255.0) / 255.0 for c in enc]


def compute_canonical_xyz(R_spec, d65_spd, cie_cmf):
    x_b, y_b, z_b = cie_cmf
    Y_w = sum(d65_spd[i] * y_b[i] for i in range(len(LAMBDAS))) * DL
    X = sum(d65_spd[i] * R_spec[i] * x_b[i] for i in range(len(LAMBDAS))) * DL / Y_w
    Y = sum(d65_spd[i] * R_spec[i] * y_b[i] for i in range(len(LAMBDAS))) * DL / Y_w
    Z = sum(d65_spd[i] * R_spec[i] * z_b[i] for i in range(len(LAMBDAS))) * DL / Y_w
    return [X, Y, Z]


def xyz_to_lin_srgb(xyz):
    M = [
        [3.2404542, -1.5371385, -0.4985314],
        [-0.9692660, 1.8760108, 0.0415560],
        [0.0556434, -0.2040259, 1.0572252],
    ]
    return mat3_vec(M, xyz)


def root_poly_features_deg2(rgb):
    r = max(1e-6, rgb[0])
    g = max(1e-6, rgb[1])
    b = max(1e-6, rgb[2])
    return [r, g, b, math.sqrt(r * g), math.sqrt(g * b), math.sqrt(r * b)]


def invert_monotone_lookup(val, curve_c, curve_y, c_cap=10.0):
    if val <= curve_y[0]:
        return curve_c[0]
    if val >= curve_y[-1]:
        slope = (curve_c[-1] - curve_c[-2]) / max(1e-4, curve_y[-1] - curve_y[-2])
        return min(c_cap, curve_c[-1] + slope * (val - curve_y[-1]))
    for i in range(len(curve_y) - 1):
        if curve_y[i] <= val <= curve_y[i + 1]:
            t = (val - curve_y[i]) / max(1e-8, curve_y[i + 1] - curve_y[i])
            return curve_c[i] + t * (curve_c[i + 1] - curve_c[i])
    return curve_c[-1]


def dual_hdr_km(rgb_ln, rgb_bg, b_to_g_scale=1.9):
    """
    Physics-based Dual-Channel HDR Kubelka-Munk readout for deep crimson NanoAct Red:
      - Primary channel: Green Delta(K/S)_G (max sensitivity for weak -> strong lines).
      - Secondary channel: Blue Delta(K/S)_B (moderate absorption ~50% of Green, stays cleanly
        above the 8-bit/k1 noise floor when ultra-dark NanoAct lines crush Green near zero,
        with low ~1.8-2.2x gain factor unlike the weakly absorbing Red channel!).
      - Smooth logistic blend weight w_G(R_G):
          R_G >= 0.14 -> ~100% Green KM
          R_G <= 0.08 -> transitions smoothly toward scaled Blue KM (b_to_g_scale * Delta(K/S)_B)
    """
    km_g = km_remission(saunderson_inverse(rgb_ln[1])) - km_remission(saunderson_inverse(rgb_bg[1]))
    km_b = km_remission(saunderson_inverse(rgb_ln[2])) - km_remission(saunderson_inverse(rgb_bg[2]))
    rg = rgb_ln[1]
    w_g = 1.0 / (1.0 + math.exp(-(rg - 0.115) / 0.018))
    return w_g * km_g + (1.0 - w_g) * (b_to_g_scale * km_b)


def simulate_blur_jensen_experiment():
    """Demonstrate Jensen's inequality under optical PSF defocus blur for NanoAct Red (c_peak = 2.4)."""
    dx = 0.02
    xs = [-6.0 + i * dx for i in range(601)]
    sigma_line = 0.40
    c_peak = 2.4  # Representative dark NanoAct Red band
    R_blank = saunderson_forward(km_reflectance(0.005))

    R_true = [
        saunderson_forward(km_reflectance(0.005 + c_peak * math.exp(-0.5 * (x / sigma_line) ** 2)))
        for x in xs
    ]

    results = []
    for sb in [0.0, 0.10, 0.20, 0.35, 0.50, 0.70, 0.95]:
        if sb == 0.0:
            R_obs = R_true[:]
        else:
            half_k = int(math.ceil(4.0 * sb / dx))
            ker = [math.exp(-0.5 * ((k * dx) / sb) ** 2) for k in range(-half_k, half_k + 1)]
            ksum = sum(ker)
            ker = [v / ksum for v in ker]
            n = len(R_true)
            R_obs = []
            for i in range(n):
                acc = 0.0
                for k_idx, w in enumerate(ker):
                    j = min(n - 1, max(0, i + k_idx - half_k))
                    acc += w * R_true[j]
                R_obs.append(acc)

        lin_drop = [1.0 - r / R_blank for r in R_obs]
        od = [-math.log10(max(1e-5, r / R_blank)) for r in R_obs]
        km0 = km_remission(saunderson_inverse(R_blank))
        km = [km_remission(saunderson_inverse(r)) - km0 for r in R_obs]

        results.append({
            "psf_sigma_mm": sb,
            "peak_lin": max(lin_drop),
            "auc_lin": sum(lin_drop) * dx,
            "peak_od": max(od),
            "auc_od": sum(od) * dx,
            "peak_km": max(km),
            "auc_km": sum(km) * dx,
        })

    base = results[0]
    for r in results:
        for k in ["peak_lin", "auc_lin", "peak_od", "auc_od", "peak_km", "auc_km"]:
            r[k + "_rel"] = r[k] / base[k]
    return results


def run_benchmark_for_conjugate(conjugate_type, test_concs, spds, cams, patches, patch_gt_lin_srgb, cie_cmf):
    d65 = spds["D65_Daylight"]
    cam_ref = cams["Phone_A_Neutral"]
    blank_dry_spec = membrane_reflectance_spectrum(0.0, conjugate_type, wet=False)
    neutral_names = [n for n in patches if patches[n]["type"] == "neutral"]
    standard_label_names = [n for n in patches if patches[n]["type"] in ("neutral", "color")]
    witness_key = "Ref_NanoAct_Matched" if conjugate_type == "NanoAct_Red" else "Ref_AuNP_Matched"

    # Compute ideal D65 B-to-G KM scale factor for Dual-Channel G->B HDR at c = 1.60
    sp_mid = membrane_reflectance_spectrum(1.60, conjugate_type, wet=False)
    gt_bg_srgb = xyz_to_lin_srgb(compute_canonical_xyz(blank_dry_spec, d65, cie_cmf))
    gt_mid_srgb = xyz_to_lin_srgb(compute_canonical_xyz(sp_mid, d65, cie_cmf))
    km_g_mid = km_remission(saunderson_inverse(gt_mid_srgb[1])) - km_remission(saunderson_inverse(gt_bg_srgb[1]))
    km_b_mid = km_remission(saunderson_inverse(gt_mid_srgb[2])) - km_remission(saunderson_inverse(gt_bg_srgb[2]))
    b_to_g_scale = km_g_mid / max(1e-4, km_b_mid)

    # Dense calibration grid up to c = 8.0 for ultra-dark NanoAct Control/Test lines
    dense_concs = [0.00] + [0.02 * i for i in range(1, 200)] + [4.0 + 0.05 * i for i in range(1, 81)]

    def eval_scene(E_spd, cam, exp_gain, glare, awb_gains, ccm, target_concs):
        obs_patches = {
            pname: capture_pixel(patches[pname]["spec"], E_spd, cam, exp_gain, glare, awb_gains, ccm)
            for pname in patches
        }
        wedge_R = [patches[n]["R_nom"] for n in neutral_names]
        wedge_y = [[obs_patches[n][ch] for n in neutral_names] for ch in range(3)]

        lin_patches = {
            pname: [pchip_eval(obs_patches[pname][ch], wedge_y[ch], wedge_R) for ch in range(3)]
            for pname in patches
        }

        X_lin_std = [lin_patches[p] for p in standard_label_names]
        X_rp_std = [root_poly_features_deg2(lin_patches[p]) for p in standard_label_names]
        Y_std = [patch_gt_lin_srgb[p] for p in standard_label_names]
        W_ccm3 = ridge_regression(X_lin_std, Y_std, lam=1e-4)
        W_rp = ridge_regression(X_rp_std, Y_std, lam=1e-4)

        obs_bg = capture_pixel(blank_dry_spec, E_spd, cam, exp_gain, glare, awb_gains, ccm)
        lin_bg = [pchip_eval(obs_bg[ch], wedge_y[ch], wedge_R) for ch in range(3)]
        bg_ccm3 = [sum(lin_bg[j] * W_ccm3[j][d] for j in range(3)) for d in range(3)]
        f_bg = root_poly_features_deg2(lin_bg)
        bg_rp = [sum(f_bg[j] * W_rp[j][d] for j in range(6)) for d in range(3)]

        f_wit = root_poly_features_deg2(lin_patches[witness_key])
        wit_rp = [sum(f_wit[j] * W_rp[j][d] for j in range(6)) for d in range(3)]
        km_wit_obs = km_remission(saunderson_inverse(wit_rp[1])) - km_remission(saunderson_inverse(bg_rp[1]))
        km_wit_gt = (
            km_remission(saunderson_inverse(patch_gt_lin_srgb[witness_key][1]))
            - km_remission(saunderson_inverse(gt_bg_srgb[1]))
        )
        metamerism_gain = km_wit_gt / max(1e-5, km_wit_obs)

        out = []
        for c_val in target_concs:
            sp_line = membrane_reflectance_spectrum(c_val, conjugate_type, wet=False)
            obs_ln = capture_pixel(sp_line, E_spd, cam, exp_gain, glare, awb_gains, ccm)

            m1 = 1.0 - obs_ln[1] / max(1e-5, obs_bg[1])
            r_ratio = inv_srgb(obs_ln[1]) / max(1e-5, inv_srgb(obs_bg[1]))
            m2 = -math.log10(max(1e-5, r_ratio))

            lin_ln = [pchip_eval(obs_ln[ch], wedge_y[ch], wedge_R) for ch in range(3)]
            m3 = km_remission(saunderson_inverse(lin_ln[1])) - km_remission(saunderson_inverse(lin_bg[1]))

            ln_ccm3 = [sum(lin_ln[j] * W_ccm3[j][d] for j in range(3)) for d in range(3)]
            m4 = km_remission(saunderson_inverse(ln_ccm3[1])) - km_remission(saunderson_inverse(bg_ccm3[1]))

            f_ln = root_poly_features_deg2(lin_ln)
            ln_rp = [sum(f_ln[j] * W_rp[j][d] for j in range(6)) for d in range(3)]
            m5 = km_remission(saunderson_inverse(ln_rp[1])) - km_remission(saunderson_inverse(bg_rp[1]))

            # M5b: Dual-Channel G->B HDR (blends Green KM -> scaled Blue KM when G drops near 8-bit floor)
            m5b = dual_hdr_km(ln_rp, bg_rp, b_to_g_scale=b_to_g_scale)

            # M6: M5b + Matched Conjugate Witness
            m6 = m5b * metamerism_gain

            out.append({
                "M1_fia_srgb": m1,
                "M2_nominal_od": m2,
                "M3_wedge_km": m3,
                "M4_wedge_ccm3_km": m4,
                "M5_wedge_rootpoly_km": m5,
                "M5b_rootpoly_dual_hdr": m5b,
                "M6_matched_witness_hdr": m6,
            })
        return out

    methods = [
        "M1_fia_srgb",
        "M2_nominal_od",
        "M3_wedge_km",
        "M4_wedge_ccm3_km",
        "M5_wedge_rootpoly_km",
        "M5b_rootpoly_dual_hdr",
        "M6_matched_witness_hdr",
    ]
    ref_curves_raw = eval_scene(d65, cam_ref, 0.90, 0.0, None, cam_ref["ccm_base"], dense_concs)
    calib_curves = {m: [row[m] for row in ref_curves_raw] for m in methods}

    conditions = [
        ("Nominal", 0.90, 0.00),
        ("Dim_UnderExp", 0.58, 0.04),
        ("Glare_10pct", 0.82, 0.10),
    ]

    rows = []
    for ill_name, E_spd in spds.items():
        for cam_name, cam in cams.items():
            ccm = [row[:] for row in cam["ccm_base"]]
            if ill_name == "Incandescent_2856K":
                ccm[1][0] -= 0.08
                ccm[1][1] += 0.10
                ccm[1][2] -= 0.02
            elif ill_name == "Fluorescent_Office":
                ccm[1][1] -= 0.06
                ccm[1][0] += 0.03
                ccm[1][2] += 0.03

            R_ssf, G_ssf, B_ssf = cam["ssf"]
            w_r = sum(E_spd[i] * R_ssf[i] for i in range(len(LAMBDAS))) * DL
            w_g = sum(E_spd[i] * G_ssf[i] for i in range(len(LAMBDAS))) * DL
            w_b = sum(E_spd[i] * B_ssf[i] for i in range(len(LAMBDAS))) * DL
            awb_err = [1.04, 1.00, 0.95] if "Incandescent" in ill_name else ([0.96, 1.03, 1.02] if "Fluorescent" in ill_name else [1.0, 1.0, 1.0])
            awb_gains = [awb_err[0] / w_r, awb_err[1] / w_g, awb_err[2] / w_b]

            for cond_name, exp_gain, glare in conditions:
                res_list = eval_scene(E_spd, cam, exp_gain, glare, awb_gains, ccm, [c for _, c in test_concs])
                for (c_label, c_true), res in zip(test_concs, res_list):
                    row = {
                        "conjugate": conjugate_type,
                        "conc_label": c_label,
                        "conc_true": c_true,
                        "illuminant": ill_name,
                        "camera": cam_name,
                        "condition": cond_name,
                    }
                    for m in methods:
                        sig = res[m]
                        c_hat = invert_monotone_lookup(sig, dense_concs, calib_curves[m], c_cap=10.0)
                        row[m + "_sig"] = sig
                        row[m + "_chat"] = c_hat
                        row[m + "_rel_err_pct"] = 100.0 * (c_hat - c_true) / c_true
                    rows.append(row)

    summary = {}
    sum_rows = []
    for c_label, c_true in test_concs:
        rows_c = [r for r in rows if r["conc_label"] == c_label]
        summary[c_label] = {}
        for m in methods:
            chats = [r[m + "_chat"] for r in rows_c]
            errs = [r[m + "_rel_err_pct"] for r in rows_c]
            mean_c = sum(chats) / len(chats)
            std_c = math.sqrt(sum((v - mean_c) ** 2 for v in chats) / len(chats))
            cv_pct = 100.0 * std_c / max(1e-9, mean_c)
            rmse_pct = math.sqrt(sum(e * e for e in errs) / len(errs))
            max_abs_pct = max(abs(e) for e in errs)
            summary[c_label][m] = {
                "mean_chat": mean_c,
                "cv_pct": cv_pct,
                "rmse_pct": rmse_pct,
                "max_abs_err_pct": max_abs_pct,
            }
            sum_rows.append({
                "conjugate": conjugate_type,
                "conc_label": c_label,
                "conc_true": c_true,
                "method": m,
                "cv_pct": cv_pct,
                "rmse_pct": rmse_pct,
                "max_abs_err_pct": max_abs_pct,
                "mean_chat": mean_c,
            })
    return rows, summary, sum_rows, b_to_g_scale


def main():
    out_dir = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "data"))
    os.makedirs(out_dir, exist_ok=True)

    spds = build_illuminants()
    cams = build_cameras()
    cie_cmf = build_cie_cmf()
    patches = build_reference_label_patches()
    d65 = spds["D65_Daylight"]

    patch_gt_lin_srgb = {
        n: xyz_to_lin_srgb(compute_canonical_xyz(patches[n]["spec"], d65, cie_cmf))
        for n in patches
    }

    # --- Experiment 1: Dose-Response Curves for NanoAct Red (0.0 .. 5.0, covering dark Control/Test!) ---
    concs = [0.0, 0.03, 0.08, 0.15, 0.25, 0.45, 0.70, 1.05, 1.50, 2.10, 2.90, 3.80, 5.00]
    dose_rows = []
    cam_ref = cams["Phone_A_Neutral"]
    blank_dry_spec = membrane_reflectance_spectrum(0.0, "NanoAct_Red", wet=False)
    blank_wet_spec = membrane_reflectance_spectrum(0.0, "NanoAct_Red", wet=True)

    # Ideal B-to-G scale for NanoAct Red
    sp_mid = membrane_reflectance_spectrum(1.60, "NanoAct_Red", wet=False)
    gt_bg_srgb = xyz_to_lin_srgb(compute_canonical_xyz(blank_dry_spec, d65, cie_cmf))
    gt_mid_srgb = xyz_to_lin_srgb(compute_canonical_xyz(sp_mid, d65, cie_cmf))
    b_to_g_nano = (
        (km_remission(saunderson_inverse(gt_mid_srgb[1])) - km_remission(saunderson_inverse(gt_bg_srgb[1])))
        / max(1e-4, km_remission(saunderson_inverse(gt_mid_srgb[2])) - km_remission(saunderson_inverse(gt_bg_srgb[2])))
    )

    idx546 = (546 - 380) // 2
    for c in concs:
        spec_dry = membrane_reflectance_spectrum(c, "NanoAct_Red", wet=False)
        spec_wet = membrane_reflectance_spectrum(c, "NanoAct_Red", wet=True)
        km_true = km_remission(saunderson_inverse(spec_dry[idx546])) - km_remission(saunderson_inverse(blank_dry_spec[idx546]))

        bg_dry = capture_pixel(blank_dry_spec, d65, cam_ref, 0.90, 0.0)
        ln_dry = capture_pixel(spec_dry, d65, cam_ref, 0.90, 0.0)
        fia_srgb_dry = 1.0 - ln_dry[1] / max(1e-5, bg_dry[1])
        rg_ratio = inv_srgb(ln_dry[1]) / max(1e-5, inv_srgb(bg_dry[1]))
        rb_ratio = inv_srgb(ln_dry[2]) / max(1e-5, inv_srgb(bg_dry[2]))
        lin_drop = 1.0 - rg_ratio
        od_g = -math.log10(max(1e-5, rg_ratio))
        km_g_dry = km_remission(saunderson_inverse(rg_ratio * 0.92)) - km_remission(saunderson_inverse(0.92))
        km_hdr_dry = dual_hdr_km([0.92, rg_ratio * 0.92, rb_ratio * 0.92], [0.92, 0.92, 0.92], b_to_g_scale=b_to_g_nano)

        bg_wet = capture_pixel(blank_wet_spec, d65, cam_ref, 0.90, 0.0)
        ln_wet = capture_pixel(spec_wet, d65, cam_ref, 0.90, 0.0)
        rg_wet = inv_srgb(ln_wet[1]) / max(1e-5, inv_srgb(bg_wet[1]))
        km_g_wet = km_remission(saunderson_inverse(rg_wet * 0.85)) - km_remission(saunderson_inverse(0.85))

        bg_gl = capture_pixel(blank_dry_spec, d65, cam_ref, 0.82, 0.10)
        ln_gl = capture_pixel(spec_dry, d65, cam_ref, 0.82, 0.10)
        rg_gl = inv_srgb(ln_gl[1]) / max(1e-5, inv_srgb(bg_gl[1]))
        km_g_gl = km_remission(saunderson_inverse(rg_gl * 0.92)) - km_remission(saunderson_inverse(0.92))

        dose_rows.append({
            "conc": c,
            "km_true_546": km_true,
            "fia_srgb_drop_dry": fia_srgb_dry,
            "lin_drop_dry": lin_drop,
            "od_g_dry": od_g,
            "km_g_dry": km_g_dry,
            "km_hdr_dry": km_hdr_dry,
            "km_g_wet": km_g_wet,
            "km_g_glare10_uncorr": km_g_gl,
        })

    # --- Experiment 2: Full 45-Context Benchmark for BOTH NanoAct Red & AuNP 40nm ---
    nano_concs = [("Weak_0.12", 0.12), ("Moderate_0.65", 0.65), ("Strong_1.60", 1.60), ("UltraDark_4.00", 4.00)]
    aunp_concs = [("Weak_0.12", 0.12), ("Moderate_0.65", 0.65), ("Strong_1.60", 1.60)]

    nano_rows, nano_sum, nano_sum_rows, _ = run_benchmark_for_conjugate(
        "NanoAct_Red", nano_concs, spds, cams, patches, patch_gt_lin_srgb, cie_cmf
    )
    aunp_rows, aunp_sum, aunp_sum_rows, _ = run_benchmark_for_conjugate(
        "AuNP_40nm", aunp_concs, spds, cams, patches, patch_gt_lin_srgb, cie_cmf
    )

    # --- Experiment 3: Pure Linear Sensor Metamerism across 4 conjugates ---
    metamerism_rows = []
    for conj, ch_idx in [("NanoAct_Red", 1), ("AuNP_40nm", 1), ("Blue_Latex", 0), ("Carbon_NP", 1)]:
        sp_blank = membrane_reflectance_spectrum(0.0, conj, wet=False)
        sp_line = membrane_reflectance_spectrum(0.65, conj, wet=False)
        for ill_name, E_spd in spds.items():
            ssf = cams["Phone_A_Neutral"]["ssf"][ch_idx]
            R_w = sum(E_spd[i] * ssf[i] for i in range(len(LAMBDAS))) * DL
            R_bg = sum(E_spd[i] * sp_blank[i] * ssf[i] for i in range(len(LAMBDAS))) * DL / R_w
            R_ln = sum(E_spd[i] * sp_line[i] * ssf[i] for i in range(len(LAMBDAS))) * DL / R_w
            km_val = km_remission(saunderson_inverse(R_ln)) - km_remission(saunderson_inverse(R_bg))
            metamerism_rows.append({
                "conjugate": conj,
                "illuminant": ill_name,
                "channel": ["R", "G", "B"][ch_idx],
                "km_raw_linear": km_val,
            })

    # --- Experiment 4: Optical PSF Blur & Jensen's Inequality ---
    blur_rows = simulate_blur_jensen_experiment()

    # Save CSVs & JSON
    def write_csv(path, rows):
        with open(path, "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
            w.writeheader()
            w.writerows(rows)

    write_csv(os.path.join(out_dir, "dose_response.csv"), dose_rows)
    write_csv(os.path.join(out_dir, "benchmark_rows.csv"), nano_rows)
    write_csv(os.path.join(out_dir, "benchmark_summary.csv"), nano_sum_rows)
    write_csv(os.path.join(out_dir, "benchmark_rows_aunp.csv"), aunp_rows)
    write_csv(os.path.join(out_dir, "benchmark_summary_aunp.csv"), aunp_sum_rows)
    write_csv(os.path.join(out_dir, "blur_jensen.csv"), blur_rows)
    write_csv(os.path.join(out_dir, "metamerism.csv"), metamerism_rows)

    spec_nano = membrane_reflectance_spectrum(0.65, "NanoAct_Red", wet=False)
    spec_aunp = membrane_reflectance_spectrum(0.65, "AuNP_40nm", wet=False)
    spec_blue = membrane_reflectance_spectrum(0.65, "Blue_Latex", wet=False)
    spec_carb = membrane_reflectance_spectrum(0.65, "Carbon_NP", wet=False)

    spec_rows = []
    for i, l in enumerate(LAMBDAS):
        spec_rows.append({
            "lambda_nm": l,
            "E_D65": spds["D65_Daylight"][i],
            "E_Cloudy": spds["Cloudy_7800K"][i],
            "E_Incandescent": spds["Incandescent_2856K"][i],
            "E_Fluorescent": spds["Fluorescent_Office"][i],
            "E_PhoneLED": spds["Phone_White_LED"][i],
            "R_Blank": blank_dry_spec[i],
            "R_NanoActRed": spec_nano[i],
            "R_AuNP": spec_aunp[i],
            "R_BlueLatex": spec_blue[i],
            "R_Carbon": spec_carb[i],
            "R_RedInk": patches["Color_Red"]["spec"][i],
            "R_MagentaInk": patches["Color_Magenta"]["spec"][i],
            "SSF_R": cams["Phone_A_Neutral"]["ssf"][0][i],
            "SSF_G": cams["Phone_A_Neutral"]["ssf"][1][i],
            "SSF_B": cams["Phone_A_Neutral"]["ssf"][2][i],
        })
    write_csv(os.path.join(out_dir, "spectra.csv"), spec_rows)

    payload = {
        "lambdas": LAMBDAS,
        "dose_response_nanoact": dose_rows,
        "benchmark_summary_nanoact": nano_sum,
        "benchmark_summary_aunp": aunp_sum,
        "metamerism_rows": metamerism_rows,
        "blur_jensen": blur_rows,
    }
    with open(os.path.join(out_dir, "simulation_results.json"), "w") as f:
        json.dump(payload, f, indent=2)

    methods = [
        "M1_fia_srgb",
        "M2_nominal_od",
        "M3_wedge_km",
        "M4_wedge_ccm3_km",
        "M5_wedge_rootpoly_km",
        "M5b_rootpoly_dual_hdr",
        "M6_matched_witness_hdr",
    ]
    print("=== NANOACT RED (340 nm CNB) — RECOVERED CONCENTRATION ACROSS 45 CONTEXTS ===")
    for c_label, c_true in nano_concs:
        print(f"\n--- NanoAct Red {c_label} (True c = {c_true:.2f}) ---")
        for m in methods:
            s = nano_sum[c_label][m]
            print(
                f"  {m:25s} | mean_c={s['mean_chat']:.3f} | "
                f"CV={s['cv_pct']:5.1f}% | RMSE={s['rmse_pct']:5.1f}% | MaxErr={s['max_abs_err_pct']:5.1f}%"
            )

    print("\n=== PURE LINEAR SENSOR ILLUMINANT METAMERISM CV (5 Lights, Zero ISP) ===")
    for conj in ["NanoAct_Red", "AuNP_40nm", "Blue_Latex", "Carbon_NP"]:
        vals = [r["km_raw_linear"] for r in metamerism_rows if r["conjugate"] == conj]
        mn = sum(vals) / len(vals)
        sd = math.sqrt(sum((v - mn) ** 2 for v in vals) / len(vals))
        print(f"  {conj:12s}: mean_KM={mn:.4f}, CV={100*sd/mn:4.2f}%, range=[{min(vals):.4f}, {max(vals):.4f}]")


if __name__ == "__main__":
    main()
