# 08. 3D Recessed-Cassette Simulation Dataset & Printable Live-Phone Phantom Kit

> **Purpose:** Provide both (1) a **TRUE 1:1 mm printable physical test phantom sheet** (`lfa_test_phantom_sheet_1to1.svg`) with realistic 3D curved-bezel recessed-window cast shadows and corner-printed expected answers so you can immediately test your live smartphone Chrome extension on paper, and (2) an automated **48-scene C++17 radiometric cassette benchmark** (`sim_cassette_dataset.cpp`) evaluating the compiled `fia::LfaComputer` pipeline across cameras, lighting angles, optical blur, wet sheen, and sticker-to-window misplacement.

![Figure 12. 3D Rounded-Bezel Recessed Cassette Simulation & Validation Benchmark](figures/fig12_cassette_phantom_validation.png)

---

## 1. Molded Cassette & Rounded-Bezel Recessed Window Geometry

Real injection-molded LFA cassettes do not have sharp vertical cutout edges—the plastic lip flush with the label tapers downward through a smooth fillet into a smaller inner viewing aperture sitting **3.0 mm** above the nitrocellulose strip:

| Feature | Dimension / Coordinate | Physical Effect in Camera Image |
| :--- | :--- | :--- |
| **Smart Fiducial Sticker** | `33.0 (W) × 35.0 (L) mm` cut (`L = 25.0, W = 23.0, SQ = 6.0 mm`) | Portrait layout, 4 corner 2-ink fiducial quads, top 1D Code 128C barcode, bottom 4-digit ID, left Flow Flip `1–9` scorecard, right `2.4×` `T`/`C` + `3×` ticks |
| **Outer Bezel Lip (`z = 0 mm`)** | `11.5 (W) × 15.5 (L) mm`, corner fillet `R = 2.75 mm` | Flush with the die-cut label opening (`50%` matte gray plastic matching sticker surround) |
| **Curved Bezel Wall (`0 → -3.0 mm`)** | Quarter-ellipse smooth bevel, depth `h = 3.0 mm` | `1.50 mm` horizontal fillet width on left/right, `1.75 mm` fillet length on top/bottom; normal tilts inward toward the strip |
| **Inner Visible Aperture (`z = -3.0 mm`)** | `8.5 (W) × 12.0 (L) mm`, corner fillet `R = 1.25 mm` | True unobstructed view of the recessed floor & strip (`Y ∈ [-6.00, +6.00] mm`) |
| **Nitrocellulose LFA Strip (`z = -3.0 mm`)** | Exact **`5.0 mm` width** (`X ∈ [-2.50, +2.50] mm`), centered | `1.75 mm` dark recessed plastic floor visible on each side of the strip inside the `8.5 mm` inner opening |
| **Test (`T`) & Control (`C`) Lines** | `T` at **`Y = -1.50 mm`**, `C` at **`Y = +3.50 mm`** (`5.0 mm` pitch) | Midpoint `+1.00 mm` below window center: prioritizes light & clearance for `T` (`4.50 mm` from top inner lip vs. `2.50 mm` for `C` from bottom inner lip) |
| **Sticker Misplacement Tolerance** | Tested up to **`dx, dy ∈ ±1.0 mm`**, **`dθ ∈ ±2.5°`** | Sticker-attached fiducials move independently of the cassette window; upstream `fia` localization still locks onto the strip |

### Why 3D Cast Shadows on the Strip Matter
At an oblique light angle of `θ_el = 48°–54°` off vertical, a `3.0 mm` deep bezel wall throws a real shadow of length `h · tan(θ_el) ≈ 3.3–4.1 mm` across the `8.5 × 12.0 mm` recessed plane—sweeping **directly across the 5.0 mm LFA strip itself** and shading either the left/right half of the membrane or the Control/Test edge. In `sim_cassette_dataset.cpp`, every pixel inside the window runs a **12-step 3D ray march** against the exact quarter-ellipse curved bezel height field `z_wall(x, y)` (both direct-light shadow transmittance and hemisphere ambient occlusion).

---

## 2. Required `fia` Cassette Configuration (Critical!)

