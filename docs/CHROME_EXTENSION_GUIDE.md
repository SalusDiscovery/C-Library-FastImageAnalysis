# FIA LFA Phone Capture — Chrome Extension User & Parameter Guide

**Companion Reference:** [FastImageAnalysis Methods & Architecture](METHODS_AND_ARCHITECTURE.md) (`METHODS_AND_ARCHITECTURE.pdf`) · **Applies To:** `Chrome-Ext-LFAPhoneCapture` (`v1.0+`) & `Chrome-Ext-LFACapture` · **Engine:** `fia` C++17 → WASM

> **Purpose:** This concise, visual guide explains every setting exposed in the Chrome Side Panel, organized section-by-section to match the extension UI. It is designed both as a standalone reference and as an in-extension Help tab. For full mathematical derivations, 100-frame benchmarks, and C++ architecture, see [`METHODS_AND_ARCHITECTURE.md`](METHODS_AND_ARCHITECTURE.md).

---

## Quick-Start Workflow (4 Steps)

1. **Pair Your Phone:** Open the Chrome Side Panel next to your Google Sheet and scan the QR code with your smartphone camera. The badge turns **`P2P WI-FI`** (direct LAN) or **`E2E RELAY`** (encrypted fallback) and collapses the QR automatically.
2. **Paste the Header (Optional):** Click **`Copy Header`** at the top of the Side Panel and paste (`Cmd+V` / `Ctrl+V`) into Row 1 of your spreadsheet. *(Even if you skip Row 1 or prepend experimental-condition columns on the left, live row plotting still works.)*
3. **Align & Capture:** Fit the strip inside the thin solid blue perimeter box (which holds a consistent camera distance), aligned along the yellow dashed centerline with its Control line directly under the blue dashed Control guide line. Once the strip reaches **`LOCKED`**, tap **Capture** on your phone, click **`Remote Capture`**, or press your quick-key (**`Shift+Space`**). The 32-column row auto-inserts into Google Sheets, advances to the next row (`↓`), and plays one confirmation chime on the phone.
4. **Inspect & Tune:** Click any row in Google Sheets — the **Sheet Row Plot** follows your selection automatically. Use **Tune Background, Peak & Shoulder Parameters** to test adjustments live on stored data, then click **`Apply to Phone`** and **`Save JSON`** to save your assay preset.

---

## 1. Assay Presets & Capture Quick-Key

![Master Figure 1 — Assay Presets, Local Persistence & Capture Quick-Key Workflow](figures/ext_fig1_presets_capture.svg)

### 1.1 Assay Presets (Repo JSON & Local Persistence)

| UI Control | Default | What It Does & When to Adjust |
|---|---|---|
| **Active preset** | `Default LFA (Standard)` | Loads a curated parameter bundle from `presets/*.json` (`default-lfa`, `narrow-dipstick`, `broad-cassette`). |
| **Status pill** (`PRESET CLEAN` / `EDITED (N)` / `REPO UPDATED`) | `PRESET CLEAN` | Shows whether your local settings match the loaded preset (`CLEAN`), have unsaved local tweaks (`EDITED`), or have a newer version available after a `git pull` (`REPO UPDATED`). |
| **Reload Preset** | — | Resets local tweaks back to the established repo preset file. |
| **Load JSON / Save JSON** | — | Import a custom `.json` preset from disk, or export your current tuned parameters to commit into `presets/` for version control across lab machines. |

### 1.2 Capture & Quick-Key

| UI Setting | Stored Key | Default | What It Does & When to Adjust |
|---|---|---|---|
| **Auto-insert row into Google Sheets** | `autoInsertSheets` | `ON` | Automatically pastes each captured row into the selected Google Sheets cell (works even when Chrome is in the background). Turn `OFF` if you only want clipboard copy for Excel/Numbers. |
| **Auto-advance to next row (`↓`)** | `autoAdvanceRow` | `ON` | Presses `Esc` (exiting the formula bar if needed) then `ArrowDown` after every insert so repeated captures fill consecutive rows hands-free. |
| **Require LOCKED before capture** | `requireLocked` | `ON` | Blocks capture until the rolling stability gate reaches `LOCKED`. Turn `OFF` only for quick single-frame diagnostic grabs. |
| **Audio confirmation chime** | `chime` | `ON` | Plays a single confirmation chime on the phone **only after** round-trip confirmation that the row landed in Google Sheets (silence means the insert did not complete). |
| **Remote capture quick-key** | `hotkey` | `Shift+Space` | Global shortcut inside Google Sheets / Excel Web to trigger phone capture (automatically ignored while typing in a cell or formula bar). Hover **`Remote Capture`** to check your active shortcut. |

