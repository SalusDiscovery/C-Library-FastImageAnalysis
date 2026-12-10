#!/usr/bin/env Rscript
# Generates publication-grade quantitative physics & color-science figures
# centered on DCN / Asahi Kasei NanoAct(TM) Red (340 nm CNB) alongside AuNP,
# Blue Latex, and Carbon NP from data/*.csv produced by simulate_lfa_optics.py:
#   - fig02_spectral_overlap_metamerism.png
#   - fig03_km_vs_beerlambert_vs_srgb.png
#   - fig07_cross_context_benchmark.png

suppressPackageStartupMessages({
  library(ggplot2)
})

args <- commandArgs(trailingOnly = FALSE)
file_arg <- grep("^--file=", args, value = TRUE)
script_dir <- if (length(file_arg) > 0) dirname(normalizePath(sub("^--file=", "", file_arg))) else getwd()
base_dir <- normalizePath(file.path(script_dir, ".."))
data_dir <- file.path(base_dir, "data")
fig_dir  <- file.path(base_dir, "figures")
dir.create(fig_dir, showWarnings = FALSE, recursive = TRUE)

spectra  <- read.csv(file.path(data_dir, "spectra.csv"))
dose     <- read.csv(file.path(data_dir, "dose_response.csv"))
bench    <- read.csv(file.path(data_dir, "benchmark_rows.csv"))
bsum     <- read.csv(file.path(data_dir, "benchmark_summary.csv"))
blur     <- read.csv(file.path(data_dir, "blur_jensen.csv"))

theme_sci <- function(base_size = 10.5) {
  theme_minimal(base_size = base_size) +
    theme(
      plot.title = element_text(face = "bold", color = "#0f172a", size = base_size + 1.5),
      plot.subtitle = element_text(color = "#475569", size = base_size - 1),
      axis.title = element_text(face = "bold", color = "#1e293b"),
      axis.text = element_text(color = "#334155"),
      panel.grid.minor = element_blank(),
      panel.grid.major = element_line(color = "#e2e8f0", linewidth = 0.4),
      legend.position = "top",
      legend.title = element_blank(),
      legend.key.height = unit(0.45, "cm"),
      legend.spacing.y = unit(0.08, "cm"),
      plot.margin = margin(10, 14, 10, 12),
      plot.background = element_rect(fill = "white", color = NA),
      panel.background = element_rect(fill = "white", color = NA)
    )
}

# ============================================================================
# FIGURE 2: Spectral Overlap, NanoAct Red vs AuNP vs Ink, & Metamerism
# ============================================================================
png(file.path(fig_dir, "fig02_spectral_overlap_metamerism.png"), width = 1480, height = 1280, res = 150)
grid::grid.newpage()
grid::pushViewport(grid::viewport(layout = grid::grid.layout(3, 1, heights = c(1.05, 1.05, 1.00))))

ill_df <- rbind(
  data.frame(lambda = spectra$lambda_nm, val = spectra$E_D65 * 100, src = "Daylight D65 (6500K)"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$E_Cloudy * 100, src = "Cloudy Sky (7800K)"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$E_Incandescent * 100, src = "Incandescent (2856K)"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$E_Fluorescent * 100, src = "Office Fluorescent (Hg spikes)"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$E_PhoneLED * 100, src = "Smartphone White LED")
)
p2a <- ggplot(ill_df, aes(x = lambda, y = val, color = src)) +
  annotate("rect", xmin = 505, xmax = 575, ymin = 0, ymax = 2.25, fill = "#fee2e2", alpha = 0.48) +
  annotate("text", x = 528, y = 2.00, label = "NanoAct Red\nPeak (~545 nm)", color = "#b91c1c", fontface = "bold", size = 3.0) +
  annotate("text", x = 566, y = 1.66, label = "546 nm Hg spike", color = "#059669", fontface = "bold", size = 3.0, hjust = 0) +
  annotate("text", x = 480, y = 0.08, label = "480 nm LED dip", color = "#7c3aed", fontface = "bold", size = 2.8) +
  geom_line(linewidth = 0.95) +
  scale_color_manual(values = c(
    "Daylight D65 (6500K)" = "#2563eb",
    "Cloudy Sky (7800K)" = "#0ea5e9",
    "Incandescent (2856K)" = "#ea580c",
    "Office Fluorescent (Hg spikes)" = "#059669",
    "Smartphone White LED" = "#7c3aed"
  )) +
  guides(color = guide_legend(nrow = 2)) +
  coord_cartesian(ylim = c(0, 2.25)) +
  labs(
    title = "A. Real-World Illuminant Spectral Power Distributions E(λ)",
    subtitle = "Fluorescent 546 nm Hg spike sits directly inside the NanoAct Red absorption peak (~545 nm); incandescent slopes steeply red",
    x = NULL, y = "Relative Power (×100)"
  ) +
  theme_sci(10.5)

