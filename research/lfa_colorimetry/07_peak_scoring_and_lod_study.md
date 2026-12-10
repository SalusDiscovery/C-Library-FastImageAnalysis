# 07. Unified Warrick Peak Scoring, Distance Penalty Math, and Positive/Negative Monte Carlo Study

> **Goal:** Document the exact mathematics of the unified Warrick chord-window Test-line peak scorer in [`lfa_computer.cpp`](../../computers/lfa/src/lfa_computer.cpp), compare it explicitly against the original Python/R Control-line and Test-line scoring equations, and quantify positive identification accuracy and true-negative location/LoB variability via a 6,800-trial Monte Carlo simulation through the real compiled `fia::LfaComputer` pipeline.

---

## 1. Unified Pure-Warrick Test Peak Scoring Pipeline

When `local_bg_mode = "warrick"`, the fallback that previously mixed chord-window AUC with full-window `max(0, diff)` AUC on flat troughs has been **removed**. Every Test-line readout now comes from one consistent physical algorithm:

1. **Control-Derived Shoulder Width (`w_auc`):** Adaptive Warrick window optimization (`adaptive_peak_window = true`) sweeps odd window widths upward on the strong Control peak until the normalized marginal AUC gain $(\Delta\text{AUC}/\Delta w)/H_C \le 0.055$ (with chord-collision guarding), locking a single physically matched shoulder width $w_{\text{auc}}$ (typically $\sim 2.4\text{ mm}$ for a $0.90\text{ mm}$ FWHM band).
2. **Full-Region Warrick Scan (`[3.5, 11.0] mm`):** Using Control's $w_{\text{auc}}$, `tools::findPeaksWindowAUC(z3_pad, w_auc, subtract_chord = true)` slides across the entire finite Beta Test window $[d_{\min}, d_{\max}]$, enumerating **every** valid Warrick chord-window peak candidate $i = 1, \dots, M$.
3. **Pedestal-Free Chord Prominence ($H_i$):** Each candidate's peak height is measured **above its local Warrick shoulder chord** rather than above $y = 0$:
   $$H_i = \max\!\big(0,\; y_{\text{peak}, i} - y_{\text{chord}, i}\big), \qquad y_{\text{chord}}(k) = y_0 + \frac{y_{w-1} - y_0}{w - 1}\,k$$
   > **Why this matters (discovered during simulation):** Step-1 global ALS uses $p = 10^{-5.5}$ so it hugs the bottom of the noise envelope, leaving a $\sim +1.2\text{ DN}$ deterministic floor pedestal on `z3`. Scoring raw $y_{\text{peak}}$ inflated blank noise near $-5.0\text{ mm}$ by $\sim 5\times$ in 9-frame rolling mode (crushing off-center positive detection at $-8.0\text{ mm}$ from $75\text{–}100\%$ down to $0\%$). Subtracting $y_{\text{chord},i}$ cancels any constant pedestal and linear baseline tilt identically.
4. **Score Every Candidate & Pick the Single Winner:** Each candidate is scored by Eq. (1) below. Step-2 localized shoulder ALS (`local_als`) then flattens the winning peak's neighborhood so $y = 0$ is the true local membrane shoulder, and the winning peak is quantified directly (`signal = peak_hi - local_bg`, `auc = auc_to_zero` between Warrick shoulders $[x_1, x_2]$). If zero valid Warrick peaks exist in the search region, the algorithm honestly reports `signal = 0`, `auc = 0`, `edges_valid = false`.

---

## 2. Explicit Scoring Equations & Comparison to Python/R

### 2.1 Current `fia` Skewed Beta Distance Penalty $W_{\text{Beta}}(d)$

Let $d_i = |x_i - x_C|$ be the physical distance (mm) from the Control anchor along the assumed Test direction, with:
- Finite lower exclusion bound $d_{\min} = \text{test\_min\_dist\_mm} = 3.5\text{ mm}$ (clears Control shoulders),
- Expected Test-line mode $d_{\text{mode}} = |\text{offset\_mm}| = 5.0\text{ mm}$,
- Normalized mode position $t_m = \text{test\_beta\_mode\_t} = 0.2 \in (0.05, 0.95)$,
- Finite window length and upper bound:
  $$L_{\text{win}} = \frac{d_{\text{mode}} - d_{\min}}{t_m} = \frac{5.0 - 3.5}{0.2} = 7.5\text{ mm}, \qquad d_{\max} = d_{\min} + L_{\text{win}} = 11.0\text{ mm}.$$

