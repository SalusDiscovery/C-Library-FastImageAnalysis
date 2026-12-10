# 03. Illumination Taxonomy, Specular Glare & The Smartphone Flash Verdict

> **Scope:** Spectral pitfalls of real-world light sources, Shafer's Dichromatic Reflection Model, veiling flare vs. localized glare, and a rigorous physical evaluation of whether smartphone flash/torch helps or hurts close-range LFA imaging.

![Figure 5. Coaxial Flash vs. 45-Degree Geometry, Dichromatic Glare Model, and Flash/No-Flash Trap](figures/fig05_flash_glare_geometry.svg)

---

## 1. Taxonomy of Real-World Lighting Conditions

Photometric illuminance (lux) tells you almost nothing about colorimetric accuracy. Two rooms at identical 400 lux can shift an uncalibrated LFA reading by >30% because of their **Spectral Power Distributions $E(\lambda)$** (**Figure 2A**):

| Lighting Environment | Nominal CCT | Key Spectral Signature | Physical Impact on LFA (AuNP @ 528 nm) |
| :--- | :--- | :--- | :--- |
| **Direct Sunlight / D65** | $5500\text{–}6500\text{ K}$ | Smooth, broadband, balanced across $400\text{–}700\text{ nm}$ | Ideal baseline; **watch for hard cast shadows** from cassette window bezel and UV fluorescence if label contains OBAs! |
| **Overcast / Cloudy Sky** | $7000\text{–}8500\text{ K}$ | Smooth, blue-enriched, omnidirectional diffuse | **Best natural field lighting!** Soft diffuse hemisphere virtually eliminates harsh specular glare and bezel shadows. |
| **Indirect Incandescent / Halogen** | $2700\text{–}3000\text{ K}$ | Smooth Planckian; very red-rich, steeply sloped across green, blue-starved | Heavy red power drives phone AWB to crank up Blue gain (amplifying blue noise) and shifts ISP CCM; steep slope across $500\text{–}560\text{ nm}$ weights the red side of the green Bayer filter. |
| **Office Fluorescent (Halophosphate / Tri-Band)** | $3500\text{–}5000\text{ K}$ | **Sharp Mercury (Hg) emission spikes** at $405, 436, \mathbf{546}, 578\text{ nm}$ + phosphor bands | **Hardest ambient light for AuNP!** The massive narrow $546\text{ nm}$ spike sits on the red edge of the $528\text{ nm}$ LSPR peak, shifting effective AuNP absorption relative to broadband lights (also causes **50/60 Hz flicker banding** at fast shutter speeds!). |
| **Modern Indoor White LED** | $3000\text{–}5000\text{ K}$ | Narrow $450\text{ nm}$ InGaN blue pump + broad yellow YAG phosphor; **deep cyan trough at $480\text{ nm}$** | Smooth across $520\text{–}580\text{ nm}$ (better than fluorescent for AuNP!), though low CRI LEDs have weak deep-red rendering ($>630\text{ nm}$, affecting blue-latex conjugates). |
| **Mixed Lighting** (e.g., daylight window + warm indoor lamp) | Spatially varying! | Different $E(\lambda)$ coming from left vs. right hemisphere | Creates **chromatic shading gradients** (one side of the strip lit warm, the other cool). Mitigated by placing label references symmetrically adjacent to the strip and keeping illumination uniform. |

---

## 2. Specular Glare & Veiling Flare: Shafer's Dichromatic Reflection Model

When light strikes an inhomogeneous dielectric material (a plastic LFA cassette, a glossy protective laminate, or a wet nitrocellulose strip), **Shafer's Dichromatic Reflection Model** (Shafer, 1985) decomposes the reflected radiance into two physically distinct additive components (**Figure 5B**):

$$\mathbf{I}(\mathbf{x}) = \underbrace{m_d(\mathbf{x})\,\mathbf{c}_{\text{diffuse}}(\mathbf{x})}_{\substack{\text{Body reflection:} \\ \text{carries K/S signal}}} \;+\; \underbrace{m_s(\mathbf{x})\,\mathbf{c}_{\text{illuminant}}}_{\substack{\text{Interface / specular glare:} \\ \text{pure illuminant color!}}}$$