ref_df <- rbind(
  data.frame(lambda = spectra$lambda_nm, val = spectra$R_Blank, src = "Blank Dry Nitrocellulose"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$R_NanoActRed, src = "NanoAct Red (340 nm CNB, c=0.65)"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$R_RedInk, src = "Printed Matte Red Ink (Close Match!)"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$R_AuNP, src = "40 nm Colloidal Gold (AuNP)"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$R_BlueLatex, src = "Blue Latex Beads"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$R_Carbon, src = "Carbon NP (Flat)")
)
p2b <- ggplot(ref_df, aes(x = lambda, y = val, color = src, linetype = src)) +
  geom_line(linewidth = 1.05) +
  scale_color_manual(values = c(
    "Blank Dry Nitrocellulose" = "#64748b",
    "NanoAct Red (340 nm CNB, c=0.65)" = "#dc2626",
    "Printed Matte Red Ink (Close Match!)" = "#f97316",
    "40 nm Colloidal Gold (AuNP)" = "#db2777",
    "Blue Latex Beads" = "#2563eb",
    "Carbon NP (Flat)" = "#0f172a"
  )) +
  scale_linetype_manual(values = c(
    "Blank Dry Nitrocellulose" = "dashed",
    "NanoAct Red (340 nm CNB, c=0.65)" = "solid",
    "Printed Matte Red Ink (Close Match!)" = "dotdash",
    "40 nm Colloidal Gold (AuNP)" = "longdash",
    "Blue Latex Beads" = "solid",
    "Carbon NP (Flat)" = "solid"
  )) +
  guides(color = guide_legend(nrow = 2), linetype = guide_legend(nrow = 2)) +
  coord_cartesian(ylim = c(0, 1.02)) +
  labs(
    title = "B. Conjugate Reflectance R(λ): NanoAct Red CNB vs. AuNP, Latex, Carbon & Matte Red Ink",
    subtitle = "NanoAct Red absorbs strongly in BOTH Green & Blue (crimson hue), matching matte printed red ink much better than plasmonic gold",
    x = NULL, y = "Diffuse Reflectance R(λ)"
  ) +
  theme_sci(10.5)

ssf_df <- rbind(
  data.frame(lambda = spectra$lambda_nm, val = spectra$SSF_R, ch = "Bayer Red S_R(λ)"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$SSF_G, ch = "Bayer Green S_G(λ)"),
  data.frame(lambda = spectra$lambda_nm, val = spectra$SSF_B, ch = "Bayer Blue S_B(λ)")
)
p2c <- ggplot(ssf_df, aes(x = lambda, y = val, color = ch, fill = ch)) +
  geom_area(alpha = 0.16, position = "identity") +
  geom_line(linewidth = 1.0) +
  annotate("label", x = 716, y = 0.94, hjust = 1, vjust = 1, size = 2.95, fontface = "bold",
           color = "#0f172a", fill = "#f8fafc",
           label = "Pure Linear Sensor Illuminant CV (Zero ISP):\n• NanoAct Red (G ch): 3.5% CV (better than AuNP!)\n• AuNP 40 nm (G ch): 4.9% CV\n• Blue Latex (R ch): 6.1% CV\n• Carbon NP (Flat): 0.3% CV") +
  scale_color_manual(values = c("Bayer Red S_R(λ)" = "#dc2626", "Bayer Green S_G(λ)" = "#16a34a", "Bayer Blue S_B(λ)" = "#2563eb")) +
  scale_fill_manual(values = c("Bayer Red S_R(λ)" = "#dc2626", "Bayer Green S_G(λ)" = "#16a34a", "Bayer Blue S_B(λ)" = "#2563eb")) +
  coord_cartesian(ylim = c(0, 1.15)) +
  labs(
    title = "C. Broad Camera Bayer Sensitivities S_c(λ) & Pure-RAW Illuminant Metamerism",
    subtitle = "NanoAct Red's broader organic absorption across G + B yields lower intrinsic illuminant CV (3.5%) AND enables G→B HDR readout",
    x = "Wavelength λ (nm)", y = "Relative Sensitivity"
  ) +
  theme_sci(10.5)

