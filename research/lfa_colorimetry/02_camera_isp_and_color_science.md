# 02. Smartphone Camera Radiometry, ISP Distortions & Color Science

> **Scope:** Bayer spectral sensitivities, the Luther–Ives condition, Auto White Balance (von Kries), CCT-dependent Color Correction Matrices (CCM), nonlinear Camera Response Functions (CRF / S-curves / Local Tone Mapping), WebRTC/JPEG traps, and Finlayson Root-Polynomial color correction.

![Figure 4. Forward Smartphone ISP Pipeline vs. Strict Non-Commutative Inverse Order](figures/fig04_camera_isp_distortion.svg)

---

## 1. Why Consumer Smartphones Are Terrible Photometers Out of the Box

A scientific monochrome microscope camera (like an sCMOS or cooled CCD) is designed to be a **linear radiometer**: twice the photons equals twice the ADU count. A smartphone camera is engineered for the exact opposite goal—**perceptual preference rendering**. Between the silicon photodiodes and the RGBA8 frame delivered to `fia` via WebRTC or JPEG, the smartphone Image Signal Processor (ISP) runs a chain of undocumented, dynamic, scene-adaptive transformations (Karaimer & Brown, 2016):

$$\mathbf{y} = Q_8\!\Big(\underbrace{\mathbf{f}_{\text{LTM / CRF}}}_{\substack{\text{S-curve + gamma} \\ \text{+ local HDR}}}\!\Big(\underbrace{\mathbf{M}_{\text{CCM}}(\text{CCT})}_{\substack{\text{3×3 channel} \\ \text{cross-talk}}}\;\underbrace{\mathbf{D}_{\text{AWB}}(\text{scene})}_{\substack{\text{R,G,B gains} \\ \text{+ AE exposure}}}\;\boldsymbol{\rho}_{\text{RAW}}\Big)\Big)$$

Notice the fundamental mathematical property of this pipeline: **the operators do NOT commute!**
- You **cannot** apply a linear color matrix $\mathbf{M}^{-1}$ directly to sRGB/gamma-encoded pixels $\mathbf{y}$ because $\mathbf{M}^{-1} \mathbf{f}(\mathbf{x}) \neq \mathbf{f}(\mathbf{M}^{-1}\mathbf{x})$.
- You **must** peel the onion strictly from the outside in: **(1) invert $\mathbf{f}_{\text{CRF}}$ first**, then **(2) invert $\mathbf{M}_{\text{CCM}} \cdot \mathbf{D}_{\text{AWB}}$ in linear light space**, and only *then* apply **(3) optical shading division and Kubelka–Munk**.

---

## 2. Stage-by-Stage Mathematical Dissection of the Camera Pipeline

### 2.1 Sensor Spectral Sensitivity Functions (SSFs) & The Luther–Ives Condition
Each smartphone model (iPhone 15 vs. Pixel 8 vs. budget Android) uses a different CMOS sensor and Bayer dye filter set with spectral sensitivity curves $S_R(\lambda), S_G(\lambda), S_B(\lambda)$ (typically $\sim 70\text{–}90\text{ nm}$ FWHM with significant inter-channel overlap; see **Figure 2C**).

In color science, a camera is strictly colorimetric (zero camera-eye metamerism) **if and only if** its sensor sensitivities satisfy the **Luther–Ives condition**: there exists an invertible $3\times 3$ matrix $\mathbf{T}$ such that
$$\begin{bmatrix} S_R(\lambda) \\ S_G(\lambda) \\ S_B(\lambda) \end{bmatrix} = \mathbf{T} \begin{bmatrix} \bar{x}(\lambda) \\ \bar{y}(\lambda) \\ \bar{z}(\lambda) \end{bmatrix} \qquad \forall\,\lambda$$

**No real smartphone sensor satisfies the Luther–Ives condition** (manufacturers broaden and shift filters to maximize quantum efficiency and low-light SNR). However, Jiang et al. (2013) proved by measuring 28 diverse digital cameras that real-world camera SSFs live in a **remarkably low-dimensional (~2D) convex subspace**—meaning that a modest set of well-chosen color patches in the scene can accurately map almost any phone's linear RGB into a canonical CIE XYZ / D65 linear sRGB space.