1. **Body (diffuse) reflection** $m_d(\mathbf{x})\,\mathbf{c}_d$: Photons that penetrate into the porous nitrocellulose, scatter through the immobilized AuNPs, and emerge carrying the quantitative concentration signal.
2. **Interface (specular) reflection** $m_s(\mathbf{x})\,\mathbf{c}_s$: Photons that bounce directly off the air–surface boundary via Fresnel reflection *without ever touching a nanoparticle*. Its color $\mathbf{c}_s$ is simply the color of the light source $E(\lambda)$ (white after AWB).

### Two Regimes of Glare — One Is Correctable, One Must Be Rejected

| Glare Regime | Physical Cause | Mathematical Effect on Profile | How to Handle It |
| :--- | :--- | :--- | :--- |
| **1. Uniform Veiling Glare / Lens Flare** ($m_s \approx \text{const}$ across strip + label) | Dirty smartphone lens, internal lens reflections, bright backlight, or uniform diffuse sky sheen ($k_1$) | Adds a constant white pedestal $+L_{\text{flare}}$ to both line and background, compressing apparent contrast & crushing $K/S$ ceiling (**Figure 3B**). | **Automatically cancelled by the 6-step matte neutral wedge!** Because $+L_{\text{flare}}$ raises the observed black patch ($R=0.05$) along with the strip, fitting $y_{\text{obs}} \mapsto R_{\text{true}}$ subtracts the exact flare floor! |
| **2. Localized Specular Hotspot** ($m_s(\mathbf{x})$ spikes locally on the strip or window) | Overhead ceiling lamp or **phone flash** reflecting off cassette plastic window, glossy film, or wet nitrocellulose at the mirror angle $\theta_i = \theta_r$ | Washes out the line toward white (along the blue vector in **Figure 5B**) or clips pixels to `255`, permanently erasing contrast in that patch. | **Cannot be reliably inverted if saturated; must be detected & rejected live!** Use our **Stationary Highlight-Headroom & Inter-Fiducial Self-Consistency Gates** (Section 2.1 below & `05_inverse_problem_and_hybrid_solver.md` Step 2) to block lock and prompt *"Shift phone angle slightly"*—no scan gesture or spot-gloss varnish required. |

### Note on Dichromatic Chromaticity Projection (Partial Recovery of Mild Non-Saturated Glare)
For mild, unsaturated localized glare on a **chromatic** conjugate like AuNP (where $\mathbf{c}_d \not\parallel \mathbf{c}_s$), notice in **Figure 5B** that the glare vector moves parallel to the neutral white axis $[1, 1, 1]^T$. Thus, channel **differences** in linear calibrated space such as $(R_{\text{cal}} - G_{\text{cal}})$ are mathematically invariant to an additive neutral glare offset $+m_s[1,1,1]^T$:
$$(R_{\text{cal}} + m_s) - (G_{\text{cal}} + m_s) = R_{\text{cal}} - G_{\text{cal}}$$
However, dividing by blank reflectance $(R_{\text{bg}} + m_s)$ still suffers multiplicative compression unless $m_s$ is estimated from the local background elevation or rejected via tilt. Even better: **prevent localized glare geometrically first**, and use the neutral wedge to cancel residual uniform flare.

