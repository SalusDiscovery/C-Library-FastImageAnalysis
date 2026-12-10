# 01. Forward Optical Model of a Lateral Flow Assay (LFA) Strip

> **Scope:** First-principles radiometry, turbid-medium radiative transfer (Kubelka–Munk + Saunderson), nanoparticle conjugate spectroscopy, wet vs. dry scattering physics, and optical PSF / Jensen's inequality bias.

![Figure 1. End-to-End Physical and Radiometric Forward Model](figures/fig01_end_to_end_light_path.svg)

---

## 1. The Master Radiometric Equation

When a smartphone images an LFA strip at spatial coordinate $\mathbf{x} = (x, y)$ along the nitrocellulose membrane, the linear sensor response $\rho_c(\mathbf{x})$ in Bayer color channel $c \in \{R, G, B\}$ is the spectral integral over visible wavelengths $\lambda \in [380, 720]\text{ nm}$:

$$\rho_c(\mathbf{x}) = \tau \cdot V(\mathbf{x}) \int_{380}^{720} \Big[\big(g(\mathbf{x}) \cdot E(\lambda) \cdot R_{\text{total}}(\lambda, \mathbf{x})\big) * h_{\text{PSF}}(\mathbf{x})\Big]\, S_c(\lambda)\, d\lambda \;+\; L_{\text{flare}, c}(\mathbf{x}) \;+\; \eta_c(\mathbf{x})$$

where:
- $\tau$: camera exposure product (shutter time $\times$ analog ISO gain $\times$ aperture transmission $1/N^2$).
- $V(\mathbf{x}) \propto \cos^4\theta(\mathbf{x})$: lens optical vignetting and shading.
- $g(\mathbf{x})$: spatial irradiance non-uniformity across the strip (directional shadows, lamp angle, or inverse-square flash hotspot).
- $E(\lambda)$: incident illuminant Spectral Power Distribution (SPD).
- $R_{\text{total}}(\lambda, \mathbf{x})$: bidirectional total reflectance of the nitrocellulose membrane + captured conjugate + surface specular reflection.
- $h_{\text{PSF}}(\mathbf{x})$: 2D optical Point Spread Function (diffraction + defocus + motion blur + lens aberrations). Note that **optical convolution acts strictly in linear radiance space**, *before* sensor readout and *before* any nonlinear camera tone curve!
- $S_c(\lambda)$: spectral sensitivity function (SSF) of the camera's Bayer channel $c$ (including IR-cut and UV-cut filters).
- $L_{\text{flare}, c}(\mathbf{x})$: internal lens veiling glare / stray light pedestal.
- $\eta_c(\mathbf{x})$: photon shot noise ($\sigma^2 \propto \rho_c$) plus dark/read noise.

Finally, before `fia` ever sees an RGBA8 frame from WebRTC or JPEG, the smartphone Image Signal Processor (ISP) transforms $\boldsymbol{\rho}(\mathbf{x}) = [\rho_R, \rho_G, \rho_B]^T$ into 8-bit encoded pixel values $\mathbf{y}(\mathbf{x}) \in [0, 255]^3$:

$$\mathbf{y}(\mathbf{x}) = Q_8\!\Big( \mathbf{f}_{\text{CRF}}\!\big( \mathbf{M}_{\text{CCM}}(\text{CCT}) \cdot \mathbf{D}_{\text{AWB}} \cdot \boldsymbol{\rho}(\mathbf{x}) \big) \Big)$$

Every single failure of quantitative smartphone LFA readout arises from treating $\mathbf{y}(\mathbf{x})$ as if it were linearly proportional to analyte concentration $c(\mathbf{x})$.

---

## 2. Turbid-Medium Optics: Why Beer–Lambert Fails and Kubelka–Munk Succeeds

A porous nitrocellulose membrane (typical thickness $d \approx 100\text{–}150\ \mu\text{m}$, pore size $5\text{–}15\ \mu\text{m}$, porosity $\sim 80\%$, solid refractive index $n_{\text{NC}} \approx 1.50$) is **not** a transparent cuvette—it is a strongly multiple-scattering turbid medium ($S \gg K$). Photons enter the porous network, scatter tens to hundreds of times, and either escape back toward the camera (diffuse reflectance) or get absorbed by immobilized nanoparticles along their tortuous random-walk path.