### 2.2 Auto Exposure (AE) & Auto White Balance (AWB / von Kries)
AWB estimates the scene illuminant chromaticity and multiplies the three raw channels by scalar diagonal gains:
$$\mathbf{D}_{\text{AWB}} = \tau \cdot \operatorname{diag}(g_R, g_G, g_B)$$

- **Why AWB alone is dangerous:** AWB guesses the illuminant from scene statistics (e.g., gray-world, skin-tone, or neural priors). Changing the tabletop color behind the LFA strip (wood desk vs. blue lab mat vs. stainless steel) shifts $(g_R, g_G, g_B)$ unpredictably!
- **Why AE clipping is fatal:** White plastic LFA cassettes surrounded by a dark desk fool phone AE into overexposing the white nitrocellulose right up to pixel value `255` (hard highlight clipping), destroying the blank membrane reference $I_{\text{bg}}$! Surrounding the readout window with a **matte neutral 50% gray calibration label** stabilizes AE right into the mid-tone linear sweet spot.

### 2.3 The Hidden Killer: CCT-Dependent Color Correction Matrices (CCM)
After AWB, the ISP multiplies by a $3 \times 3$ **Color Correction Matrix** $\mathbf{M}_{\text{CCM}}$ to map raw sensor space to linear sRGB/Display-P3 *and* boost perceptual saturation (consumers prefer vivid reds and greens!).

A typical flagship phone CCM looks like our simulated `Phone_B_Punchy`:
$$\mathbf{M}_{\text{CCM}} = \begin{bmatrix} +1.68 & -0.52 & -0.16 \\ -0.26 & +1.54 & -0.28 \\ -0.08 & -0.38 & +1.46 \end{bmatrix}$$

Now look closely at the **Green row** when imaging two different objects:

1. **On a neutral gray calibration patch** ($\rho_R = \rho_G = \rho_B = \rho$):
   $$G_{\text{out}} = (-0.26 + 1.54 - 0.28)\,\rho = 1.00\,\rho$$
   **Every valid CCM has rows that sum to 1.0 so grays stay gray!** Therefore, **a neutral grayscale step wedge is 100% mathematically blind to the off-diagonal terms of $\mathbf{M}_{\text{CCM}}$!**

2. **On a red/magenta AuNP test line** (high red reflectance $\rho_R \approx 0.75$, low green reflectance $\rho_G \approx 0.25$, moderate blue $\rho_B \approx 0.35$):
   $$G_{\text{out}} = -0.26(0.75) + 1.54(0.25) - 0.28(0.35) = -0.195 + 0.385 - 0.098 = \mathbf{0.092}$$
   Compare the true green reflectance ($0.25$) against what `Phone_B`'s Green channel reports ($0.092$) — **a 2.7× artificial drop in apparent green reflectance!!** Even worse, **$\mathbf{M}_{\text{CCM}}$ changes dynamically with the phone's estimated Correlated Color Temperature (CCT)** (dual-illuminant D65/A interpolation inside the ISP), and strong negative off-diagonals can clip saturated AuNP lines all the way down to `G = 0`!

> **Major Takeaway (Verified in Simulation, Figure 7):**
> In our 45-context benchmark, correcting ONLY with a 6-step grayscale wedge (`M3_wedge_km`) cut moderate-line concentration RMSE from **79.1% → 22.3%**, leaving a huge 22% residual entirely caused by Phone B's CCM cross-talk! Adding chromatic swatches (`M4` / `M5`) immediately crushed that residual down to **3.6% RMSE**!

### 2.4 Nonlinear Camera Response Functions (CRF), S-Curves & Local Tone Mapping (HDR)
The standard sRGB Electro-Optical Transfer Function (EOTF) is:
$$f_{\text{sRGB}}(x) = \begin{cases} 12.92\,x & x \le 0.0031308 \\ 1.055\,x^{1/2.4} - 0.055 & x > 0.0031308 \end{cases}$$