print(p2a, vp = grid::viewport(layout.pos.row = 1, layout.pos.col = 1))
print(p2b, vp = grid::viewport(layout.pos.row = 2, layout.pos.col = 1))
print(p2c, vp = grid::viewport(layout.pos.row = 3, layout.pos.col = 1))
dev.off()

# ============================================================================
# FIGURE 3: NanoAct Red Linearity (0..5.0), Wet/Dry/Glare, & Jensen's Blur Bias
# ============================================================================
png(file.path(fig_dir, "fig03_km_vs_beerlambert_vs_srgb.png"), width = 1720, height = 740, res = 150)
grid::grid.newpage()
grid::pushViewport(grid::viewport(layout = grid::grid.layout(1, 3)))

norm_end <- function(v) v / max(v)
dr_df <- rbind(
  data.frame(c = dose$conc, y = norm_end(dose$km_true_546), m = "Monochromatic 546 nm K/S (with 340 nm Mie S)"),
  data.frame(c = dose$conc, y = norm_end(dose$km_hdr_dry), m = "Dual-Channel G→B HDR Saunderson+KM"),
  data.frame(c = dose$conc, y = norm_end(dose$od_g_dry), m = "Optical Density (-log10 R/R0)"),
  data.frame(c = dose$conc, y = norm_end(dose$lin_drop_dry), m = "Linear Reflectance Drop (1 - R/R0)"),
  data.frame(c = dose$conc, y = norm_end(dose$fia_srgb_drop_dry), m = "Current fia sRGB Drop (1 - G/G0)")
)
p3a <- ggplot(dr_df, aes(x = c, y = y, color = m, linetype = m)) +
  geom_line(linewidth = 1.05) +
  geom_point(size = 1.6) +
  scale_color_manual(values = c(
    "Monochromatic 546 nm K/S (with 340 nm Mie S)" = "#0f172a",
    "Dual-Channel G→B HDR Saunderson+KM" = "#059669",
    "Optical Density (-log10 R/R0)" = "#2563eb",
    "Linear Reflectance Drop (1 - R/R0)" = "#f59e0b",
    "Current fia sRGB Drop (1 - G/G0)" = "#dc2626"
  )) +
  scale_linetype_manual(values = c(
    "Monochromatic 546 nm K/S (with 340 nm Mie S)" = "dashed",
    "Dual-Channel G→B HDR Saunderson+KM" = "solid",
    "Optical Density (-log10 R/R0)" = "solid",
    "Linear Reflectance Drop (1 - R/R0)" = "solid",
    "Current fia sRGB Drop (1 - G/G0)" = "solid"
  )) +
  guides(color = guide_legend(ncol = 1), linetype = guide_legend(ncol = 1)) +
  labs(
    title = "A. NanoAct Red High-OD Linearity",
    subtitle = "sRGB saturates above c≈0.8; HDR KM stays linear",
    x = "True NanoAct Red Density c (dry K/S units)",
    y = "Normalized Signal (0 to 1)"
  ) +
  theme_sci(9.8)

env_df <- rbind(
  data.frame(c = dose$conc, y = dose$km_g_dry, cond = "Dry Strip (Clean, S_NC = 1.00)"),
  data.frame(c = dose$conc, y = dose$km_g_wet, cond = "Wet Strip (Water in pores, S_NC = 0.38!)"),
  data.frame(c = dose$conc, y = dose$km_g_glare10_uncorr, cond = "Dry Strip + 10% Uncorrected Glare")
)
p3b <- ggplot(env_df, aes(x = c, y = y, color = cond)) +
  geom_line(linewidth = 1.15) +
  geom_point(size = 1.8) +
  scale_color_manual(values = c(
    "Dry Strip (Clean, S_NC = 1.00)" = "#059669",
    "Wet Strip (Water in pores, S_NC = 0.38!)" = "#2563eb",
    "Dry Strip + 10% Uncorrected Glare" = "#dc2626"
  )) +
  guides(color = guide_legend(ncol = 1)) +
  labs(
    title = "B. Wetness & Veiling Glare (NanoAct)",
    subtitle = "Wetting boosts K/S ~2.6×; glare crushes ceiling",
    x = "True NanoAct Red Density c (dry K/S units)",
    y = "Apparent Green Δ(K/S)"
  ) +
  theme_sci(9.8)