### 2.1 Two-Flux Kubelka–Munk (KM) Derivation
Consider two counter-propagating diffuse light fluxes inside the membrane at depth $z \in [0, d]$: downward flux $i(z)$ and upward flux $j(z)$. Across an infinitesimal slab $dz$, light is attenuated by effective absorption $K$ and back-scattered by scattering coefficient $S$:

$$\frac{di}{dz} = -(K + S)\,i(z) + S\,j(z)$$
$$\frac{dj}{dz} = +(K + S)\,j(z) - S\,i(z)$$

For an optically thick (opaque or white-backed) membrane ($Sd \gg 1$), solving the coupled linear ODE system yields the **internal diffuse reflectance** $R_\infty(\lambda)$:

$$R_\infty(\lambda) = 1 + \frac{K(\lambda)}{S(\lambda)} - \sqrt{\left(\frac{K(\lambda)}{S(\lambda)}\right)^2 + 2\frac{K(\lambda)}{S(\lambda)}}$$

Inverting this algebraic relation gives the **Kubelka–Munk remission function** $F(R_\infty)$:

$$F(R_\infty) \equiv \frac{(1 - R_\infty)^2}{2 R_\infty} = \frac{K(\lambda)}{S(\lambda)}$$

### 2.2 Additivity and Linearity with Nanoparticle Concentration
Inside the test or control band, total absorption is the sum of blank nitrocellulose background absorption $K_0(\lambda)$ and the immobilized conjugate particles at local surface/volume concentration $c(x)$ with effective extinction cross-section $\varepsilon_{\text{conj}}(\lambda)$:

$$K(\lambda, x) = K_0(\lambda) + \varepsilon_{\text{conj}}(\lambda) \cdot c(x)$$

Assuming the porous scattering coefficient $S(\lambda)$ of the dry nitrocellulose is spatially uniform across the test line and its immediate flanks (which holds well for low-to-moderate nanoparticle loadings where polymer scattering dominates), subtracting the local blank membrane remission $F(R_{\infty,\text{bg}})$ cancels $K_0/S$ cleanly:

$$\Delta F(\lambda, x) = F\!\big(R_\infty(\lambda, x)\big) - F\!\big(R_{\infty,\text{bg}}(\lambda)\big) = \frac{\varepsilon_{\text{conj}}(\lambda)}{S(\lambda)} \cdot c(x) \;\propto\; c(x)$$

Contrast this against what happens in three simpler metrics (verified in our spectral simulation, **Figure 3A**):
1. **Current `fia` sRGB fractional drop** $1 - G/G_{\text{bg}}$: Doubly nonlinear (sRGB gamma + turbid saturation). Saturates severely above $c \approx 0.5$.
2. **Linear reflectance drop** $1 - R/R_{\text{bg}}$: Linear only in the infinitesimal limit ($K/S \ll 0.05$); bends over aggressively at moderate lines.
3. **Reflective Optical Density** $\text{OD} = -\log_{10}(R/R_{\text{bg}})$: Better than linear drop, but still bends sub-linearly at high concentrations because multiple scattering increases average photon path length at low $K$ and truncates path length at high $K$.
4. **Saunderson-corrected Kubelka–Munk $\Delta(K/S)$**: Remains strictly linear across more than two orders of magnitude of nanoparticle density until physical optical crowding / biochemical saturation sets in.

---

## 3. The Saunderson Surface-Reflection Correction

Raw Kubelka–Munk assumes photons cross the air–membrane boundary with zero Fresnel reflection. In reality, because $n_{\text{NC}} \approx 1.50 > n_{\text{air}} = 1.00$ (or a clear cassette window / water film), two boundary reflections occur:
- **$k_1 \approx 0.03\text{–}0.05$**: External Fresnel reflection of incident light directly off the air–surface interface *before* entering the membrane (first-surface reflection; uncolored specular sheen).
- **$k_2 \approx 0.45\text{–}0.60$**: Internal Fresnel reflection of upward diffuse light attempting to escape the high-index medium back into air (large because rays exceeding the critical angle $\theta_c = \arcsin(1/n) \approx 42^\circ$ undergo total internal reflection!).

Summing the infinite geometric series of internal bounces yields the **Saunderson equation** (Saunderson, 1942):