If phones strictly used $f_{\text{sRGB}}$, simply inverting it (`inv_srgb(y)`) would linearize every image. **They don't.** Grossberg & Nayar (2003) compiled the Database of Response Functions (DoRF) and showed that real cameras apply proprietary **S-curves** (boosting midtone contrast while rolling off shadows and highlights). Worse still, modern smartphones apply **Local Tone Mapping (LTM) / Smart HDR**, where the effective tone curve depends on the local spatial neighborhood brightness:
$$y(\mathbf{x}) = f_{\text{local}}\!\big(x_{\text{lin}}(\mathbf{x})\;;\; \bar{x}_{\text{neighborhood}}(\mathbf{x})\big)$$

**Two critical consequences:**
1. **Why nominal $\gamma = 2.2$ (`M2_nominal_od`) completely failed in our simulation (RMSE 79.4% vs 79.1% for raw sRGB!):** Assuming $\gamma = 2.2$ fails to invert `Phone_B`'s S-curve, `Phone_C`'s highlight roll-off, exposure shifts, *and* veiling glare. Worse, on a single channel without a reference, replacing $1 - y/y_0$ with $-\log(y^{2.2}/y_0^{2.2})$ is just a monotonic 1D relabeling—once you invert its own calibration curve, it produces the *exact same* corrupted concentration errors!
2. **Why the neutral step wedge must sit immediately adjacent ($< 4\text{ mm}$) to the nitrocellulose strip:** Putting the 6-step matte neutral wedge right next to the strip forces the smartphone's LTM / Smart HDR spatial filter to apply the **same local tone curve** to both the wedge and the test/control lines.

### 2.5 Additional WebRTC / Browser Capture Hazards (`fia` Specific)
Because `fia` runs inside mobile browsers (WebRTC `<video>` → Canvas2D RGBA8) as well as native/USB cameras, watch out for three sneaky browser-level effects:
1. **4:2:0 YCbCr Chroma Subsampling:** Video streams (WebRTC / H.264 / VP8) and standard JPEGs encode luma $Y$ at full resolution but downsample chroma $(C_b, C_r)$ by **2× horizontally and 2× vertically**. For narrow test lines ($< 10\text{ px}$ wide when zoomed out), chroma subsampling smears the red/magenta hue across adjacent white flanks, reducing apparent green-channel depth! **Fix:** Enforce minimum physical zoom (`px_per_mm >= 12`, so a $1\text{ mm}$ line is $\ge 12\text{ px}$ wide—6× wider than a 2 px chroma block!).
2. **Unsharp Masking / Edge Sharpening Halos:** Smartphone ISPs apply unsharp masking around high-contrast edges, creating artificial bright "overshoot" halos right on the shoulders of dark Control/Test lines. `fia`'s Warrick shoulder-finding algorithm and Step-2 local ALS baseline already mitigate minor shoulder overshoot, and avoiding extreme digital zoom minimizes ISP sharpening artifacts.
3. **Display-P3 Wide Gamut Color Spaces:** Modern iPhones capture in Display-P3, which browsers either convert to sRGB or pass through with wider primaries. Because our adjacent calibration label fits the full mapping directly from observed channel values to canonical D65 linear sRGB, **Display-P3 vs. sRGB differences are automatically absorbed and cancelled by the label's Root-Polynomial CCM!**

---

## 3. RAW/DNG Capture vs. Calibrated WebRTC RGBA8

| Dimension | Native App Linear RAW (DNG) | Browser WebRTC / JPEG + Adjacent Calibration Label |
| :--- | :--- | :--- |
| **Tone Curve / LTM** | Strictly linear (zero S-curve, zero LTM) | Nonlinear + LTM, **cancelled per-frame by adjacent 6-step neutral wedge (PCHIP)** |
| **Bit Depth** | 10–14 bit (no shadow/highlight banding) | 8 bit (requires avoiding clipping & staying in `[25..235]` via 50% gray surround) |
| **CCM Cross-Talk** | Absent in RAW (pure Bayer) | Present, **cancelled per-frame by label chromatic swatches (Root-Poly CCM)** |
| **Chroma Subsampling** | None (full Bayer demosaic) | 4:2:0 in video (mitigated by `px_per_mm >= 12`) |
| **Cross-Platform Deployment** | Hard (no iOS/Android web API for RAW; native Camera2/AVFoundation required; fragmented across budget Androids) | **Universal** — works on any phone with a browser (`fia` WASM PWA!), zero install, 30–60 FPS live guidance |