### 2.1 Stationary Highlight-Headroom & Inter-Fiducial Glare Gates *(Implemented in `fia` v1)*
Because calibrated `AUC_lin(T)/AUC_lin(C)` analytically cancels smooth, uniform strip-only sheen (`+0.2%` vs. wet, `+0.9%` vs. dry), v1 uses a **stationary 9-frame hold** guarded by five camera- and lighting-invariant per-frame checks (no scan gesture and no intra-patch IQR check):
1. **Highlight headroom (`max(R,G,B)` inside strip & `W 90%` fiducials):** Warn & block lock at `>= 245 DN` (`< 8.5%` linear headroom before ISP highlight roll-off); hard-reject at `>= 252 DN`. Also warn (`STRIP_GLARE`) if blank strip $\bar{R}_{\text{bg}} > 1.02$ or `strip_p98 > W90_med + 15 DN`.
2. **4-corner `W 90%` planar twist & `K 5%` spread:** Smooth side-to-side lighting gradients remain planar ($\delta_{\text{twist}} = |(W_{\text{TL}}+W_{\text{BR}})-(W_{\text{TR}}+W_{\text{BL}})| / (2\bar{W}) \approx 0$), whereas punctate glare on a single corner breaks planarity (`> 5%`) and spikes `K 5%` corner spread (`(K_max - K_min) / W_mean > 8%`).
3. **6-knot neutral smoothness & achromaticity:** Strict ordering (`>= 4 DN`), leave-one-out monotone PCHIP residual (`<= 6%` of `W90 - K05`), and `(R/G, B/G)` consistency across `[W90..G18]` (`<= 10%` from median).
4. **3-step crimson ordering & `ccm_fit_rmse`:** Monotonic linearized Green absorption ($R_{\text{L},G} > R_{\text{M},G} > R_{\text{D},G}$) and 9-swatch Root-Poly `ccm_fit_rmse <= 0.04`.
5. **Dynamic-range floor:** `W90 - K05 >= 75 DN` and `W90_med >= 130 DN` (flags underexposure or hazy lens).

See [`05_inverse_problem_and_hybrid_solver.md`](05_inverse_problem_and_hybrid_solver.md) Step 2 for the complete threshold table and `ResultPacket.data.calibration` JSON schema.

---

## 3. Deep Dive: Should We Use the Smartphone Flash / Torch?

Your hunch about the phone flash was **spot-on**—and the literature gives a crystal-clear, physics-backed answer to both sides of the question!

### 3.1 The Potential Appeal: Flash / No-Flash Ambient Subtraction
In principle, if you capture two rapid consecutive frames—one with the phone's LED flash ON and one with it OFF—in a **linear, locked-exposure RAW** camera (Nixon, Outlaw & Leung, *PLOS ONE*, 2020):

$$\boldsymbol{\rho}_{\text{on}}(\mathbf{x}) = \tau \cdot \big(\mathbf{L}_{\text{ambient}}(\mathbf{x}) + \mathbf{L}_{\text{flash}}(\mathbf{x})\big)$$
$$\boldsymbol{\rho}_{\text{off}}(\mathbf{x}) = \tau \cdot \mathbf{L}_{\text{ambient}}(\mathbf{x})$$
$$\implies \boldsymbol{\rho}_{\text{diff}}(\mathbf{x}) = \boldsymbol{\rho}_{\text{on}}(\mathbf{x}) - \boldsymbol{\rho}_{\text{off}}(\mathbf{x}) = \tau \cdot \mathbf{L}_{\text{flash}}(\mathbf{x})$$

Ambient lighting—fluorescent spikes, incandescent tint, mixed window shadows—**vanishes identically!**

### 3.2 Five Hard Physical & Engineering Reasons Why Phone Flash Usually HURTS Free-Hand LFA Imaging

1. **The Coaxial Macro Specular Cone Trap (Figure 5A):**
   On a smartphone, the LED flash sits only $d_{\text{sep}} \approx 7\text{–}10\text{ mm}$ from the main camera lens. To fill the frame with an LFA strip at good resolution, the user holds the phone at working distance $z \approx 80\text{–}140\text{ mm}$. The resulting illumination-to-view angle is tiny:
   $$\theta = \arctan\!\left(\frac{d_{\text{sep}}}{z}\right) \approx \arctan\!\left(\frac{8}{100}\right) \approx \mathbf{4.6^\circ}$$
   Any glossy surface (clear cassette window, wet nitrocellulose, or glossy label) has a specular BRDF lobe width of $10^\circ\text{–}25^\circ$. At $4.6^\circ$, **the coaxial flash fires straight down the throat of the specular cone right back into the camera lens**, creating blinding glare hotspots! (Notice that Nixon et al., 2020 explicitly had to hold the phone at a **$45^\circ$ tilt angle** to escape the specular lobe—which introduces severe keystone perspective foreshortening and focal-plane tilt blur across a 50 mm strip!)