Because the inner unobstructed opening is **`12.0 mm` long** (`Y ∈ [-6.00, +6.00] mm`), leaving `strip_length_mm` at the bare-strip default (`26.0 mm`) pulls the dark 50%-gray plastic bezel walls into the 1D strip profile, bowing the Step-1 global ALS baseline. Setting `strip_length_mm = 11.4 mm` keeps the sampled profile strictly inside the clear nitrocellulose window:

```json
{
  "guide_orientation": "portrait",
  "calibration_mode": "smart_fiducial",
  "strip_length_mm": 11.4,
  "strip_width_mm": 5.0,
  "control_guess_norm_x": 0.81,
  "fiducial_rect_l_mm": 25.0,
  "fiducial_rect_w_mm": 23.0,
  "fiducial_square_mm": 6.0,
  "test_search_sigma_mm": 1.5
}
```

- Why `control_guess_norm_x = 0.81`? Along the `11.4 mm` portrait profile (`Y = -5.70 mm` top → `+5.70 mm` bottom), Control sits at `Y = +3.50 mm`, which is `(3.50 - (-5.70)) / 11.4 = 0.807 ≈ 0.81`.
- Upstream fiducial Control search is automatically bounded to `r_along_mm ≤ 0.58 · min_test_sep_mm` (`2.9 mm`) so a very strong Test line (`T ≥ C`, `#0107`/`#0108`) **never** steals the Control lock.

---

## 3. Printable 1:1 mm Live-Phone Test Phantom Sheet

**File:** [`printable/lfa_test_phantom_sheet_1to1.svg`](printable/lfa_test_phantom_sheet_1to1.svg)  
**Format:** US Letter Landscape (`279.4 × 215.9 mm`), `viewBox` set to exact page bounds (`1:1 mm` import into Adobe Illustrator / Chrome print at **100% / Actual Size**, no "Fit to Page").

### How to Use It for Live Smartphone Bench Testing
1. Print at **100% scale** on matte (ideally OBA-free) paper and verify the built-in `100.0 mm` caliper bar with a ruler.
2. Aim your smartphone running `Chrome-Ext-LFACapture` (with `calibration_mode = "smart_fiducial"` and the cassette geometry above) at any of the **12 phantoms (`#0101–#0112`)** under different room lights (overhead LED, window daylight, warm desk lamp, tilted camera angle).
3. Check the live **DeviceID** (decoded from the top 1D Code 128C barcode), **Calibrated `AUC_lin(T)/AUC_lin(C)`**, and **Visual Score (`VS`)** directly against the small-print ground-truth reference printed right below the `C` marker on every sticker corner (`r=...`, `VS=...`)—no lookup sheet required!

| ID | Scenario on Printable Sheet | Sticker Offset `(dx, dy, dθ)` | Baked-In 3D Shadow `(el, az)` | Ground-Truth `r = dG_T/dG_C` | Corner `VS` |
| :-: | :--- | :---: | :---: | :---: | :---: |
| `#0101` | Negative (Overhead) | `(0, 0, 0°)` | `22°`, `225°` | `0.00` | `0.0` |
| `#0102` | Ultra-Faint LoD | `(0, 0, 0°)` | `42°`, `195°` | `0.10` | `0.5` |
| `#0103` | Weak Positive (Side Shadow Onto T) | `(0, 0, 0°)` | `50°`, `350°` | `0.25` | `1.9` |
| `#0104` | Low-Moderate (Top-Left Shadow) | `(0, 0, 0°)` | `46°`, `230°` | `0.45` | `3.5` |
| `#0105` | Moderate (54° Steep Side Shadow) | `(0, 0, 0°)` | `54°`, `185°` | `0.65` | `4.5` |
| `#0106` | Strong (Bottom-Right Shadow) | `(0, 0, 0°)` | `48°`, `40°` | `0.90` | `5.1` |
| `#0107` | Very Strong (`T > C`, Top Shadow) | `(0, 0, 0°)` | `35°`, `275°` | `1.20` | `5.7` |
| `#0108` | Equal Match (`T = C`, Side Shadow) | `(0, 0, 0°)` | `52°`, `170°` | `1.00` | `5.2` |
| `#0109` | **Misplaced Sticker (`+0.9, -0.7 mm`)** | `(+0.9, -0.7, 0°)` | `48°`, `25°` | `0.45` | `3.5` |
| `#0110` | **Misplaced Sticker (`-1.0, +0.8 mm`)** | `(-1.0, +0.8, 0°)` | `52°`, `160°` | `0.65` | `4.5` |
| `#0111` | **Skewed Sticker (`+2.5°`)** | `(+0.4, +0.3, +2.5°)` | `45°`, `210°` | `0.45` | `3.5` |
| `#0112` | **Negative + Skewed (`-2.5°`)** | `(-0.5, -0.4, -2.5°)` | `50°`, `80°` | `0.00` | `0.0` |