Mapping $d_i \in (d_{\min}, d_{\max})$ to the unit interval $t_i = (d_i - d_{\min}) / L_{\text{win}} \in (0, 1)$, the concentration exponent $k$ matches a local Gaussian width $\sigma = \text{test\_search\_sigma\_mm}$ at the mode while keeping $\alpha = k t_m + 1 > 1$ and $\beta = k(1 - t_m) + 1 > 1$:
$$k = \operatorname{clamp}\!\left(t_m(1 - t_m)\left(\frac{L_{\text{win}}}{\sigma}\right)^2,\; 2,\; 40\right) \;\xlongequal{\text{default}}\; \operatorname{clamp}\!\left(\frac{9.0}{\sigma^2},\; 2,\; 40\right).$$

The **exact distance-penalty weight** (mode-normalized so $W_{\text{Beta}}(d_{\text{mode}}) = 1.0$ exactly and $W_{\text{Beta}} = 0$ outside $(d_{\min}, d_{\max})$) is:
$$W_{\text{Beta}}(d_i) = \begin{cases} \displaystyle \left[\left(\frac{t_i}{t_m}\right)^{t_m} \left(\frac{1 - t_i}{1 - t_m}\right)^{1 - t_m}\right]^k, & d_{\min} < d_i < d_{\max}, \\[10pt] 0, & \text{otherwise.} \end{cases}$$

Evaluating $W_{\text{Beta}}(d)$ at key Test distances for the four simulated $\sigma$ values:

| Beta scale $\sigma$ (mm) | Concentration $k$ | $W(4.2\text{ mm})$ | $W(5.0\text{ mm})$ (mode) | $W(6.5\text{ mm})$ | $W(8.0\text{ mm})$ | $W(9.5\text{ mm})$ |
|---:|---:|---:|---:|---:|---:|---:|
| **0.6** (tight) | 25.0 | 0.269 | **1.000** | 0.101 | 0.00023 | 0.00000 |
| **1.0** (legacy) | 9.0 | 0.624 | **1.000** | 0.439 | 0.0488 | 0.00073 |
| **1.5** (**default**) | 4.0 | 0.811 | **1.000** | 0.693 | 0.262 | 0.0401 |
| **2.5** (broad floor) | 2.0 | 0.900 | **1.000** | 0.833 | 0.512 | 0.200 |

### 2.2 Full Combined Test Peak Score

Every Warrick peak $i \in [d_{\min}, d_{\max}]$ is scored by multiplying its local chord prominence $H_i$ by $W_{\text{Beta}}(d_i)$, the continuous white-balanced magenta chroma ratio discriminator $M_{\text{chroma}}(x_i)$, and an optional rank divisor (off by default, $p_{\text{rank}} = 0$):
$$\text{Score}_i = \frac{H_i \cdot W_{\text{Beta}}(d_i)}{\max\!\big(1,\; \text{Rank}(|x_i - x_{\text{exp}}|)^{\,p_{\text{rank}}}\big)} \cdot M_{\text{chroma}}(x_i) \tag{1}$$
where for red/magenta conjugates (NanoAct Red / AuNP, $p_{\text{chroma}} = 2.0$):
$$M_{\text{chroma}}(x_i) = \frac{1}{\max\!\big(0.05,\; r_{\text{rel}}(x_i)^{\,p_{\text{chroma}}}\big)}, \qquad r_{\text{rel}}(x_i) = \frac{\big[G/\max(R,B)\big]_{\text{peak}}}{\max\!\big(0.15,\; \big[G/\max(R,B)\big]_{\text{flanks}}\big)}.$$
Neutral gray shadows keep $r_{\text{rel}} \approx 1.0 \Rightarrow M_{\text{chroma}} \approx 1.0$, whereas a red/magenta line dips $r_{\text{rel}} < 1.0 \Rightarrow M_{\text{chroma}} > 1.0$.

### 2.3 Explicit Comparison to Original Python & R Scoring