bl_df <- rbind(
  data.frame(sb = blur$psf_sigma_mm, rel = blur$auc_lin_rel * 100, m = "Linear Reflectance AUC (Exact 100%!)"),
  data.frame(sb = blur$psf_sigma_mm, rel = blur$peak_lin_rel * 100, m = "Linear Reflectance Peak"),
  data.frame(sb = blur$psf_sigma_mm, rel = blur$auc_od_rel * 100, m = "Optical Density (-log R) AUC"),
  data.frame(sb = blur$psf_sigma_mm, rel = blur$auc_km_rel * 100, m = "Kubelka-Munk Δ(K/S) AUC (Jensen Bias!)"),
  data.frame(sb = blur$psf_sigma_mm, rel = blur$peak_km_rel * 100, m = "Kubelka-Munk Δ(K/S) Peak")
)
p3c <- ggplot(bl_df, aes(x = sb, y = rel, color = m, linetype = m)) +
  geom_vline(xintercept = 0.25, linetype = "dotted", color = "#475569", linewidth = 0.85) +
  annotate("text", x = 0.27, y = 26, hjust = 0, size = 3.0, color = "#334155", fontface = "bold",
           label = "Recommended\nMTF gate\n(σ_PSF ≤ 0.25 mm)") +
  geom_line(linewidth = 1.1) +
  geom_point(size = 1.8) +
  scale_color_manual(values = c(
    "Linear Reflectance AUC (Exact 100%!)" = "#059669",
    "Linear Reflectance Peak" = "#10b981",
    "Optical Density (-log R) AUC" = "#2563eb",
    "Kubelka-Munk Δ(K/S) AUC (Jensen Bias!)" = "#dc2626",
    "Kubelka-Munk Δ(K/S) Peak" = "#991b1b"
  )) +
  scale_linetype_manual(values = c(
    "Linear Reflectance AUC (Exact 100%!)" = "solid",
    "Linear Reflectance Peak" = "dashed",
    "Optical Density (-log R) AUC" = "solid",
    "Kubelka-Munk Δ(K/S) AUC (Jensen Bias!)" = "solid",
    "Kubelka-Munk Δ(K/S) Peak" = "dashed"
  )) +
  guides(color = guide_legend(ncol = 1), linetype = guide_legend(ncol = 1)) +
  coord_cartesian(ylim = c(0, 108)) +
  labs(
    title = "C. Jensen's Inequality (Dark NanoAct)",
    subtitle = "Line σ=0.40 mm, c=2.4: blur crushes nonlinear KM",
    x = "Optical PSF Blur σ_PSF (mm)",
    y = "Recovered Signal (% of Sharp Truth)"
  ) +
  theme_sci(9.8)

print(p3a, vp = grid::viewport(layout.pos.row = 1, layout.pos.col = 1))
print(p3b, vp = grid::viewport(layout.pos.row = 1, layout.pos.col = 2))
print(p3c, vp = grid::viewport(layout.pos.row = 1, layout.pos.col = 3))
dev.off()

# ============================================================================
# FIGURE 7: NanoAct Red 45-Context Cross-Camera & Lighting Benchmark
# ============================================================================
png(file.path(fig_dir, "fig07_cross_context_benchmark.png"), width = 1800, height = 780, res = 150)
grid::grid.newpage()
grid::pushViewport(grid::viewport(layout = grid::grid.layout(1, 2, widths = c(1.08, 1.02))))