**Strategic Verdict:** If you ever build a dedicated native iOS/Android clinical app, capturing 12-bit linear DNG (as in Nixon et al., 2020) eliminates CRF/LTM/sharpening at the source—though you *still* need an in-frame reference for illuminant SPD, sensor SSF, glare, and scale! For universal "any phone anywhere" deployment (including `fia`'s WASM browser engine), **an adjacent matte calibration label mathematically recovers linear calibrated reflectance directly from 8-bit WebRTC/JPEG frames to ~3–4% concentration RMSE**.

---

## 4. Finlayson's Root-Polynomial Color Correction (Why It Beats 3×3 CCM and Standard Polynomials)

Once the neutral step wedge linearizes the three channels to $\mathbf{r} = [r, g, b]^T$ (removing CRF, exposure offset, and uniform flare), we must map $\mathbf{r}$ from the unknown phone+illuminant space to canonical D65 linear sRGB $\mathbf{c}_{\text{D65}} = [R_{\text{D65}}, G_{\text{D65}}, B_{\text{D65}}]^T$.

Why does a standard $3\times 3$ linear CCM (`M4`: RMSE 13.8% on Moderate, 23.2% on Strong) fall short of **Finlayson's Degree-2 Root-Polynomial Color Correction (RPCC)** (`M5`: RMSE **3.6%** on Moderate, **4.9%** on Strong)?

1. **Limits of a $3\times 3$ Linear Matrix:** Because camera SSFs violate the Luther–Ives condition and illuminant spectra vary non-uniformly across each filter band, the optimal mapping between camera RGB and D65 sRGB is slightly curved in chromaticity space.
2. **Why Standard Degree-2 Polynomials Fail:** Expanding to $[r, g, b, r^2, g^2, b^2, rg, gb, rb]^T$ breaks **homogeneity (exposure scaling)**: if lighting dims by a factor $\alpha$, linear terms scale by $\alpha$ while quadratic terms scale by $\alpha^2$, causing catastrophic hue shifts whenever local shading $g(\mathbf{x})$ differs between the label swatches and the LFA strip!
3. **Finlayson, Mackiewicz & Hurlbert (2015) Solution:** Take the **square root** of degree-2 cross-terms:
   $$\boldsymbol{\phi}_2(\mathbf{r}) = \begin{bmatrix} r,\; g,\; b,\; \sqrt{rg},\; \sqrt{gb},\; \sqrt{rb} \end{bmatrix}^T \in \mathbb{R}^6$$
   Check its exposure scaling under any multiplicative shading factor $\alpha > 0$:
   $$\boldsymbol{\phi}_2(\alpha \mathbf{r}) = \begin{bmatrix} \alpha r,\; \alpha g,\; \alpha b,\; \sqrt{\alpha^2 rg},\; \sqrt{\alpha^2 gb},\; \sqrt{\alpha^2 rb} \end{bmatrix}^T = \alpha\,\boldsymbol{\phi}_2(\mathbf{r})$$
   **Exact homogeneity of degree 1!** Every pixel on the strip scales strictly linearly with local illumination intensity $g(\mathbf{x})$, so dividing by the local blank membrane shading profile $g(\mathbf{x})$ stays exact—while the 3 extra root cross-terms capture the curved inter-channel cross-talk and spectral-shift compensation!

With 13 reference patches on our label (6 neutral + 7 chromatic), solving the regularized $6 \times 3$ ridge regression
$$\mathbf{W}_{\text{RP}} = \arg\min_{\mathbf{W} \in \mathbb{R}^{6\times 3}} \left\| \boldsymbol{\Phi}\mathbf{W} - \mathbf{C}_{\text{D65}} \right\|_F^2 + \lambda \|\mathbf{W}\|_F^2$$
requires inverting only a tiny **$6 \times 6$ positive-definite matrix** ($< 0.02\text{ ms}$ in C++17 WASM, zero external dependencies!).

---

*Next: [03_illumination_glare_and_flash.md](03_illumination_glare_and_flash.md) — Lighting physics, specular glare, and the definitive engineering analysis of smartphone flash.*