| Stage / System | Source File | Exact Scoring Equation | Key Behavioral Difference |
|---|---|---|---|
| **Python Control Registration** | `ReferenceScripts/FlowAnalysisScripts.py:70-84` | $\displaystyle \text{Score}_i = \frac{R_i}{\text{Rank}(d_i)}$ | **Ordinal rank only** (`p = 1`). Metric-blind: a peak $0.1\text{ mm}$ away and a peak $4.0\text{ mm}$ away both receive $\text{Rank} = 1$ if closest; adding/removing one noise peak discontinuously rescales all farther peaks. |
| **Python Notebook Control Reg.** | `Flow direct - LAM.ipynb` (`dist_rank_power = 2`) | $\displaystyle \text{Score}_i = \frac{R_i}{\text{Rank}(d_i)^2}$ | Steeper ordinal decay (`1, 1/4, 1/9, ...`), still discontinuous and blind to physical mm separation. (`fia` keeps this as a secondary factor on Control registration layered *inside* the rotated elliptical ROI + Gaussian guide prior.) |
| **Python / R Test Quantification** | `FlowAnalysisScripts.py:285-308`, `LFAReaderApp.R:186-198` | $\displaystyle \arg\max_{|x - (x_C + \Delta_{\text{sep}})| < 0.5 w_{\text{bg}}} \big(z_3(x) - \hat{b}_{\text{local}}(x)\big)$ | **Hard narrow boxcar** ($\approx \pm 0.7\text{ mm}$), no distance weighting, no Warrick shoulder chord check. Works when `stripeSep` is fixed and exact, but completely misses Test lines shifted $> 0.7\text{ mm}$ (cassette variation or zoom error). |
| **`fia` Unified Warrick + Beta** | `computers/lfa/src/lfa_computer.cpp:2386-2565` | $\displaystyle \arg\max_{i \in [3.5, 11.0]\text{ mm}} H_i \cdot W_{\text{Beta}}(d_i) \cdot M_{\text{chroma}}(x_i)$ | **Continuous, physical-mm, right-skewed finite prior** over the full $7.5\text{ mm}$ Test region: zero jump discontinuities, guards strictly against Control shoulder bleed ($d \le 3.5\text{ mm}$), accommodates larger C-to-T cassette spacing smoothly, and quantifies exclusively on genuine Warrick shoulder peaks. |

---

## 3. Monte Carlo Simulation Design & Results (`N = 6,800` Trials)

Simulated via [`code/sim_peak_scoring.cpp`](code/sim_peak_scoring.cpp) running the **exact compiled `fia::LfaComputer` pipeline** (`Control = 85 DN`, `FWHM = 0.90 mm`, `px_per_mm = 22`, realistic indoor smartphone ISO 400–800 CMOS read+shot noise yielding `bg_noise_mad = 0.649 DN` single-frame and `0.188 DN` 9-frame rolling with hand jitter, `median_window = 1`, `suppression_factor = 1.0`, `min_peak_mad_mult = 0.0`).

### Units Reference: What `DN` Means vs. the Flow Flip Visual Score Card

`DN` (**Digital Number** / ADU) is an 8-bit green-channel gray-level drop (`0–255`, where `1 DN = 1/255 ≈ 0.39%` of full scale). Mapped against [`data/visual_scorecard_flow_flip.json`](data/visual_scorecard_flow_flip.json):

| Amplitude (DN) | % of 8-bit Green | Flow Flip Visual Score | Interpretation |
|---:|---:|---:|---|
| `0.19 DN` (`rolling9` `bgMAD`) | 0.07% | — | 9-frame rolling 1D noise floor |
| `0.65 DN` (`single` `bgMAD`) | 0.25% | — | Single-frame 1D noise floor |
| `1.0 – 4.5 DN` | 0.4% – 1.8% | **0.1 – 0.6** | Sub-Score-1 (fainter than the faintest card swatch) |
| `7.0 DN` | 2.7% | **~0.9** | Right at Visual Score 1 (`8 DN`) |
| `12.0 DN` | 4.7% | **2.0** | Visual Score 2 (`12 DN`) |
| `25.0 DN` | 9.8% | **4.1** | Visual Score 4 (`24 DN`) |
| `85.0 DN` (Control) | 33.3% | **6.1** | Visual Score 6 (`80 DN`) |

![Unified Warrick + Beta Peak Scoring Monte Carlo Results](figures/fig11_peak_scoring_monte_carlo.png)