method_labels <- c(
  "M1_fia_srgb"            = "M1\nCurrent fia\nsRGB",
  "M2_nominal_od"          = "M2\nNominal γ\n+ OD",
  "M3_wedge_km"            = "M3\nGray Wedge\n+ KM",
  "M4_wedge_ccm3_km"       = "M4\nWedge +\n3×3 CCM",
  "M5_wedge_rootpoly_km"   = "M5\nWedge +\nRoot-Poly",
  "M5b_rootpoly_dual_hdr"  = "M5b\nRoot-Poly +\nG→B HDR",
  "M6_matched_witness_hdr" = "M6\nM5b +\nWitness"
)
bsum_plot <- bsum[bsum$conc_label %in% c("Weak_0.12", "Moderate_0.65", "Strong_1.60"), ]
bsum_plot$method_f <- factor(bsum_plot$method, levels = names(method_labels), labels = unname(method_labels))
bsum_plot$conc_f <- factor(bsum_plot$conc_label,
                           levels = c("Weak_0.12", "Moderate_0.65", "Strong_1.60"),
                           labels = c("Weak (c=0.12)", "Moderate (c=0.65)", "Strong (c=1.60)"))
# Cap display bar height cleanly at 125% for visual clarity while showing exact label
bsum_plot$rmse_disp <- pmin(bsum_plot$rmse_pct, 128)
bsum_plot$lbl <- ifelse(bsum_plot$rmse_pct > 130, sprintf("%.0f%%*", bsum_plot$rmse_pct), sprintf("%.1f%%", bsum_plot$rmse_pct))

p7a <- ggplot(bsum_plot, aes(x = method_f, y = rmse_disp, fill = conc_f)) +
  geom_col(position = position_dodge(width = 0.80), width = 0.74) +
  geom_text(aes(label = lbl),
            position = position_dodge(width = 0.80), vjust = -0.35, size = 2.55, fontface = "bold") +
  scale_fill_manual(values = c(
    "Weak (c=0.12)" = "#fca5a5",
    "Moderate (c=0.65)" = "#dc2626",
    "Strong (c=1.60)" = "#7f1d1d"
  )) +
  coord_cartesian(ylim = c(0, 142)) +
  labs(
    title = "A. NanoAct Red (340 nm) Concentration RMSE% Across 45 Contexts",
    subtitle = "5 Illuminants × 3 Phones × 3 Exposure/Glare (*M1/M2 Strong saturated at 232% RMSE)",
    x = NULL, y = "Recovered Concentration RMSE (%)"
  ) +
  theme_sci(9.8) +
  theme(axis.text.x = element_text(size = 8.2, face = "bold"))

# Panel B: Per-context convergence on Strong NanoAct Red (True c = 1.60) showing G->B HDR rescue!
bstr <- bench[bench$conc_label == "Strong_1.60", ]
long_str <- do.call(rbind, lapply(names(method_labels), function(m) {
  data.frame(
    method_f = factor(method_labels[[m]], levels = unname(method_labels)),
    chat = pmin(bstr[[paste0(m, "_chat")]], 4.8),
    camera = bstr$camera,
    condition = bstr$condition
  )
}))

p7b <- ggplot(long_str, aes(x = method_f, y = chat, color = camera, shape = condition)) +
  geom_hline(yintercept = 1.60, linetype = "dashed", color = "#059669", linewidth = 0.95) +
  geom_jitter(width = 0.20, height = 0, size = 2.2, alpha = 0.84) +
  annotate("label", x = 7.35, y = 2.02, label = "True c = 1.60", color = "#047857",
           fill = "#ecfdf5", fontface = "bold", size = 3.0, hjust = 1) +
  scale_color_manual(values = c(
    "Phone_A_Neutral" = "#2563eb",
    "Phone_B_Punchy" = "#dc2626",
    "Phone_C_CoolFlat" = "#059669"
  )) +
  guides(color = guide_legend(nrow = 1, order = 1), shape = guide_legend(nrow = 1, order = 2)) +
  coord_cartesian(ylim = c(0.60, 4.95)) +
  labs(
    title = "B. Per-Context Convergence on Strong NanoAct Red (True c = 1.60)",
    subtitle = "G→B Dual-HDR (M5b) cuts Strong-line CV from 6.4% → 4.3% (4.0% RMSE with M6)",
    x = NULL, y = "Recovered Concentration c_hat (capped 4.8)"
  ) +
  theme_sci(9.8) +
  theme(
    legend.box = "vertical",
    axis.text.x = element_text(size = 8.2, face = "bold")
  )

print(p7a, vp = grid::viewport(layout.pos.row = 1, layout.pos.col = 1))
print(p7b, vp = grid::viewport(layout.pos.row = 1, layout.pos.col = 2))
dev.off()

cat("Successfully regenerated NanoAct Red PNG plots in", fig_dir, "\n")