$$R_m = k_1 + \frac{(1 - k_1)(1 - k_2)\,R_\infty}{1 - k_2 R_\infty}$$

Inverting to recover true internal reflectance $R_\infty$ from calibrated diffuse reflectance $R_m$:

$$R_\infty = \frac{R_m - k_1}{(1 - k_1)(1 - k_2) + k_2(R_m - k_1)}$$

**Why this matters physically:** Without removing $k_1$, even an infinitely black test line ($R_\infty \to 0$) cannot drop below $R_m = k_1 \approx 0.04$, putting a hard floor under measured reflectance that makes raw $F(R_m)$ saturate prematurely at high concentrations!

---

## 4. Conjugate Spectroscopy & Optical Signatures (Focus: NanoAct™ Red Cellulose Nanobeads)

Different LFA reporter nanoparticles have radically different spectral fingerprints $\varepsilon_{\text{conj}}(\lambda)$ and per-particle optical visibility (**Figure 2B**):

| Conjugate Type | Particle Size | Relative Chromaticity (Asahi Kasei / DCN) | Physical Mechanism | Primary Absorption | Optimal Bayer Channel | Pure-RAW Illuminant Metamerism CV (5 Lights) |
| :--- | :---: | :---: | :--- | :--- | :--- | :---: |
| **NanoAct™ Red Cellulose Nanobeads (Primary Focus)** | **~340 nm** | **1.00** (baseline) | Deeply loaded organic reactive azo dye inside porous cellulose | Broad crimson band ($\lambda_{\max}\!\approx\!545\text{–}554\text{ nm}$ + strong blue-green shoulder $475\text{–}525\text{ nm}$) | **Green (`G`)** + **`G→B` HDR** for dark lines | **3.5%** *(better than AuNP!)* |
| **Red/Blue Dyed Latex Microspheres** | ~350 nm | 0.17 (~6× paler) | Lower dye density in polystyrene | Organic dye band (e.g., $\sim 615\text{ nm}$ for blue latex) | **Red (`R`)** (blue) / **`G`** (red) | **6.1%** (blue) |
| **Colloidal Gold (AuNP)** | 40–60 nm | 0.08 (~12.5× weaker) | Localized Surface Plasmon Resonance (LSPR) + $d$-band interband ($<480\text{ nm}$) | Narrower LSPR peak $\sim 525\text{–}535\text{ nm}$ | **Green (`G`)** | **4.9%** |
| **Carbon Nanoparticles (CNPs)** | 100–300 nm | High broadband | $\pi$-electron continuum absorption | Flat across $400\text{–}700\text{ nm}$ | **Luminance / `G`** | **0.3%** (nearly immune) |