### 3.1 Study A — True Negatives (`T = 0`): Warrick Hit Rate, Location Variability & LoB

| Acquisition | $\sigma$ (mm) | $k$ | $N$ | `bgMAD` (DN) | Valid Warrick % | `peak_x_mm` Mean $\pm$ SD | Blank Signal Mean / **LoB (P95)** | Blank AUC Mean / **P95** |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Single Frame** | 0.6 | 25 | 200 | 0.649 | **100.0%** | $-5.09 \pm 0.56$ | 1.05 / **1.69 DN** | 25.0 / **58.0** |
| **Single Frame** | 1.0 | 9 | 200 | 0.649 | **100.0%** | $-5.21 \pm 0.68$ | 1.11 / **1.69 DN** | 26.8 / **58.0** |
| **Single Frame** | **1.5** | **4** | 200 | 0.649 | **100.0%** | **$-5.31 \pm 0.79$** | **1.14 / 1.72 DN** | **27.3 / 54.6** |
| **Single Frame** | 2.5 | 2 | 200 | 0.649 | **100.0%** | $-5.44 \pm 0.98$ | 1.18 / **1.76 DN** | 27.9 / **55.7** |
| **9-Frame Rolling** | 0.6 | 25 | 60 | 0.188 | **100.0%** | $-5.13 \pm 0.51$ | 0.34 / **0.50 DN** | 7.9 / **14.6** |
| **9-Frame Rolling** | 1.0 | 9 | 60 | 0.188 | **100.0%** | $-5.15 \pm 0.62$ | 0.37 / **0.53 DN** | 8.6 / **18.6** |
| **9-Frame Rolling** | **1.5** | **4** | 60 | 0.188 | **100.0%** | **$-5.20 \pm 0.73$** | **0.38 / 0.53 DN** | **9.0 / 18.6** |
| **9-Frame Rolling** | 2.5 | 2 | 60 | 0.188 | **100.0%** | $-5.84 \pm 1.63$ | 0.50 / **0.99 DN** | 11.7 / **26.2** |

**Key Negative Takeaways:**
- **Zero fallback needed:** 100.0% of blank trials (200/200 single-frame, 60/60 rolling-9) produced a genuine Warrick chord-window noise peak inside $[3.5, 11.0]\text{ mm}$.
- **Tight negative localization:** For $\sigma \le 1.5\text{ mm}$, blank peaks cluster naturally around $-5.1\text{ to }-5.3\text{ mm}$ with $\text{SD} \approx 0.51\text{–}0.79\text{ mm}$ (less than one line width!). Only at $\sigma = 2.5\text{ mm}$ ($k = 2$) does the broad tail start pulling on subtle strip-end curvature in 9-frame rolling mode ($\text{SD} = 1.63\text{ mm}$, doubling LoB from `0.53` to `0.99 DN`).
- **3.4× LoB reduction from 9-frame rolling:** Blank P95 drops from `1.72 DN` (AUC `54.6`) to `0.53 DN` (AUC `18.6`).

### 3.2 Study B — Positive Strips: True-Peak Identification Rate (`|peak_x_mm - true_x_mm| <= 0.60 mm`)

#### Single-Frame (`bgMAD = 0.649 DN`; `N = 40` trials/cell)

| True Pos (mm) | True Amp (DN) | Approx. SNR | $\sigma = 0.6$ | $\sigma = 1.0$ (legacy) | **$\sigma = 1.5$ (default)** | $\sigma = 2.5$ |
|---:|---:|---:|---:|---:|---:|---:|
| **-4.2** | 1.0 | 1.5 | 57.5% | 75.0% | **80.0%** | 77.5% |
| **-4.2** | 2.0 | 3.1 | 85.0% | 97.5% | **100.0%** | 100.0% |
| **-4.2** | 3.0+ | $\ge 4.6$ | 100.0% | 100.0% | **100.0%** | 100.0% |
| **-5.0** (mode) | 1.0 | 1.5 | 100.0% | 95.0% | **95.0%** | 90.0% |
| **-5.0** (mode) | 2.0+ | $\ge 3.1$ | 100.0% | 100.0% | **100.0%** | 100.0% |
| **-6.5** | 1.0 | 1.5 | 42.5% | 70.0% | **92.5%** | 95.0% |
| **-6.5** | 2.0 | 3.1 | 62.5% | 95.0% | **100.0%** | 100.0% |
| **-6.5** | 3.0+ | $\ge 4.6$ | 67.5% | 100.0% | **100.0%** | 100.0% |
| **-8.0** | 2.0 | 3.1 | 0.0% | 0.0% | **20.0%** | 62.5% |
| **-8.0** | 3.0 | 4.6 | 0.0% | 0.0% | **45.0%** | 90.0% |
| **-8.0** | 4.5 | 6.9 | 0.0% | 2.5% | **85.0%** | 100.0% |
| **-8.0** | 7.0 | 10.8 | 0.0% | 10.0% | **100.0%** | 100.0% |
| **-8.0** | 12.0 | 18.5 | 2.5% | 37.5% | **100.0%** | 100.0% |
| **-8.0** | 25.0 | 38.5 | 2.5% | 100.0% | **100.0%** | 100.0% |