> **Printer Gamut Note:** Desktop office inkjet/laser printers compress very deep reds slightly compared to real 340 nm NanoAct beads on wet/dry nitrocellulose, so printed `r` values act as an *intrinsic relative repeatability* check across phones and lighting rather than an absolute spectrophotometer transfer standard—your measured `r` across all lighting/phone angles should match within `~3–5% CV` and track the corner `r` linearly.

---

## 4. 48-Scene Digital Validation Results (`sim_cassette_dataset.cpp`)

We rendered all **12 recessed-window cassette phantoms** across **4 challenging camera/lighting/optics contexts** (`720 × 960` portrait frames at `~19 px/mm`) and processed every raw RGB image directly through the compiled `fia::LfaComputer` C++17 engine:

1. **`PhoneA_Daylight_22deg`** — Clean daylight (`22°` overhead), neutral sRGB gamma, sharp (`PSF = 0.13 mm`).
2. **`PhoneB_Warm_52degSideShad`** — Warm incandescent tint, aggressive smartphone S-curve (`contrast 1.25`), steep **`52°` side cast shadow** directly across the 5 mm strip (`PSF = 0.14 mm`).
3. **`PhoneC_Fluor_48deg_Blur`** — Cool green-tinted fluorescent, **`48°` oblique shadow**, strong optical defocus blur (`PSF = 0.21 mm`, `~3.9 px`).
4. **`PhoneB_Dim_54deg_WetSheen`** — Dim exposure (`0.72×`), S-curve, **`54°` steep shadow** onto the strip, **`8%` wet nitrocellulose specular sheen** (`PSF = 0.16 mm`).

### Per-Phantom Summary (All 4 Contexts Combined)

| ID | Scenario | True `r` | SmartFiducial Mean `± SD` | Cross-Context **CV%** | Scale (`Mean / True`) | Mean `VS` | Code 128C ID (`PSF ≤ 0.16`) | Legacy OK |
| :-: | :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `#0101` | Negative | `0.00` | `0.0110 ± 0.0102` | — | — | `0.02` | `3/3` (`100%`) | `2/4` |
| `#0102` | Ultra-Faint LoD | `0.10` | `0.1088 ± 0.0087` | **8.0%** | `1.088×` | `0.43` | `3/3` (`100%`) | `2/4` |
| `#0103` | Weak Positive | `0.25` | `0.2675 ± 0.0156` | **5.8%** | `1.070×` | `1.80` | `3/3` (`100%`) | `2/4` |
| `#0104` | Low-Moderate | `0.45` | `0.4787 ± 0.0128` | **2.7%** | `1.064×` | `3.48` | `3/3` (`100%`) | `2/4` |
| `#0105` | Moderate | `0.65` | `0.6883 ± 0.0052` | **0.75%** | `1.059×` | `4.43` | `3/3` (`100%`) | `2/4` |
| `#0106` | Strong | `0.90` | `0.9556 ± 0.0067` | **0.71%** | `1.062×` | `5.00` | `3/3` (`4/4` incl. blur) | `2/4` |
| `#0107` | Very Strong (`T > C`) | `1.20` | `1.2967 ± 0.0113` | **0.87%** | `1.081×` | `5.58` | `3/3` (`100%`) | `2/4` |
| `#0108` | Equal Match (`T = C`) | `1.00` | `1.0722 ± 0.0282` | **2.6%** | `1.072×` | `5.09` | `3/3` (`100%`) | `2/4` |
| `#0109` | **Shift `(+0.9, -0.7 mm)`** | `0.45` | `0.4746 ± 0.0127` | **2.7%** | `1.055×` | `3.44` | `3/3` (`100%`) | `2/4` |
| `#0110` | **Shift `(-1.0, +0.8 mm)`** | `0.65` | `0.6991 ± 0.0118` | **1.7%** | `1.076×` | `4.46` | `3/3` (`100%`) | `2/4` |
| `#0111` | **Skew `(+2.5°)`** | `0.45` | `0.4884 ± 0.0027` | **0.56%** | `1.085×` | `3.49` | `3/3` (`100%`) | `2/4` |
| `#0112` | **Neg + Skew `(-2.5°)`** | `0.00` | `0.0060 ± 0.0027` | — | — | `0.01` | `3/3` (`100%`) | `2/4` |

