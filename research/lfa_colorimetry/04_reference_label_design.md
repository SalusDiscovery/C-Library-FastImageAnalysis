# 04. Engineering Blueprint: The Adjacent LFA Calibration Label

> **Scope:** Turning the hunch of an adjacent label reference into a mathematically complete, orthogonal optical metrology target—covering every element's exact degrees of freedom, spatial placement rules, material/printing physics, and ink-vs-AuNP metamerism mitigation.

![Figure 6. Proposed Adjacent LFA Calibration Label Blueprint](figures/fig06_calibration_label_blueprint.svg)

---

## 1. Core Design Principle: Orthogonal Separation of Physical Degrees of Freedom

A common mistake in smartphone colorimetry papers is slapping 3 random CMYK squares onto a paper card and hoping a $3\times 3$ matrix fixes everything. As our forward model proves, **six independent physical confounders** corrupt a smartphone LFA image—and **each confounder requires a dedicated, mathematically orthogonal target feature** on the label:

| # | Physical Confounder | Dedicated Label Feature | Mathematical Operator Solved | Why Other Features Cannot Replace It |
| :-: | :--- | :--- | :--- | :--- |
| **1** | **Perspective tilt, camera zoom, working distance** | **4× Corner ArUco / AprilTag Fiducials** (known exact spacing, e.g. $50.0 \times 20.0\text{ mm}$) | Projective Homography $\mathbf{H} \in \mathbb{R}^{3\times 3}$ + exact physical scale $\text{ppm}$ ($\pm 0.5\%$) | Eliminates reliance on nominal strip width ($4.5\text{ mm}$ guess); enables true physical $\text{mm}\cdot(K/S)$ AUC integration independent of zoom. |
| **2** | **Unknown Camera Tone Curve (CRF / S-curve), Auto-Exposure, Local HDR, & Uniform Veiling Flare** | **6-Step Matte Neutral Grayscale Wedge** ($R_{\text{nom}} \in \{0.90, 0.72, 0.52, 0.34, 0.18, 0.05\}$) placed **$<4\text{ mm}$** from strip | Per-channel Monotone PCHIP inverse CRF $f_c^{-1}(y) \mapsto R_{\text{eff}}$ | Must span dark-to-white to map S-curve inflection points *and* measure flare floor ($R=0.05$). Must sit $<4\text{ mm}$ from strip so smartphone Local Tone Mapping matches. |
| **3** | **Camera CCM Channel Cross-Talk, Bayer SSF Variance, & Ambient Illuminant CCT** | **7× Matte Chromatic Swatches** (Magenta, Pink, Red, Green, Blue, Yellow, Cyan) with spectrophotometer-measured D65 linear sRGB | Finlayson Degree-2 Root-Polynomial matrix $\mathbf{W}_{\text{RP}} \in \mathbb{R}^{6\times 3}$ | **Gray wedge is 100% blind to CCM off-diagonals** (rows sum to 1 on gray!). Chromatic swatches expose negative R/B bleed into Green and illuminant shifts. |
| **4** | **Residual Narrow-Band Ink-vs-AuNP Metamerism** (e.g., 546 nm Fluorescent Hg spike) | **Optional Spectrally Matched Witness Swatch** (or characterized 2-point AuNP-mimic ruby/rhodamine matte patch) | Scalar/channel spectral-index gain factor $\alpha_{\text{meta}}$ | Standard CMYK magenta absorbs at $\sim 548\text{ nm}$ vs. AuNP at $528\text{ nm} + <480\text{ nm}$. A spectrally matched witness cuts remaining RMSE from **3.6% → 2.2%**. |
| **5** | **Optical Defocus / Motion Blur (Jensen's Inequality K/S Bias)** | **$5^\circ$ Slanted-Edge MTF Target** (ISO 12233 black/white edge, $6\times 4\text{ mm}$) | Direct 1D ESF $\to$ LSF $\to$ exact physical $\sigma_{\text{PSF}}\text{ (mm)}$ every frame | Generic Laplacian variance depends on scene texture & zoom! A physical slanted edge measures exact PSF blur in **millimeters** to enforce $\sigma_{\text{PSF}} \le 0.25\text{ mm}$ (or drive 1D deconvolution). |
| **6** | **Localized Overhead / Flash Specular Glare** | **Matte vs. Gloss Black Glare Witness Pair** (identical black ink, half matte laminate, half high-gloss clear spot varnish) | Glare index $\Delta G_{\text{glare}} = R_{\text{gloss}} - R_{\text{matte}}$ | Because both halves have identical diffuse reflectance ($R \approx 0.05$), any specular reflection lights up the gloss half far before washing out the matte nitrocellulose! |
| **7** | **Smartphone AE Clipping of White Nitrocellulose** | **Matte Neutral 50% Gray Label Surround** ($R \approx 0.50$) | Locks phone Auto-Exposure into mid-tone linear range (`y ≈ 120–215`) | Prevents white plastic cassettes from clipping nitrocellulose at `255` or triggering harsh highlight compression knees. |
| **8** | **Longitudinal Illumination Shading Gradient $g(x)$** | **Left & Right 90% Matte White Reference Bars** flanking the window ends (plus blank NC ALS baseline) | Linear shading ramp $g(x)$ & **wetness check** ($R_{\text{NC,bg}} / R_{\text{label,white}}$) | Detects directional desk lamps / flash gradients across the label itself, and compares blank nitrocellulose brightness against a dry white standard to flag wet strips! |

---

## 2. Physical Geometry & Spatial Budget (Fits on a Standard Cassette!)

A standard lateral flow cassette measures roughly **$70\text{ mm} \times 25\text{–}28\text{ mm}$**, with a readout window of roughly **$22\text{–}28\text{ mm} \times 4.5\text{–}6\text{ mm}$**. Everything in **Figure 6** fits cleanly onto a single die-cut **$56\text{ mm} \times 24\text{ mm}$** adhesive label with a central die-cut cutout around the readout window:

- **Top strip above window ($4\text{ mm}$ tall):** 6 matte neutral gray patches ($5.5\text{ mm} \times 4.0\text{ mm}$ each, $0.5\text{ mm}$ neutral spacer gap to prevent bleed/haloing).
- **Bottom strip below window ($4\text{ mm}$ tall):** 7 matte chromatic swatches ($4.8\text{ mm} \times 4.0\text{ mm}$ each, $0.5\text{ mm}$ spacer gap).
- **Four corners ($4.5\text{ mm} \times 4.5\text{ mm}$ each):** High-contrast $4\times 4$ ArUco fiducial markers with a $1\text{ mm}$ quiet zone.
- **Left flank of window ($3.5\text{ mm} \times 7.5\text{ mm}$):** Matte 90% White reference bar (left shading anchor).
- **Right flank of window ($6.5\text{ mm} \times 7.5\text{ mm}$):** Upper half = $5^\circ$ slanted-edge MTF target; Lower half = Matte vs. Gloss Black glare witness pair.

**Minimum Pixel Resolution Check:** At a comfortable working distance where `fia` gets `ppm = 15 px/mm` (a $56\text{ mm}$ label spans $840\text{ px}$ across a 1080p/1280p WebRTC video frame):
- Each gray/color swatch is **$72 \times 60\text{ px}$**! Erode a 10 px border around each swatch to avoid demosaicing/sharpening edge halos, leaving **$52 \times 40 = 2,080$ clean interior pixels per swatch**—reducing 8-bit quantization and photon shot noise by $\sqrt{2080} \approx 45\times$ (sub-0.01 DN precision!).

---

## 3. Critical Printing, Substrate & Metrology Pitfalls (What Most Papers Miss!)

Building a calibration label looks deceptively simple until you print it. Four material-science pitfalls can ruin an otherwise perfect mathematical pipeline:

### Pitfall 1: Optical Brightening Agents (OBAs) — The Silent UV Killer!
Most commercial white papers and label stocks contain **Optical Brightening Agents (OBAs)**—fluorescent stilbene dyes that absorb invisible ultraviolet light ($340\text{–}380\text{ nm}$) and re-emit visible blue light ($420\text{–}450\text{ nm}$)!
- Under **indoor LED/incandescent** light (zero UV), an OBA label has reflectance $R(440\text{ nm}) \approx 0.85$.
- Under **outdoor sunlight/cloudy sky** (rich UV), the OBA fluoresces, pushing apparent reflectance $R(440\text{ nm}) > 1.05$—completely corrupting the label's white reference and blue channel calibration!
- **Mandatory Spec:** Specify **OBA-free, non-fluorescent matte synthetic substrate** (e.g., matte BOPP / archival matte polyester or uncoated OBA-free archival cotton/matte inkjet proofing stock). Verify with a $365\text{ nm}$ UV flashlight: a true OBA-free label stays completely dark purple under UV instead of glowing bright blue-white!

### Pitfall 2: Glossy vs. Matte Surface Finish (BRDF Mismatch)
If the printed label is semi-glossy while porous dry nitrocellulose is near-Lambertian matte, their first-surface Fresnel reflection coefficients $k_1$ differ strongly—causing the label's black patch ($R=0.05$) to pick up specular sheen that the nitrocellulose doesn't (or vice versa).
- **Mandatory Spec:** Finish the entire calibration label (except the deliberate half of the glare witness!) with a **dead-matte / ultra-matte anti-glare overlaminate or matte pigment ink coating** ($60^\circ$ gloss $< 5\text{ GU}$).

### Pitfall 3: Halftone Screening vs. Continuous-Tone / High-LPI Printing
Cheap office laser/inkjet printers produce mid-grays using coarse halftone dot patterns (100–150 LPI). At close macro focus, the camera resolves individual halftone dots, creating high pixel variance and Bayer moiré color artifacts!
- **Mandatory Spec:** Use **high-DPI pigment inkjet ($\ge 1440\text{ DPI}$ stochastic micro-droplet) or offset/digital press ($\ge 300\text{ LPI}$)**, AND compute each swatch value via **trimmed mean / median** over the eroded interior ROI (`[20%..80%]` box) to guarantee immunity to dust, micro-scratches, or halftone texture.

### Pitfall 4: Printer Drift & Lot-to-Lot Ink Variation
Never trust nominal "sRGB `#808080`" numbers sent to a printer—printers drift by $5\text{–}15\%$ reflectance between ink batches and substrates!
- **Mandatory Spec (One-Time Lot Characterization):** Measure **one sample label per production print lot** with a handheld reflectance spectrophotometer (e.g., X-Rite i1Pro 3 / Datacolor Spectro, $380\text{–}730\text{ nm}$ at $10\text{ nm}$ resolution, $45^\circ/0^\circ$ geometry).
- Store that lot's exact measured **ground-truth 6 neutral reflectances $R_{\text{nom},1..6}$** and **13 canonical D65 linear sRGB vectors $\mathbf{C}_{\text{D65}}$** in a tiny ~200-byte JSON/lot-ID table (or encode the lot ID directly in the 4 corner ArUco IDs!).
- **Bonus:** With the lot's measured full reflectance spectra $R_{\text{patch}}(\lambda)$ stored in the assay config, you can even estimate the **scene illuminant class** (Daylight vs. Incandescent vs. Fluorescent vs. LED) directly from the chromatic ratios of the observed swatches!

---

## 4. Handling Ink-vs-Conjugate Metamerism on the Label (NanoAct™ Red Advantage!)

As shown in **Figure 2B**, standard matte **Red** and **Magenta** printing inks are a **much closer spectral match** to organic-dye **NanoAct™ Red (340 nm CNB)** than to plasmonic 40 nm colloidal gold! Because NanoAct Red absorbs broadly across Green and Blue (crimson hue), our standard 13-patch matte printed label (`M5b`: 6 neutral grays + 7 matte chromatic swatches including Red, Magenta, and Pink) achieves:
- **2.5% concentration RMSE** on Moderate NanoAct Red lines ($c=0.65$) across all 45 lighting/camera/glare contexts!
- **6.1% RMSE (4.3% CV)** even on dark Strong NanoAct Red lines ($c=1.60$) using `G→B` Dual-Channel HDR!

Three practical tiers depending on target clinical tolerance:
1. **Tier 1 (Zero Special Inks — Standard Matte Print, Recommended for Early NanoAct Testing):** 6 neutral matte grays ($R=0.05..0.90$, critically including a deep 5% matte black to anchor dark NanoAct lines!) + 7 standard matte chromatic swatches (**Red, Crimson/Magenta, Pink**, Green, Blue, Yellow, Cyan). Achieves **2.5–6.1% RMSE across 45 contexts**—already tighter than typical strip-to-strip biochemical CV (~5–8%).
2. **Tier 2 (Spot-Color Spectral Match — RMSE 2.1–4.0%):** Tune one matte spot-ink swatch on a spectrophotometer to match NanoAct Red's exact reflectance curve $R_{\text{NanoAct}}(\lambda)$ across $450\text{–}630\text{ nm}$ (particularly around the 546 nm fluorescent Hg spike).
3. **Tier 3 (Physics-Informed Illuminant Index — Software Only):** Fit a tiny 2-parameter empirical residual multiplier from 1 NanoAct strip photographed under 4–5 lights to remove the remaining $\pm 2\%$ fluorescent-vs-incandescent shift purely from the observed swatch residual vector.

---

## 5. Simplified 2-Ink "Smart Fiducial" Architecture (Recommended for v1 NanoAct™ Red Prototyping!)

For a dedicated **NanoAct™ Red** (or AuNP) assay, we can simplify the label dramatically—eliminating Green and Blue inks, eliminating spot-gloss varnish, eliminating separate ArUco QR blocks, eliminating the separate MTF target, and folding **all metrology functions** into **four clean $7\text{ mm} \times 7\text{ mm}$ corner fiducial quads** in a **single-pass dead-matte OBA-free print**!

![Figure 9. Simplified 2-Ink Smart Fiducial Label Blueprint](figures/fig09_simplified_smart_fiducial_label.svg)

### 5.1 Anatomy of Each $2\times 2$ Corner Fiducial Quad ($3.5\text{ mm}$ Matte Tiles)
Every corner is a crisp $2\times 2$ matte grid (`3.5 mm × 3.5 mm` per tile $\implies \sim 52\times 52\text{ px}$ at `15 px/mm`, yielding $\sim 1,000$ clean eroded interior pixels per patch):
1. **Top-Left (`K 5%`) & Top-Right (`W 90%`) separated by a $5^\circ$ slanted edge (in all 4 corners):**
   - **Sub-pixel pose & scale:** The central $2\times 2$ high-contrast X-junction provides tighter sub-pixel saddle-point homography localization than ArUco micro-bits.
   - **4-corner MTF sharpness & tilt detection:** The $5^\circ$ slanted K/W edge measures exact physical $\sigma_{\text{PSF}}\text{ (mm)}$ at *all four corners* (catching focal-plane tilt across the strip!).
   - **2D illumination shading & flare asymmetry map:** Comparing `W 90%` across the 4 corners yields a full 2D bilinear shading field $g(x,y)$, while comparing `K 5%` across the 4 corners flags asymmetric glare/flare.
2. **Bottom-Left = One Mid-Gray CRF Step (`72%`, `52%`, `34%`, `18%` across TL, TR, BL, BR):**
   - Provides a complete **6-knot monotone PCHIP inverse CRF** (`5%, 18%, 34%, 52%, 72%, 90%`).
   - Because each mid-gray sits only $3.5\text{ mm}$ from its *own* corner's `W 90%` and `K 5%` pads, every knot can be locally shading-normalized *before* fitting the global inverse CRF!
3. **Bottom-Right = 3 Crimson-Red Steps (`TL = Red-L`, `TR = Red-M`, `BL = Red-D`) + 1 Achromatic Anchor (`BR = Gray 52%*`):**
   - **Unambiguous 4-way orientation ID:** Three red corners (`Light → Mid → Dark`) plus one purely achromatic corner (`BR`) uniquely identifies all 4 rotations ($0^\circ, 90^\circ, 180^\circ, 270^\circ$) and mirror flips with zero QR clutter.
   - **Tighter NanoAct Red accuracy than full RGB:** Calibrating Finlayson Root-Polynomial strictly along the `White → Crimson` manifold where NanoAct Red actually lives cuts error nearly in half vs. full-gamut RGB!
   - **Duplicate `Gray 52%*` on `TR` and `BR`:** Provides a direct cross-window midtone local-tone-mapping (LTM) symmetry check.

### 5.2 Leveraging Wet Nitrocellulose vs. Dry Matte Label (Zero Spot-Gloss Swatch Needed!)
Dropping spot-gloss varnish keeps manufacturing strictly **1-pass dead-matte**, because **the wet nitrocellulose strip itself acts as a natural hydration and gloss differential against the dry dead-matte label**:

1. **Direct Hydration / Wetness Sensing ($R_{\text{NC,bg}} / R_{\text{label,W90}}$):**
   - Dry blank nitrocellulose has $R_{\text{dry}} \approx 0.90\text{–}0.93$ (`ratio ≈ 1.00–1.03` vs. `W 90%`).
   - Wet blank nitrocellulose ($n_{\text{water}} = 1.33$ inside $n_{\text{NC}} = 1.50$) drops scattering $S$ by $\sim 2.6\times$, lowering blank diffuse reflectance to $R_{\text{wet}} \approx 0.78\text{–}0.85$ (`ratio < 0.93`).
2. **Wet-NC Specular Glare Detection Without a Gloss Swatch:**
   - **Single-frame ceiling exceedance:** Because a wet water film on nitrocellulose is glossier than the dead-matte label, localized specular glare pushes blank NC brightness *above* its physical diffuse ceiling (`R_NC,bg / R_label,W90 > 1.04`) or creates localized bright spikes along the blank NC corridor.
   - **Live 30 FPS video shimmer differential (`fia` rolling buffer!):** Under natural tiny hand micro-movements during live preview, the dead-matte label (`W 90%`, `K 5%`) stays rock-steady, whereas specular sheen on wet NC or a plastic window **shimmers frame-to-frame**! High temporal variance of $R_{\text{NC,bg}}(x,t) / R_{\text{label,W90}}(t)$ flags live wet-strip glare immediately!
   - **Chroma desaturation & 4-corner `K 5%` asymmetry:** Specular glare washes out NanoAct Red's chroma $(R-G)/R$ relative to the matte `Red-L / Red-M / Red-D` fiducial tiles and creates asymmetry across the 4 corner `K 5%` pads.

### 5.3 Quantitative Ablation on NanoAct™ Red (45 Contexts: 5 Lights × 3 Phones × 3 Exp/Glare)

| 4-Corner Color Set (with 6 Neutrals in the 4 Corners) | Weak ($c=0.12$) RMSE | Moderate ($c=0.65$) RMSE | Strong ($c=1.60$) RMSE (CV) |
| :--- | :---: | :---: | :---: |
| **Full 13-Patch Label** (`6G + 7C`, 16 separate blocks) | 4.71% | 4.39% | 7.84% (4.6%) |
| **4-Corner Full Gamut** (`Red, Mag, Grn, Blu`) | 3.39% | 3.59% | 4.15% (3.8%) |
| **2-Ink Printed Reds (`Mid + Dark`, 17 nm metameric ink)** | **2.35%** | **1.88%** | **3.83% (3.4%)** |
| **2-Ink Printed Reds (`Light, Mid, Dark` + Mag)** | 3.60% | 4.72% | **3.23% (3.0%)** |
| **2-Ink NanoAct-Matched Reds (`Light, Mid, Dark` + Mag)** | **2.28%** | **2.80%** | **2.07% (2.0%)** |

### 5.4 Ready-to-Print 1:1 mm Prototype Sheet
A true **1:1 millimeter-exact US Letter prototype sheet** is ready at [`printable/lfa_smart_fiducial_sheet_1to1.svg`](printable/lfa_smart_fiducial_sheet_1to1.svg) (generated by [`code/generate_printable_label.mjs`](code/generate_printable_label.mjs)), containing:
- **6× Cassette Labels** ($56\times 24\text{ mm}$, $26\times 6\text{ mm}$ cutout, exact X-junction grid $45.00\times 13.00\text{ mm}$),
- **6× Bare-Strip Bench Mounts** ($56\times 22\text{ mm}$, $30\times 5\text{ mm}$ cutout, exact X-junction grid $45.00\times 11.00\text{ mm}$),
- **1× Large $17\times 17\text{ mm}$ Spectrophotometer Characterization Row** (all 9 inks on the exact same sheet for easy handheld spectro aperture alignment), and
- **1× $100.0\text{ mm}$ Caliper Scale Verification Bar** to confirm 100% actual-size printing.

---

## 6. Custom Sticker Dimensions (`L` / `W` / `square_mm`), 4-Square Viewfinder Guide, and Visual Score Card Translation

![Custom Sticker Dimensions, 4-Square Viewfinder Guide, and Flow Flip Visual Score Card](figures/fig10_fiducial_dimensions_and_scorecard.svg)

### 6.1 Strip-Referenced Sticker Layout Parameters (Arbitrary Cassettes & Windows)

To fit any physical cassette housing or bare-strip fixture without hard-coding a single sticker size, all fiducial layout parameters are referenced explicitly to the **strip's own axes** (**Length `L`** along the fluid flow axis with `+L` toward the Control line `C`, and **Width `W`** perpendicular across the strip):

| JSON Config Key (`LfaComputer::configure`) | Legacy Alias | Default | Physical Meaning |
| :--- | :--- | :---: | :--- |
| **`fiducial_rect_l_mm`** | `fiducial_grid_w_mm` | `45.0` | Center-to-center distance between Left and Right fiducial X-junctions **along strip Length** (flow axis) |
| **`fiducial_rect_w_mm`** | `fiducial_grid_h_mm` | `13.0` | Center-to-center distance between Top and Bottom fiducial X-junctions **across strip Width** |
| **`fiducial_square_mm`** | `fiducial_tile_mm` ($\times 2$) | `7.0` | Single outer side length of **one** complete $2\times 2$ fiducial square (e.g., `3.0–7.0 mm`); each of the 4 sub-squares is automatically `square_mm / 2` |
| **`fiducial_offset_l_mm`** | `fiducial_offset_x_mm` | `0.0` | Optional shift of the 4-corner rectangle center relative to the strip window center along **Length** (`+` = toward `C`) |
| **`fiducial_offset_w_mm`** | `fiducial_offset_y_mm` | `0.0` | Optional shift of the 4-corner rectangle center relative to the strip centerline across **Width** |
| **`fiducial_search_radius_mm`** | — | `0.0` *(auto)* | Hand-application search tolerance per corner (`0` = auto $\max(3.0,\; 0.5\,\text{square\_mm})$ mm, capped $< 0.42\min(L,W)$) |

**Tight black border (no `90%` outer white halo required):**
- Each $2\times 2$ fiducial square is framed by a **tight black hairline border (`~0.2 mm`) flush directly to the outer edges of the 4 sub-squares**—no surrounding `W 90%` margin is needed.
- `fia::tools::detectSmartFiducialLabel` samples each sub-square over its **24%-eroded interior** (`samplePatchMedianRGB`, green dashed boxes in Figure 10A) and evaluates the X-junction saddle at `±0.48 × (square_mm / 2)`, keeping all color measurements well clear of the outer black border even down to compact `3.0 mm` outer squares (`1.5 mm` sub-squares).

### 6.2 Live 4-Square Fiducial Viewfinder Guide (Replaces Control Line Tick Mark)

When `calibration_mode: "smart_fiducial"` is active:
1. The live viewfinder overlay **replaces the blue Control tick-mark guide** with **4 corner fiducial guide square outlines** (`guide_fid_tl`, `guide_fid_tr`, `guide_fid_bl` in red dashed; `guide_fid_br` in cyan/blue dashed for the achromatic `52%*` orientation anchor), scaled directly from `(fiducial_rect_l_mm, fiducial_rect_w_mm, fiducial_square_mm, offset_l/w)` in either Landscape or Portrait orientation.
2. Aligning the 4 printed corner squares into those 4 guide boxes immediately establishes **orientation** and the **approximate strip region**, while `LfaComputer` **still runs full automatic strip & Control-line registration** inside (`detectStripByControlLine`) rather than assuming rigid mechanical strip placement.
3. Once all 4 corners lock (`fiducials_found == 4`), `fia` renders the 4 exact homography-mapped outer square outlines (`fid_tl`, `fid_tr`, `fid_bl`, `fid_br`) in cyan.

### 6.3 Relating Calibrated Readouts to the Flow Flip Visual Scoring Card (`0.0 – 9.0`)

Human operators scoring a strip visually against a printed card cannot integrate `AUC(T)/AUC(C)` in their heads—they match the **peak color depth of the Test line** against the printed visual scale.

The exact 10-level **Flow Flip Visual Scoring Card** from [`ReferenceScripts/Flow Flip Quick Start_vv.svg`](../../ReferenceScripts/Flow%20Flip%20Quick%20Start_vv.svg) is archived as a reusable machine-readable reference in [`data/visual_scorecard_flow_flip.json`](data/visual_scorecard_flow_flip.json):

| Visual Score | Card Hex | sRGB `(R, G, B)` | Linear `G` | Peak Linear Drop $\Delta R_G$ (`dg_lin`) | sRGB Drop (`dg_srgb`) | CIE $\Delta E_{76}$ |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **0** | `#ffffff` | `(255, 255, 255)` | `1.0000` | `0.0000` | `0.0000` | `0.00` |
| **1** | `#fcf7fb` | `(252, 247, 251)` | `0.9301` | `0.0699` | `0.0314` | `3.55` |
| **2** | `#f9f3f6` | `(249, 243, 246)` | `0.8963` | `0.1037` | `0.0471` | `4.48` |
| **3** | `#f6edef` | `(246, 237, 239)` | `0.8469` | `0.1531` | `0.0706` | `6.47` |
| **4** | `#f4e7eb` | `(244, 231, 235)` | `0.7991` | `0.2009` | `0.0941` | `8.87` |
| **5** | `#edd3da` | `(237, 211, 218)` | `0.6514` | `0.3486` | `0.1725` | `16.65` |
| **6** | `#deafbf` | `(222, 175, 191)` | `0.4287` | `0.5713` | `0.3137` | `30.98` |
| **7** | `#cd7f99` | `(205, 127, 153)` | `0.2122` | `0.7878` | `0.5020` | `50.69` |
| **8** | `#ba3664` | `(186, 54, 100)` | `0.0369` | `0.9631` | `0.7882` | `79.02` |
| **9** | `#ae1d3c` | `(174, 29, 60)` | `0.0123` | `0.9877` | `0.8863` | `86.70` |

**Continuous Decimal Visual Score (`data.lines[i].visual_score`):**
- Because the card spacing is intentionally nonlinear (tight resolution on faint lines `0–4`, broader steps on strong lines `5–8`), `fia::tools::VisualScoreCard` fits a strictly monotonic **Fritsch–Carlson PCHIP interpolant** (`MonotonePchip1D`) through all 10 knots and outputs a continuous decimal score in `[0.00, 9.00]` (e.g., `2.3`) on both `data.control.visual_score` and each `data.lines[i].visual_score`:
  - In **`smart_fiducial` mode:** maps the glare-invariant calibrated absolute peak drop $\Delta R_G / R_{\text{card}}$ (`R_card = 0.90`, configurable via `visual_card_white_reflectance`) through the `dg_lin` PCHIP curve.
  - In **`linear_srgb` mode:** maps the baseline-normalized linear peak drop `signal / 255` through the `dg_lin` PCHIP curve.
  - In **`legacy` mode:** maps `signal / 255` through the `dg_srgb` PCHIP curve.
- **Bonus print synergy:** Because the Flow Flip Visual Scoring Card ink is already a crimson-rose (`#deafbf` / `#cd7f99` / `#ae1d3c`), printing the sticker's 3 Red fiducial sub-squares using the exact same ink (e.g. Scores `6`, `7`, and `9`) anchors both camera CCM calibration and human visual scoring in a single 2-ink press run.

---

*Next: [05_inverse_problem_and_hybrid_solver.md](05_inverse_problem_and_hybrid_solver.md) — Exact step-by-step inverse algorithm, quantitative benchmark, hybrid physics+data calibration, and integration blueprint for `fia::LfaComputer`.*