> **Practical Tip:** Local parameter changes persist automatically across Chrome restarts and extension reloads. Watch for the amber **`EDITED (N)`** pill — if a tweak improves an assay, click **`Save JSON`** so teammates can load the exact same setup.

---

## 2. Spreadsheet & Clipboard Output

![Master Figure 2 — Fixed 32-Column Export, Max Pixel Spans & Single-Cell Profile_Vector](figures/ext_fig2_spreadsheet_export.svg)

Every header row and every captured data row has an identical **32-column** layout (for single Test line `T_A`): KPIs first (`T_Peak`, `C_Peak`, `TC_Peak`, `T_AUC`, `C_AUC`, `TC_AUC`), followed by QC metadata, Control/Test feature coordinates, `Vec_Source`, `Px_Test_Side`, `Px_Other_Side`, **`Vector_Marker` (`*`)**, and **`Profile_Vector`** (`[-0.12,0.05,…,181.30,…]`).

| UI Setting | Engine / Export Key | Default | What It Does & When to Adjust |
|---|---|---|---|
| **Raw profile signal** | `vectorSource` (`Vec_Source`) | `smooth` | Chooses which 1D profile is packed into `Profile_Vector`: **`smooth`** (illumination-scaled Step-1/Step-2 ALS + Gaussian peak smoothing — matches plotted peaks/AUC), **`sig_rel`** (Step-1 ALS baseline-relative scaled `[bg(x), 255] → [0, 255]`), or **`raw`** (unscaled inverted green `255 − G`). |
| **Max test-side span (px from C)** | `pxTestSide` (`Px_Test_Side`) | `160 px` | Maximum number of raw pixels exported on the Test-line side of Control (`px_0`). Unused out-of-strip pixels are **trimmed automatically** (zero blank cells), and `Px_Test_Side` records the exact 0-based index of Control `px_0` inside `Profile_Vector`. Increase if the Span Advisor warns of clipping at high zoom. |
| **Max opposite-side span (px from C)** | `pxOtherSide` (`Px_Other_Side`) | `50 px` | Maximum number of raw pixels exported past the Control line (away from Test). Unused trailing pixels are trimmed automatically, and `Px_Other_Side` records the exact count emitted. |
| **Re-Check Span** | — | — | Re-arms the automatic first-acquisition Span Advisor check if you change camera distance or cassette geometry mid-session. |

> **R `data.table` & `read.clipboard()` Tip:** Because `Profile_Vector` is a single bracketed JSON-array cell (`[v0,v1,…]`), every row has the same 32 columns for `read.table(..., header = TRUE, sep = "\t")` and CSV exports (`data.table::fread`). Control pixel `0` sits at 1-based index `Px_Test_Side + 1` inside each unpacked vector (`px <- seq_along(vec) - 1L - Px_Test_Side`).

---

## 3. LFA Detection & Guide (Synced Live to Phone)

![Master Figure 3 — LFA Detection, Viewfinder Guide & Finite-Support Beta Prior](figures/ext_fig3_detection_beta_prior.svg)

These controls govern how the phone locates the Control line, rejects gray cassette shadows or text, and searches for the Test line inside a finite-support skewed Beta window.