### Four Key Engineering Findings
1. **100% Detection & `0.6–2.7%` Cross-Camera Precision:** SmartFiducial succeeded on **`48 / 48` (100%)** scenes vs. **`24 / 48` (50%)** for Legacy uncalibrated sRGB (which failed 100% under defocus blur and dim+wet sheen, and suffered `-30%` to `-41%` S-curve bias on Phone B). Even with `54°` cast shadows landing on the strip and `±1.0 mm / ±2.5°` misplaced stickers, SmartFiducial held **`0.56% – 2.68%` CV** across all `r ≥ 0.45` (`5.8%` at weak `r = 0.25`, `8.0%` at ultra-faint `r = 0.10` LoD).
2. **Physical `1.069×` 3 mm Cavity Ambient-Occlusion Factor (Cancels in Lot Curves):** Because Control (`Y = +3.50 mm`) lies only `2.50 mm` from the bottom inner bezel wall (`Y = +6.00 mm`) whereas Test (`Y = -1.50 mm`) sits `4.50 mm` from the top wall, the 3 mm deep cavity shades Control by `~6.4%` more diffuse ambient occlusion than Test (`I_C ≈ 0.936 · I_T`). Because `AUC_lin` scales linearly with local incident irradiance, `AUC_lin(T)/AUC_lin(C)` carries a **constant `1.069×` multiplicative cassette geometry factor** across every camera and lighting condition—meaning it cancels identically when measuring lot calibration curves inside the same cassette housing while preserving `< 3%` precision CV.
3. **Code 128C Optical Nyquist Blur Limit (`PSF ≤ 0.16 mm`):** The black-on-gray 1D Code 128C barcode (`0.22 mm` 1-module X-dimension) decoded **`36 / 36` (100.0%)** across daylight, warm S-curve + `52°` shadow, and dim + `54°` shadow + `8%` wet sheen (`PSF = 0.13–0.16 mm`), but dropped to `1 / 12` at `PSF = 0.206 mm` (`PhoneC_Fluor_48deg_Blur`) where the Gaussian blur sigma equals the single-bar width. Practical rule: rely on the live slanted-edge MTF focus gate (`psf_sigma_mm ≤ 0.17 mm`) before locking barcode reads (or widen X-dim to `0.25 mm` if extra focus margin is needed).
4. **Two Real `fia` Localization Bugs Caught & Fixed by This Dataset:**
   - Tightened upstream fiducial Control search half-radius to `min(r_along_mm, 0.58 * min_test_sep_mm)` (`2.9 mm`) in [`lfa_computer.cpp`](../../computers/lfa/src/lfa_computer.cpp) so strong `T ≥ C` lines (`#0107`, `#0108`) cannot steal the Control lock.
   - Snapped `est.pose` and `est.control_hint_norm_x` to `sf_model.inferred_strip_pose` on fallback fiducial lock and raised Tier-2 X-junction peak capacity (`22 → 32`) in [`color_calib.cpp`](../../tools/src/color_calib.cpp).

---

## 5. Reproducible Commands

```bash
# 1. Regenerate the 1:1 mm printable live-phone phantom sheet SVG
node research/lfa_colorimetry/code/generate_phantom_test_sheet.mjs

# 2. Build & run the 48-scene 3D curved-bezel C++17 cassette dataset (after `make test`)
clang++ -std=c++17 -O3 -Itools/include -Icomputers/lfa/include \
  build/obj/tools/*.o build/obj/computers/lfa/lfa_computer.o \
  research/lfa_colorimetry/code/sim_cassette_dataset.cpp -o /tmp/sim_cassette_dataset
/tmp/sim_cassette_dataset

# 3. Convert preview PPM frames to PNG (macOS sips) & regenerate Fig 12
for f in /tmp/cassette_preview_*.ppm; do sips -s format png "$f" --out "${f%.ppm}.png" >/dev/null; done
Rscript research/lfa_colorimetry/code/plot_cassette_dataset.R
```