2. **Severe Spatial Non-Uniformity (Inverse-Square Law + LED Beam Hotspot):**
   At $z = 100\text{ mm}$, a tiny $10^\circ$ tilt or a $25\text{ mm}$ off-center offset along the strip produces a $> 20\text{–}35\%$ brightness drop ($I \propto \cos\theta / r^2$ times the phone's narrow LED Fresnel lens beam profile). Worse, the flash casts **sharp dark bevel shadows** from the recessed plastic cassette window walls directly onto the nitrocellulose strip!

3. **Phone Flashes Are NOT Standardized Across Devices:**
   Different phones use single-LED cool white (~6000 K), dual-tone TrueTone warm/cool mixes (dynamically shifting CCT based on ambient!), varying CRI (70–92), and battery/thermal brightness throttling. So even after ambient subtraction, **you still need an adjacent color calibration label** to normalize the unknown flash SPD and beam shading!

4. **Why Flash/No-Flash Fails Catastrophically in Browser WebRTC / Standard JPEG (Figure 5C):**
   Ambient subtraction strictly requires **linearity** and **identical locked exposure/ISO/AWB** ($\tau_1 = \tau_2$) between the two frames. In a web browser (WebRTC) or standard camera API:
   - Turning the torch ON triggers Auto-Exposure and Auto-White-Balance immediately ($\tau_{\text{on}} \neq \tau_{\text{off}}$, $\mathbf{D}_{\text{on}} \neq \mathbf{D}_{\text{off}}$).
   - Even if you invert the CRF using the label wedge on each frame independently, subtracting two noisy 8-bit frames after bright daylight ambient (where $\mathbf{L}_{\text{ambient}} \gg \mathbf{L}_{\text{flash}}$) yields near-zero SNR (shot noise from sunlight swamps the weak flash delta)!
   - Hand tremor between frames requires sub-pixel homography alignment before subtraction.

5. **Overexposure & Dynamic Range Collapse:**
   At $100\text{ mm}$ macro distance, a smartphone torch delivers $> 5,000\text{–}15,000\text{ lux}$—frequently saturating white nitrocellulose or pushing the phone to ultra-fast shutter speeds where 60 Hz indoor flicker interacts with rolling shutter.

### 3.3 The Engineering Verdict on Flash

| Scenario | Recommended Illumination Strategy |
| :--- | :--- |
| **Normal indoor or outdoor lighting (> 100 lux)** | **Flash OFF (Default).** Diffuse ambient light + **Adjacent Matte Calibration Label** avoids coaxial glare, bezel shadows, and beam hotspots, while the label mathematically removes ambient CCT, CRF, CCM, and uniform flare. |
| **Very dim room (< 50 lux, SNR-starved, no hardware)** | **Zero-Tilt 2-Position Automated OFF/ON Backup Protocol** (Section 4 below)—slides the flat phone laterally $\pm 32\text{ mm}$ instead of tilting! |
| **Compact Portable Accessory (Dim Indoor Backup)** | **Design A: Pocket Off-Axis Diffuser + Cross-Polarizer Clip** (Section 5.1)—blocks >99% glare even on wet strips, paired with OFF/ON ambient-dominance gating. |
| **Gold-Standard Universal Precision (Even Outdoors)** | **Design B: Shrouded Indirect-Bounce Integrating-Dome Hood + Adjacent Label** (Section 5.2)—100% ambient exclusion ($\eta_{\text{flash}} = 1.00$), uniform $d/0^\circ$ diffuse illumination, and cross-phone calibration! |

---

## 4. Zero-Tilt 2-Position Automated Flash / No-Flash Backup Protocol

When ambient light is too dim to read without the phone's LED, **tilting the phone** introduces keystone foreshortening and focal-plane tilt blur across the strip. A strictly superior geometric alternative is to **keep the phone flat and parallel** at height $z \approx 100\text{ mm}$ and translate it laterally perpendicular to the strip axis (**Figure 8A**).

![Figure 8. Zero-Tilt 2-Position OFF/ON Flash Protocol and Clip-On Diffuser Optical Architectures](figures/fig08_flash_protocols_and_diffusers.svg)

### 4.1 Exact Specular Mirror Geometry for a Flat Parallel Phone
For a horizontal LFA strip ($z = 0$, surface normal $\hat{\mathbf{n}} = (0,0,1)$), lens at $\mathbf{c} = (x_c, y_c, z)$, and coaxial LED at $\mathbf{s} = (x_c + d_x, y_c + d_y, z)$, the mirror-reflection condition ($\hat{\mathbf{h}} = \frac{\hat{\mathbf{l}}+\hat{\mathbf{v}}}{\|\hat{\mathbf{l}}+\hat{\mathbf{v}}\|} = \hat{\mathbf{n}}$) occurs at the **exact midpoint directly underneath the phone**:

$$\mathbf{q}_{\text{spec}} = \left(x_c + \frac{d_x}{2},\; y_c + \frac{d_y}{2},\; 0\right)$$

If the user translates the **flat** phone by $r \approx 30\text{–}35\text{ mm}$ **perpendicular to the long axis of the strip** (so the strip sits in the top third or bottom third of the viewfinder—still comfortably inside a standard phone's $\sim 140\times 100\text{ mm}$ FOV at $z=100\text{ mm}$):
- The half-angle between the halfway vector $\hat{\mathbf{h}}$ and normal $\hat{\mathbf{n}}$ jumps to $\alpha = \arctan(r/z) \approx 17^\circ\text{–}20^\circ$, sending the mirror-reflected specular beam **$2\alpha \approx 34^\circ\text{–}40^\circ$ away from the lens** onto the tabletop beside the strip!
- For a glossy plastic/wet surface with microfacet roughness $\sigma \approx 5^\circ$, specular glare drops by $\exp(-\alpha^2/(2\sigma^2)) > 500\times$ with **zero phone tilt** and **zero longitudinal $C \to T$ brightness gradient**.

### 4.2 The Automated `2 × 2` Matrix (`{p1_off, p1_on, p2_off, p2_on}`)
At **each** of the two flat positions ($\mathbf{p}_1$ at $-32\text{ mm}$ and $\mathbf{p}_2$ at $+32\text{ mm}$), rapidly toggle Torch OFF $\to$ ON ($\sim 150\text{ ms}$, zero parallax within each pair). The 4 corner ArUco fiducials yield exact 3D camera poses $(x_c, y_c, z)$ via `solvePnP`, giving the exact off-specular angle $\alpha_k(x)$ at every pixel:

| Frame Pair | Physical Quantity Isolated |
| :--- | :--- |
| **`p1_off` vs. `p2_off`** | Separates diffuse ambient signal from **overhead room specular glare** (room glare shifts when view vector $\hat{\mathbf{v}}$ moves). |
| **`p1_on` vs. `p1_off`** (and `p2_on` vs. `p2_off`) | Exact same homography & view angle—directly measures **Flash Dominance** $\eta_{\text{flash}}$ and separates flash glare from ambient glare. |
| **`p1_on` vs. `p2_on`** | Moves coaxial flash glare onto opposite sides of the tabletop, **cancels opposite-wall cassette bezel shadows**, and directly verifies $\Delta R = |R_1 - R_2| \approx 0$ (experimental proof of glare-free Lambertian readout!). |

### 4.3 Measuring Flash Dominance ($\eta_{\text{flash}}$) — Never Assume the Phone Light Wins!
You **cannot** blindly assume the smartphone LED dominates the scene whenever it is turned on. Using the linearized white-patch radiance from each OFF/ON pair (scaled by exposure/ISO metadata or locked-AE ratio):

$$\eta_{\text{flash}} = \frac{L_{\text{on}} - L_{\text{off}}}{L_{\text{on}}} = 1 - \frac{L_{\text{off}}}{L_{\text{on}}}$$

- **$\eta_{\text{flash}} > 0.90$ (Dark room — Flash Dominant):** Quantify from the 2-position Torch-ON pair (glare-free, shadow-free).
- **$0.15 \le \eta_{\text{flash}} \le 0.90$ (Mixed Ambient + Flash):** Dangerous two-spectrum spatial mix! Either lock AE and subtract linearized $\hat{L}_{\text{on}} - \hat{L}_{\text{off}}$, or fall back to the clean Torch-OFF ambient frame if SNR is adequate.
- **$\eta_{\text{flash}} < 0.15$ (Bright room / Sunlight — Ambient Dominant):** Flash adds negligible flux while risking glare—quantify strictly from the Torch-OFF ambient frame + adjacent label.

---

## 5. Clip-On Phone Diffuser & Hood Optical Architectures

If a lightweight physical accessory is acceptable for your workflow, two distinct optical designs solve the close-range LED glare problem—with a critical difference in ambient-light dominance (**Figure 8B–C**):

### 5.1 Design A: Pocket Open-Air Off-Axis Diffuser + Cross-Polarizer Clip
- **Opaque Inter-Aperture Baffle (Mandatory):** A matte-black light-tight septum sitting flush between the camera lens and LED. Without this wall, scattered LED light leaks sideways into the lens rim and creates severe veiling flare.
- **Off-Axis Frosted Light-Pipe Wing:** A $2\text{–}3\text{ mm}$ opal PMMA light guide with a white reflective top backing channels LED light **$25\text{–}35\text{ mm}$ laterally away from the lens** before emitting downward through a broad frosted window ($\sim 25\times 15\text{ mm}$).
- **Optional Cross-Polarization (`0°` / `90°` Linear Films):** Place a `0°` linear polarizer across the diffuser exit and a perpendicular `90°` analyzer over the camera lens. First-surface Fresnel glare preserves polarization and is attenuated by **$>99\%$** (even on wet nitrocellulose or clear cassette windows!), whereas multiple scattering inside porous nitrocellulose completely depolarizes diffuse Kubelka–Munk body light so the NanoAct signal passes cleanly.
- **Ambient Dominance Caveat (Critical!):** Diffusing the beam + polarizers cuts peak irradiance on the strip by **3×–10×**. In bright rooms or sunlight, **ambient light completely swamps an open-air diffuser** ($\eta_{\text{flash}} \ll 0.5$)—so an open-air clip **must still be paired with the adjacent matte calibration label and the OFF/ON dominance check!**

### 5.2 Design B: Shrouded Indirect-Bounce Integrating-Dome Hood ($\eta_{\text{flash}} = 1.00$ Anywhere)
The **only** architecture that guarantees 100% phone-LED dominance even in direct noon sunlight:
- **Opaque Matte-Black Outer Skirt:** Collapsible or 3D-printed hood resting flat over the cassette at fixed macro height ($z \approx 75\text{–}95\text{ mm}$), blocking 100% of external light and locking exact working distance, scale, and focus.
- **Indirect-Bounce Matte White Interior Cavity:** A tiny opaque baffle positioned directly beneath the LED blocks any direct ray from hitting the strip or lens. Light bounces sideways/upward off matte-white curved interior walls (white PTFE / matte white paint / PLA), creating **spectrophotometer-grade $d/0^\circ$ diffuse hemispherical illumination** with zero hotspots and zero bezel shadows.
- **Why You Still Keep the Adjacent Calibration Label Inside:** Even inside a dark hood, different smartphone models still have completely different LED spectra/CCTs, Bayer sensors, CCMs, and S-curves. Combining **Universal Integrating Hood + Adjacent Calibration Label** turns virtually any smartphone into a laboratory-grade reflectometer (~1–2% CV).

---

*Next: [04_reference_label_design.md](04_reference_label_design.md) — Exact engineering blueprint for the adjacent matte calibration label.*