#### 9-Frame Rolling (`bgMAD = 0.188 DN`; `N = 16` hand-jittered bursts/cell)

| True Pos (mm) | True Amp (DN) | Approx. SNR | $\sigma = 0.6$ | $\sigma = 1.0$ (legacy) | **$\sigma = 1.5$ (default)** | $\sigma = 2.5$ |
|---:|---:|---:|---:|---:|---:|---:|
| **-4.2** | 1.0 | 5.3 | 93.8% | 100.0% | **100.0%** | 100.0% |
| **-5.0** (mode) | 1.0 | 5.3 | 100.0% | 100.0% | **100.0%** | 100.0% |
| **-6.5** | 1.0 | 5.3 | 68.8% | 100.0% | **100.0%** | 100.0% |
| **-8.0** | 1.0 | 5.3 | 0.0% | 0.0% | **50.0%** | 93.8% |
| **-8.0** | 2.0 | 10.6 | 0.0% | 0.0% | **75.0%** | 100.0% |
| **-8.0** | 3.0 | 16.0 | 0.0% | 18.8% | **100.0%** | 100.0% |
| **-8.0** | 4.5 | 23.9 | 6.2% | 56.2% | **100.0%** | 100.0% |
| **-8.0** | 7.0 | 37.2 | 0.0% | 81.2% | **100.0%** | 100.0% |

---

## 4. Analytical Threshold & Engineering Recommendation

A true Test line of prominence $H_T$ at distance $d_T$ beats the loudest blank noise peak $H_{\text{noise}, \max}$ near the mode $d_{\text{mode}}$ whenever:
$$H_T > \frac{H_{\text{noise}, \max}}{W_{\text{Beta}}(d_T) \cdot M_{\text{chroma}}(x_T)}.$$
- **Adopted production default:** **`test_search_sigma_mm = 1.5 mm` ($k = 4$)** across `fia::LfaConfig` and `Chrome-Ext-LFACapture` (while `1.0 mm` remains available for tightly locked known-cassette presets).
  - Moving from `1.0 → 1.5 mm` incurs **zero LoB penalty** in 9-frame rolling (`0.53 → 0.53 DN`) and only `+0.11 mm` blank location SD (`0.62 → 0.73 mm`), while recovering **100% detection at `-8.0 mm`** down to `3.0 DN` (rolling-9, sub-Score-1) / `7.0 DN` (single-frame, ~Score 1) instead of missing Visual Score 2 (`12 DN`) lines.
  - Candidate discovery retains local chord prominence ($H_i = y_{\text{peak}} - y_{\text{chord}}$ with `subtract_chord = true`) as a fast, drift- and pedestal-invariant proxy for a second baseline, while final peak height and AUC on the winning candidate are always quantified with `subtract_chord = false` against the Step-2 localized ALS baseline.
  - Pushing to `2.5 mm` ($k = 2$) goes too far: it doubles 9-frame rolling LoB (`0.53 → 0.99 DN`) and inflates blank location SD to `1.63 mm`.
- **Reproducibility:** Raw trial datasets are saved in [`data/peak_scoring_negatives.csv`](data/peak_scoring_negatives.csv) (1,040 rows) and [`data/peak_scoring_positives.csv`](data/peak_scoring_positives.csv) (5,760 rows); plots are regenerated via `Rscript research/lfa_colorimetry/code/plot_peak_scoring.R`.