| UI Setting | Engine Key | Default | What It Does & When to Adjust |
|---|---|---|---|
| **Viewfinder guide** | `guide_orientation` / `registration_mode` | `Portrait (Search Down)` | **`Portrait`** (default): Control on top blue dashed line inside the thin blue `18 × 4.5 mm` perimeter, searches Test downward along the yellow centerline. **`Landscape`**: Control on right blue dashed line, searches Test left. **`Auto`**: unguided strip-box detection (use when cassette orientation varies). |
| **Conjugate color** | `conjugate_color` | `Magenta / Red / Gold` | Enables white-balanced relative green-channel chroma scoring (`G / max(R, B)`) to suppress neutral gray shadows/plastics. Switch to **`Any`** for black carbon nanoparticles, blue latex, or monochrome strips. |
| **Test peak distance (mm)** | `test_offset_mm` | `-5.0 mm` | Expected distance $d_{\text{mode}}$ (magnitude of `test_offset_mm`) from Control (`0 mm`) to the Test line (peak prior weight $W = 1.0$). Measure your strip with a ruler and update if your Test line sits farther away (e.g., `-7.5 mm`). |
| **Beta min distance (mm)** | `test_min_dist_mm` | `3.5 mm` | Hard inner boundary $d_{\min}$ ($t = 0$, $W = 0$) preventing Control-line shoulders from ever being misidentified as a Test line. Lower slightly (e.g., `2.5–3.0 mm`) for tightly spaced strips. |
| **Beta peak position (0–1)** | `test_beta_mode_t` | `0.20` | Normalized location $t_m$ of the Test peak inside the finite Beta window $[d_{\min}, d_{\max}]$, setting the hard outer cutoff $d_{\max} = d_{\min} + (d_{\text{mode}} - d_{\min}) / t_m$ (`11.0 mm` at defaults). Smaller values extend the outer tail toward the sample pad; larger values tighten $d_{\max}$. |
| **Test search SD (mm)** | `test_search_sigma_mm` | `1.0 mm` | Effective local width $\sigma$ near the expected Test peak. Tighten (`0.6–0.8 mm`) when cassettes have nearby shadow edges; widen (`1.5–2.5 mm`) if strip placement or manufacturing offset varies widely. |
| **Magenta ratio penalty ($p$)** | `magenta_ratio_penalty` | `2.0` | Exponent controlling how strongly neutral gray peaks are down-weighted relative to magenta/red/gold dye. Set `0` to disable chroma weighting without changing conjugate mode. |
| **Peak noise floor ($\times$MAD)** | `min_peak_mad_mult` | `3.5` | Minimum height above background (in multiples of robust background noise MAD) required to call a Test peak present. Lower (`2.5–3.0`) for ultra-faint LoD assays; raise (`4.5–5.0`) if noisy membranes produce false positives. |

> **Practical Tip:** If a cassette's plastic housing shadow near the sample pad is being picked up as a false Test line, first check that **Conjugate color** is `Magenta`, then increase **Beta peak position (`0.25–0.35`)** to pull $d_{\max}$ inward away from the cassette edge.

---

## 4. Background, Peak & Shoulder Analysis (Synced Live)

![Master Figure 4 — 2-Step ALS Background, Warrick Shoulders & Adaptive Window Knee](figures/ext_fig4_background_warrick_knee.svg)

After extracting the inverted green 1D profile $z(x) = 255 - G(x)$, the engine achieves **illumination invariance** via **Step-1 Global ALS + Baseline-Relative Scaling** (`adjustIntensity`): rather than simply subtracting the baseline, each pixel is linearly rescaled from $[\text{bg}(x), 255] \rightarrow [0, 255]$:

$$\text{sig\_rel}(x) = \frac{z(x) - \text{bg}(x)}{255 - \text{bg}(x)} \times 255$$

This anchors the local white-membrane baseline $\text{bg}(x)$ at `0` while pinning full darkness at `255`, keeping peak heights invariant to ambient exposure or uneven shading. Gaussian peak smoothing (`rollGaussian1D`), **Step-2 Local ALS** (under masked peak intervals), and the **Warrick rolling endpoint-chord method** then locate exact peak shoulders, with both peak height (`T_Peak`, `C_Peak`) and integrated area (`T_AUC`, `C_AUC`) measured down to the Step-2 local ALS baseline ($y = 0$).