### 4.1 Specific Optical Physics of NanoAct™ Red (340 nm CNB)
Using **DCN / Asahi Kasei NanoAct™ Red** (e.g., RE1AA/RE2AA) introduces four distinct optical behaviors compared to traditional 40–60 nm colloidal gold:
1. **12.5× Higher Visibility per Binding Event:** Large surface cross-section ($\sim 32\times$ the area of 60 nm gold) plus deep internal dye loading yields exceptional low-concentration SNR—pushing faint test lines cleanly above 8-bit sensor noise.
2. **Lower Intrinsic Illuminant Metamerism (3.5% vs. 4.9% for AuNP):** Because NanoAct Red absorbs across a broader organic dye band spanning Green *and* Blue rather than a sharper metallic plasmonic peak, it is *less* sensitive to illuminant shifts and matches standard matte crimson/red printing inks more closely. *(Still watch office fluorescent light, whose 546 nm Hg emission spike sits right inside NanoAct's $\sim 545\text{–}554\text{ nm}$ absorption peak!)*
3. **340 nm Mie Particle Scattering $S_{\text{bead}}(c)$:** Unlike 40 nm Rayleigh-absorber gold particles, 340 nm beads sit in the visible Mie regime ($\sim \lambda/2$). Although cellulose ($n \approx 1.47\text{–}1.54$) is close in index to dry nitrocellulose ($n \approx 1.50$), at very dense capture loadings ($c > 2.5$) the beads add a modest scattering term $S_{\text{total}}(c) = S_{\text{NC}} + s_{\text{bead}}\,c$, gently softening extreme high-OD $K/S$ curvature.
4. **High-OD Green Floor & Dual-Channel `G→B` HDR Opportunity:** Because strong NanoAct Red Test/Control lines drive Green reflectance very close to the Saunderson $k_1$ glare floor ($R_G < 0.08$), while absorbing **moderately (~50% as strongly) in the Blue channel**, smoothly blending Green $\Delta(K/S)_G$ toward scaled Blue $\Delta(K/S)_B$ when $R_G < 0.12$ extends quantitative dynamic range without amplifying noise! *(By contrast, blending with Red fails because Red has almost zero absorption on crimson NanoAct—requiring a $>11\times$ noise-amplifying scale factor.)*

![Figure 2. Illuminant SPDs, NanoAct Red vs Conjugate Reflectance Spectra, and Camera Bayer Overlap](figures/fig02_spectral_overlap_metamerism.png)

---

## 5. Wet vs. Dry Nitrocellulose: The Hidden 2.6× Scattering Shift

One of the most frequently overlooked physical confounders in point-of-care LFA quantification is **membrane hydration state** (**Figure 3B**).

In a dry nitrocellulose membrane, light scatters strongly at the thousands of internal solid–air pore walls because the refractive index contrast is huge:
$$\Delta n_{\text{dry}} = n_{\text{NC}} - n_{\text{air}} \approx 1.50 - 1.00 = 0.50$$

When aqueous buffer/sample fills the pores ($n_{\text{water}} \approx 1.33$), refractive index matching cuts the contrast nearly in **3×**:
$$\Delta n_{\text{wet}} = n_{\text{NC}} - n_{\text{water}} \approx 1.50 - 1.33 = 0.17$$

Since Mie/Rayleigh-Gans scattering scales approximately as $(\Delta n)^2$, the membrane's macroscopic scattering coefficient $S$ plummets by **2× to 3×** ($S_{\text{wet}} \approx 0.35\text{–}0.45\,S_{\text{dry}}$)! Two immediate consequences follow from $F(R_\infty) = K/S$:
1. **The exact same number of captured gold nanoparticles looks 2×–2.6× DARKER while wet than after drying!** (Every LFA user has seen faint lines appear stronger at 10 minutes wet and fade slightly once bone-dry—or vice versa if background clearing shifts!)
2. **Translucency & Backing Card Bleed:** Because $S_{\text{wet}} d$ drops, the membrane is no longer strictly optically infinite ($R_\infty$); light penetrates to the plastic adhesive backing card ($R_{\text{backing}}$), changing the blank membrane reflectance $R_{\text{bg}}$ (often making a wet strip look slightly darker/grayer than a dry white strip) and slightly increasing first-surface gloss $k_1$.

**Practical Rule:** A camera-invariant assay **must either enforce a fixed read-time hydration window** (e.g., dry-read protocol, or fixed wet-read window at $t = 15 \pm 1\text{ min}$) **or measure blank membrane reflectance $R_{\text{bg}}$ directly against the label's matte 90% white reference** to detect wetness! Because dry nitrocellulose has $R_{\text{dry}} \approx 0.90\text{–}0.93$ while wet nitrocellulose drops to $R_{\text{wet}} \approx 0.78\text{–}0.85$ (relative to the adjacent dry matte white patch!), the **strip-to-label white ratio $R_{\text{NC,bg}} / R_{\text{label,white}}$** provides a direct, physics-based **wetness proxy**!

---

## 6. Optical PSF Blur, Zoom, and Jensen's Inequality (A Microscopy Perspective)

Users often ask: *"If I'm slightly out of focus or zoomed out, doesn't integrating Area Under the Curve (AUC) fix blur?"*

**Answer: ONLY in linear reflectance space — NOT in Optical Density or Kubelka–Munk space!**

This is the classic **distributional error** known in quantitative microspectrophotometry, and it follows rigorously from **Jensen's Inequality**.

Suppose the true sharp linear reflectance profile across a test line is $R(x)$, and defocus or camera motion convolves it with a normalized Point Spread Function $h_{\text{PSF}}(x)$ ($\int h_{\text{PSF}}(x)\,dx = 1$):

$$R_{\text{obs}}(x) = (R * h_{\text{PSF}})(x)$$

1. **In linear reflectance drop space** $D(x) = 1 - R(x)/R_{\text{bg}}$, convolution is a **linear integral-preserving operator**:
   $$\int_{-\infty}^{\infty} \left(1 - \frac{(R * h_{\text{PSF}})(x)}{R_{\text{bg}}}\right) dx = \int_{-\infty}^{\infty} \left(1 - \frac{R(x)}{R_{\text{bg}}}\right) dx \quad \text{(EXACT 100.0\% conservation!)}$$
   While peak height drops under blur, **linear AUC is strictly invariant to blur** (provided the integration window is wide enough to capture the broadened tails).

2. **In Kubelka–Munk space**, $F(R) = \frac{(1 - R)^2}{2R}$ is **strictly convex** ($F''(R) = \frac{1}{R^3} > 0$). By Jensen's inequality, for every spatial point $x$:
   $$F\big((R * h_{\text{PSF}})(x)\big) \;\le\; \big(F(R) * h_{\text{PSF}}\big)(x)$$
   Integrating both sides:
   $$\int \Delta F\big(R_{\text{obs}}(x)\big)\,dx \;<\; \int \Delta F\big(R_{\text{true}}(x)\big)\,dx$$

Look at **Figure 3C** from our exact 1D optical simulation (a realistic $0.94\text{ mm}$ FWHM test line, $\sigma_{\text{line}} = 0.40\text{ mm}$, peak $K/S = 1.8$):
- At $\sigma_{\text{PSF}} = 0.20\text{ mm}$ (mild blur): Linear AUC = **100.0%**, KM AUC = **85.9%** (-14% bias!).
- At $\sigma_{\text{PSF}} = 0.35\text{ mm}$ (moderate defocus): Linear AUC = **100.0%**, KM AUC = **64.5%** (-35.5% bias!).
- At $\sigma_{\text{PSF}} = 0.50\text{ mm}$ (soft phone focus): Linear AUC = **100.0%**, KM AUC = **45.5%** (-54.5% bias!).

**Engineering Solution:**
1. **Live MTF Focus Gate (Best & Simplest):** Place a small $5^\circ$ ISO 12233 **slanted-edge target** directly on the adjacent calibration label. In real time, `fia` computes the exact physical Edge Spread Function $\to$ Line Spread Function $\to$ $\sigma_{\text{PSF}}$ in **millimeters** (independent of zoom!) and refuses to lock until $\sigma_{\text{PSF}} \le 0.20\text{–}0.25\text{ mm}$.
2. **Optional 1D Linear Deconvolution:** Because $\sigma_{\text{PSF}}$ is directly measured from the slanted edge on the *same frame*, for moderate blur ($0.15\text{–}0.35\text{ mm}$) one can optionally apply regularized 1D Wiener or Richardson–Lucy deconvolution to the **linear** reflectance profile $R_{\text{obs}}(x)$ *before* evaluating Saunderson + Kubelka–Munk $F(R)$!

![Figure 3. Kubelka-Munk vs Beer-Lambert vs sRGB, Wetness/Glare, and Jensen's Inequality Under Blur](figures/fig03_km_vs_beerlambert_vs_srgb.png)

---

## 7. Additional Membrane Physics Details (Depth Stratification & Line Geometry)

- **Vertical Z-Stratification of AuNPs:** In fast-wicking nitrocellulose membranes, capture antibodies immobilized by striping can sit preferentially near the top surface or uniformly through the $120\ \mu\text{m}$ thickness. Standard KM assumes homogeneous depth distribution; surface-enriched capture shifts the effective calibration slope slightly (constant per strip lot, calibrated out by the assay standard curve).
- **Physical Width & Scaling (`mm` vs `px`):** Integrating $\int \Delta(K/S)\,dx$ in **physical millimeters** (using known fiducial spacing on the label to compute exact $\text{px/mm}$) makes AUC invariant to camera zoom and working distance—even without dividing by the Control line! (See `05_inverse_problem_and_hybrid_solver.md` for why relying solely on $T/C$ ratio can fail when $C$ saturates or depletes in high-concentration samples.)

---

*Next: [02_camera_isp_and_color_science.md](02_camera_isp_and_color_science.md) — How smartphone cameras and ISPs distort linear light, and why a grayscale wedge alone cannot fix it.*