| UI Setting | Engine Key | Default | What It Does & When to Adjust |
|---|---|---|---|
| **Quantification mode** | `local_bg_mode` | `Warrick (2-Step ALS)` | **`Warrick`** finds peak shoulders via the rolling endpoint-chord method on the Step-2 local ALS signal (recommended). **`ALS`** uses symmetric fixed-width bounds around each peak. |
| **Global ALS $\lambda$ factor** | `als_lambda_factor` | `8.0` | Controls Step-1 global baseline stiffness ($\lambda_1 \propto \lambda_{\text{factor}} \cdot L^2$). Higher values produce a stiffer, flatter baseline that never dips into wide peaks; lower values track sharper lighting gradients. |
| **Global ALS $\log_{10}(p)$** | `als_p` ($10^x$) | `-5.5` | Asymmetry weight of Step-1 ALS ($p = 3.16 \times 10^{-6}$). More negative values hug the lower membrane trough more aggressively; less negative values (`-4.0`) sit slightly higher through noisy troughs. |
| **Local ALS stiffness ($\times$)** | `local_als_lambda_mult` | `2.0×` | Multiplier on Step-2 local ALS smoothness after masking detected peak intervals. Keeps the final `y = 0` baseline clean and level underneath strong Test/Control peaks. |
| **Peak smoothing ($\times$sw)** | `peak_smooth_mult` | `0.35` | Zero-phase Gaussian smoothing width (`rollGaussian1D`) as a fraction of nominal stripe width (`0.9 mm`). Suppresses single-pixel speckle before peak/shoulder picking (`0` disables smoothing). |
| **Adaptive window width (Control knee)** | `adaptive_peak_window` | `ON` | Sweeps candidate Warrick shoulder windows on the high-SNR Control line and stops automatically when marginal AUC gain plateaus (capturing `~98%` of true peak area across both sharp and broad strips), then transfers that optimal width to the Test line. |
| **Adaptive AUC gain knee (%)** | `adaptive_auc_gain_thresh` | `5.5%` | Stopping threshold $g(W) = (\Delta\text{AUC}_0 / \Delta W) / H_C$ for adaptive window sizing. Lower (`3–4%`) widens shoulders into broad tails; higher (`7–9%`) keeps shoulders tighter around sharp bands. |
| **Fixed shoulder window ($\times$sw)** | `peak_win_mult` | `3.2` | Fixed shoulder-search span used **only when Adaptive window width is `OFF`** (in multiples of nominal stripe width `sw`). |

> **Practical Tip:** You don't have to guess these settings blind — click any previously captured row in Google Sheets, expand **Tune Background, Peak & Shoulder Parameters** directly under the **Sheet Row Plot**, adjust values to watch the shoulders and KPIs update live, and click **`Apply to Phone`** once it looks right.

---

## 5. Rolling Filter & Lock Stability (Synced Live)

![Master Figure 5 — Rolling Profile Buffer (N), Rosner ESD Outlier Culling & Lock Stability](figures/ext_fig5_rolling_esd_lock.svg)

Rather than relying on a single noisy video frame, the engine registers the last $N$ consecutive 1D profiles to sub-pixel Control alignment, culls transient glare or motion-blur frames via Rosner's Generalized ESD test, and outputs a clean median profile once the Control peak stabilizes.

| UI Setting | Engine Key | Default | What It Does & When to Adjust |
|---|---|---|---|
| **Rolling frames ($N$)** | `rolling_frames` | `9 (Recommended)` | Number of recent aligned frames averaged/median-filtered in the rolling buffer (`1, 3, 5, 7, 9, 11, 13, 15`). Higher $N$ cuts noise further (`>2×` MAD reduction at `N = 9`) at the cost of a slightly longer settle time (~0.6 s at 15 fps). |
| **Rosner ESD outlier filter** | `rolling_outlier_confidence` | `0.99 (N≥7)` | Statistical confidence level for rejecting transient glare/blur outlier frames from the rolling buffer (`Off`, `0.95` for `N = 5`, `0.99` for `N ≥ 7`). |
| **Lock max Control dev (%)** | `lock_max_ctrl_rel_dev` | `6.0%` | Maximum allowed relative deviation of kept frames from the rolling median Control peak to reach **`LOCKED`**. Raise (`8–10%`) if handheld tremor or auto-exposure flicker slows locking; tighten (`3–4%`) on a fixed benchtop stand. |
| **Lock max culled outliers** | `lock_max_culled_outliers` | `2` | Maximum number of ESD-culled outlier frames permitted while still declaring **`LOCKED`** (at `N = 9` and default `2`, `7/9`, `8/9`, and `9/9` clean frames all lock cleanly). Set `0` for strict zero-outlier benchtop acquisition. |

---

## 6. Connection, Live Sheet Plotter & Session Tools

![Master Figure 6 — Encrypted Phone Link, Auto-Follow Sheet Plotter & Live 1D Re-Analyzer](figures/ext_fig6_connection_reanalyze.svg)

| UI Setting / Control | Default | What It Does & When to Adjust |
|---|---|---|
| **Hosted Phone App URL** | `https://salusdiscovery.github.io/Chrome-Ext-LFAPhoneCapture/` | Base URL encoded into the pairing QR code (serves the on-phone WASM PWA from GitHub Pages `/docs`). Change only if hosting your own fork or local LAN server. |
| **Signaling Broker** | `wss://broker.emqx.io:8084/mqtt` | WebSocket signaling & E2E AES-GCM encrypted relay broker used when corporate Wi-Fi blocks direct WebRTC P2P. All strip data is end-to-end encrypted with the QR key before leaving the phone. |
| **Local Test Tab** | — | Opens the bundled local phone UI in a browser tab so you can test pairing, presets, and spreadsheet export on one computer without a smartphone. |
| **Clear History** | — | Clears the in-memory session capture buffer used by **`Copy All (N)`** and **`Re-Copy Row`** (does not affect Google Sheets). |
| **Sheet Row Plot (`↻`, `Linear`/`Asinh`)** | Auto-follow `ON` | Automatically follows whichever row you click in Google Sheets (even with missing headers or prepended condition columns), clears cleanly on blank/header rows, and lets you toggle **Linear** vs. **Asinh** Y-axis scaling for viewing weak Test peaks alongside a strong Control peak. |

---

## 7. Quick Troubleshooting Cheat Sheet

| Symptom | Likely Cause | First Setting to Adjust |
|---|---|---|
| Strip stays `TRACKING` and won't `LOCK` | Handheld jitter or lighting flicker exceeding `±6%` | Raise **Lock max Control dev (%)** to `8–10%` or reduce **Rolling frames ($N$)** to `5–7`. |
| Cassette shadow or edge picked as Test line | Shadow is inside the Beta tail or chroma penalty is off | Verify **Conjugate color** = `Magenta`, raise **Beta peak position** (`0.25–0.35`), or raise **Magenta ratio penalty** (`2.5–3.0`). |
| True Test line is missed (reads `0`) | Test line is farther from Control than expected or very faint | Measure distance and update **Test peak distance (mm)**; widen **Test search SD (mm)** (`1.5–2.0`); lower **Peak noise floor** (`2.5–3.0`). |
| Shoulders cut off wide/diffuse peak tails | Adaptive knee threshold is too high for broad bands | Lower **Adaptive AUC gain knee (%)** to `3.5–4.5%` (test live in the Sheet Row Plot re-analyzer first). |
| Shoulders pull in a neighboring bump | Window expanded too wide on a sharp/crowded strip | Raise **Adaptive AUC gain knee (%)** (`6.5–8.0%`) or lower **Beta min distance** check; confirm **Quantification mode** = `Warrick`. |
| Black/carbon or blue Test line reads weak | Magenta chroma penalty is suppressing non-magenta dye | Switch **Conjugate color** to **`Any (incl. Black/Blue)`**. |
| Capture inserts into cell but doesn't move down | Cursor was actively editing text inside the formula bar | Press `Esc` once so only the cell outline is selected, ensure **Auto-advance (`↓`)** is `ON`, and verify extension version matches (`v1.0.2+`). |

---

*For complete mathematical definitions of the 2-Step ALS solver, Warrick rolling endpoint-chord shoulder finder, finite-support Beta prior, Rosner ESD outlier culling, and 100-frame empirical benchmarks, see [`METHODS_AND_ARCHITECTURE.md`](METHODS_AND_ARCHITECTURE.md).*
