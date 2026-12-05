#!/usr/bin/env Rscript
# generate_figures.R
# Reproducibly generates publication-quality ggplot2 + patchwork figures for
# docs/METHODS_AND_ARCHITECTURE.md / .pdf directly from live benchmark JSON outputs.

suppressPackageStartupMessages({
  library(ggplot2)
  library(data.table)
  library(patchwork)
  library(scales)
  library(jsonlite)
})

dir.create("docs/figures", recursive = TRUE, showWarnings = FALSE)

# Copy the original Warrick method schematic figure into docs/figures/
if (file.exists("ReferenceScripts/LUMC Paper Figure.png")) {
  file.copy("ReferenceScripts/LUMC Paper Figure.png",
            "docs/figures/fig3b_warrick_chord_schematic.png",
            overwrite = TRUE)
}

guided_json <- fromJSON("test_data/reports/lfa_guided_100_results.json", simplifyVector = FALSE)
burst_json  <- fromJSON("test_data/reports/lfa_burst_experiment.json", simplifyVector = FALSE)

load_guided_siemens_csv <- function() {
  rec <- NULL
  for (r in guided_json$records) {
    if (identical(r$master_id, "08_siemens_clinitest") && identical(r$variant_id, "v0_tight")) {
      rec <- r
      break
    }
  }
  v <- rec$guided$packet$vectors
  data.table(
    x_mm    = as.numeric(unlist(v$x_mm)),
    raw     = as.numeric(unlist(v$raw)),
    bg      = as.numeric(unlist(v$bg)),
    sig_rel = as.numeric(unlist(v$sig_rel)),
    smooth  = as.numeric(unlist(v$smooth))
  )
}

load_burst_tables <- function() {
  s1 <- rbindlist(lapply(burst_json$study1$aggByN, function(r) {
    data.table(N = as.numeric(r$N), SepMAD = as.numeric(r$sepMeanMad),
               ProfMeanMAD = as.numeric(r$profMeanMad), ProfMedMAD = as.numeric(r$profMedMad))
  }))
  s2 <- rbindlist(lapply(burst_json$study2$penaltyAblation, function(r) {
    data.table(label = as.character(r$penalty), val = as.numeric(r$val),
               meanFaintRmse = as.numeric(r$profMean$faintRmse),
               meanDPrime = as.numeric(r$profMean$dPrime),
               meanModRmse = as.numeric(r$profMean$modRmse),
               medFaintRmse = as.numeric(r$profMed$faintRmse),
               medModRmse = as.numeric(r$profMed$modRmse))
  }))
  s3 <- rbindlist(lapply(burst_json$study3, function(r) {
    data.table(N = as.numeric(r$N), SepMean = as.numeric(r$sepMean$rmseTa),
               SepMed = as.numeric(r$sepMed$rmseTa),
               ProfMean = as.numeric(r$profMean$rmseTa),
               ProfMed = as.numeric(r$profMed$rmseTa))
  }))
  list(s1 = s1, s2 = s2, s3 = s3)
}

load_guided_summary_tables <- function() {
  s <- guided_json$summaries
  slices <- data.table(
    Slice = c("All 100 Real Frames", "Bare / Open Strips", "Plastic Cassettes",
              "Landscape Guide", "Tier: Tight (±1°)", "Hard T_A ≥ C"),
    Guided = c(s$overall$guided$gtHitPct, s$byType$bare_strip$guided$gtHitPct,
               s$byType$cassette$guided$gtHitPct, s$byOrient$landscape$guided$gtHitPct,
               s$byTier$tight$guided$gtHitPct, s$byAssay$t_darker_than_c$guided$gtHitPct),
    Unguided = c(s$overall$unguided$gtHitPct, s$byType$bare_strip$unguided$gtHitPct,
                 s$byType$cassette$unguided$gtHitPct, s$byOrient$landscape$unguided$gtHitPct,
                 s$byTier$tight$unguided$gtHitPct, s$byAssay$t_darker_than_c$unguided$gtHitPct)
  )
  assay_by_master <- list()
  for (r in guided_json$records) assay_by_master[[r$master_id]] <- r$assay_status
  masters <- rbindlist(lapply(guided_json$rollingReport, function(r) {
    if (is.null(r$varRoll$cAls) || is.na(r$varRoll$cAls)) return(NULL)
    data.table(
      Master = as.character(r$master_id),
      Assay = as.character(assay_by_master[[r$master_id]]),
      C = as.numeric(r$varRoll$cAls),
      TA_ALS = as.numeric(r$varRoll$taAls),
      TA_Warrick = as.numeric(r$varRoll$taWauc)
    )
  }))
  list(slices = slices, masters = masters)
}

theme_pub <- theme_minimal(base_size = 10.5) +
  theme(
    plot.title = element_text(face = "bold", size = 11, color = "#0f172a"),
    plot.subtitle = element_text(size = 9, color = "#475569"),
    axis.title = element_text(size = 9.5, face = "bold", color = "#1e293b"),
    axis.text = element_text(size = 8.5, color = "#334155"),
    panel.grid.minor = element_blank(),
    panel.grid.major = element_line(color = "#e2e8f0", linewidth = 0.4),
    legend.position = "bottom",
    legend.title = element_blank(),
    legend.text = element_text(size = 8.5),
    plot.background = element_rect(fill = "white", color = NA),
    panel.background = element_rect(fill = "#f8fafc", color = "#cbd5e1", linewidth = 0.5)
  )

# ============================================================================
# FIGURE 3: Two-Step ALS + Gaussian Test Prior + Warrick Shoulders (Real Data!)
# ============================================================================
dt_s <- load_guided_siemens_csv()

p3a <- ggplot(dt_s, aes(x = x_mm)) +
  geom_line(aes(y = raw, color = "Raw Inverted (Green Ch.)"), linewidth = 0.7) +
  geom_line(aes(y = bg, color = "Step-1 Global ALS Baseline"), linewidth = 0.8, linetype = "dashed") +
  geom_vline(xintercept = 0, color = "#dc2626", linetype = "dotted", linewidth = 0.6) +
  geom_vline(xintercept = -7.60, color = "#7c3aed", linetype = "dotted", linewidth = 0.6) +
  scale_color_manual(values = c("Raw Inverted (Green Ch.)" = "#334155", "Step-1 Global ALS Baseline" = "#d97706")) +
  labs(title = "A. Step-1 Global ALS Baseline (Real Photo: 08_siemens_clinitest)",
       x = NULL, y = "Inverted Intensity (0–255)") +
  theme_pub

# Shaded Warrick shoulder bands for C and T_A
dt_ta_band <- dt_s[x_mm >= -9.17 & x_mm <= -6.26]
dt_c_band  <- dt_s[x_mm >= -1.15 & x_mm <= 1.15]

# Gaussian positional prior curve centered at guess = -5.5 mm, sigma = 3.15 mm
dt_s[, gauss_prior := 225 * exp(-0.5 * ((x_mm - (-5.5)) / 3.15)^2)]
dt_s[x_mm > -1.8, gauss_prior := NA_real_]

p3b <- ggplot(dt_s, aes(x = x_mm)) +
  geom_area(data = dt_ta_band, aes(y = pmax(0, smooth)), fill = "#a855f7", alpha = 0.28) +
  geom_area(data = dt_c_band, aes(y = pmax(0, smooth)), fill = "#ef4444", alpha = 0.25) +
  geom_line(aes(y = gauss_prior, color = "Gaussian Test Prior (μ=-5.5, σ=3.15 mm)"), linewidth = 0.8, linetype = "dotdash", na.rm = TRUE) +
  geom_line(aes(y = sig_rel, color = "Baseline-Subtracted (sig_rel)"), linewidth = 0.55, alpha = 0.65) +
  geom_line(aes(y = smooth, color = "Local Peak Avg (w = stripeWidth/4)"), linewidth = 0.95) +
  geom_point(data = dt_ta_band[c(1, .N)], aes(y = smooth), shape = 21, size = 2.6, fill = "white", color = "#7c3aed", stroke = 1.2) +
  geom_point(data = dt_c_band[c(1, .N)], aes(y = smooth), shape = 21, size = 2.6, fill = "white", color = "#dc2626", stroke = 1.2) +
  annotate("text", x = -7.60, y = 258, label = "T_A = 221.5\n(Warrick shoulders [-9.2, -6.3])", size = 2.8, fontface = "bold", color = "#6d28d9") +
  annotate("text", x = 0.2, y = 212, label = "C = 173.4\n(Anchor = 0)", size = 2.8, fontface = "bold", color = "#b91c1c") +
  annotate("text", x = -5.5, y = 28, label = "Guess\n(-5.5 mm)", size = 2.5, color = "#0369a1") +
  scale_color_manual(values = c(
    "Gaussian Test Prior (μ=-5.5, σ=3.15 mm)" = "#0284c7",
    "Baseline-Subtracted (sig_rel)" = "#38bdf8",
    "Local Peak Avg (w = stripeWidth/4)" = "#7c3aed"
  )) +
  coord_cartesian(ylim = c(-8, 280)) +
  labs(title = "B. Gaussian Test-Line Localization & Warrick Peak Shoulders (Step-2 Local ALS = y=0)",
       x = "Estimated Position Relative to Control Anchor (mm)", y = "Relative Signal (0–255)") +
  theme_pub

fig3 <- p3a / p3b + plot_layout(heights = c(1, 1.35))
ggsave("docs/figures/fig3_two_step_als_and_warrick.png", fig3, width = 9.2, height = 6.2, dpi = 240)

# ============================================================================
# FIGURE 4: Multi-Frame Rolling Noise, Scale-Penalty U-Curve & Outlier Rejection
# ============================================================================
bt <- load_burst_tables()

s1_long <- melt(bt$s1, id.vars = "N",
                measure.vars = c("SepMAD", "ProfMeanMAD", "ProfMedMAD"),
                variable.name = "Method", value.name = "MAD")
s1_long[, Method := fcase(
  Method == "SepMAD", "Separate-Frame Quant.",
  Method == "ProfMeanMAD", "Registered ProfileMean",
  Method == "ProfMedMAD", "Registered ProfileMedian"
)]

p4a <- ggplot(s1_long, aes(x = N, y = MAD, color = Method, linetype = Method)) +
  geom_line(linewidth = 0.95) +
  geom_point(size = 2.3) +
  scale_x_continuous(breaks = c(1, 3, 5, 9, 15)) +
  scale_color_manual(values = c(
    "Separate-Frame Quant." = "#64748b",
    "Registered ProfileMean" = "#0284c7",
    "Registered ProfileMedian" = "#d97706"
  )) +
  labs(title = "A. Real-World Jitter Noise vs. N",
       subtitle = "5 real masters (σ=7 + ±2.5% zoom)",
       x = "Rolling / Burst Frames (N)", y = "Background Noise (MAD)") +
  guides(color = guide_legend(nrow = 2), linetype = guide_legend(nrow = 2)) +
  theme_pub

s2 <- copy(bt$s2)
s2[, x_lbl := factor(c("0", "2", "8\n(Opt.)", "25", "∞\n(s=1)"),
                     levels = c("0", "2", "8\n(Opt.)", "25", "∞\n(s=1)"))]

p4b <- ggplot(s2, aes(x = x_lbl, group = 1)) +
  geom_line(aes(y = meanFaintRmse, color = "Faint LoD RMSE"), linewidth = 1.0) +
  geom_point(aes(y = meanFaintRmse, color = "Faint LoD RMSE"), size = 2.6) +
  geom_line(aes(y = meanModRmse / 5.0, color = "Mod. Pos. RMSE (÷5)"), linewidth = 0.9, linetype = "dashed") +
  geom_point(aes(y = meanModRmse / 5.0, color = "Mod. Pos. RMSE (÷5)"), size = 2.2) +
  annotate("text", x = 3, y = 0.275, label = "λ=8.0\nd'=15.2", size = 2.7, fontface = "bold", color = "#15803d") +
  scale_color_manual(values = c("Faint LoD RMSE" = "#16a34a", "Mod. Pos. RMSE (÷5)" = "#7c3aed")) +
  labs(title = "B. Scale-Penalty Regularization",
       subtitle = "±5% Z-breathing (N=9, σ=11)",
       x = "burst_scale_penalty (λ_s)", y = "RMSE (Signal Units)") +
  guides(color = guide_legend(nrow = 2)) +
  theme_pub

s3_long <- melt(bt$s3, id.vars = "N",
                measure.vars = c("SepMean", "ProfMean", "ProfMed"),
                variable.name = "Method", value.name = "RMSE")
s3_long[, Method := fcase(
  Method == "SepMean", "Separate Mean",
  Method == "ProfMean", "Profile Mean",
  Method == "ProfMed", "Median / ESD"
)]
s3_long[, Burst := paste0("N=", N, " (1/", N, " bad)")]

p4c <- ggplot(s3_long, aes(x = Burst, y = RMSE, fill = Method)) +
  geom_col(position = position_dodge(width = 0.75), width = 0.68) +
  geom_text(aes(label = sprintf("%.2f", RMSE)), position = position_dodge(width = 0.75), vjust = -0.35, size = 2.6, fontface = "bold") +
  scale_fill_manual(values = c("Separate Mean" = "#94a3b8", "Profile Mean" = "#ef4444", "Median / ESD" = "#16a34a")) +
  coord_cartesian(ylim = c(0, 3.6)) +
  labs(title = "C. Transient Glare/Smudge Rejection",
       subtitle = "10.6× lower error on N=5 burst",
       x = NULL, y = "T_A Quantification RMSE") +
  guides(fill = guide_legend(nrow = 2)) +
  theme_pub

fig4 <- (p4a | p4b | p4c) + plot_layout(widths = c(1.05, 1.0, 1.05))
ggsave("docs/figures/fig4_rolling_esd_and_scale_penalty.png", fig4, width = 11.2, height = 4.6, dpi = 240)

# ============================================================================
# FIGURE 5: 100-Frame Real-World Guided vs. Unguided + Positive/Negative Separation
# ============================================================================
gt_tabs <- load_guided_summary_tables()

sl_long <- melt(gt_tabs$slices, id.vars = "Slice",
                measure.vars = c("Guided", "Unguided"),
                variable.name = "Mode", value.name = "Pct")
sl_long[, Slice := factor(Slice, levels = rev(gt_tabs$slices$Slice))]

p5a <- ggplot(sl_long, aes(x = Slice, y = Pct, fill = Mode)) +
  geom_col(position = position_dodge(width = 0.72), width = 0.64) +
  geom_text(aes(label = sprintf("%.0f%%", Pct)), position = position_dodge(width = 0.72), hjust = -0.15, size = 2.7, fontface = "bold") +
  coord_flip(ylim = c(0, 110)) +
  scale_fill_manual(values = c("Guided" = "#0284c7", "Unguided" = "#94a3b8")) +
  labs(title = "A. 100-Frame Real-Photo GT C-Lock Accuracy",
       subtitle = "Guided Viewfinder (+32% overall, +67% on T_A ≥ C)",
       x = NULL, y = "Ground-Truth Control Lock (%)") +
  theme_pub

m_dt <- copy(gt_tabs$masters)
m_dt[, Group := ifelse(Assay == "negative", "Negative Strips", "Positive Strips")]
m_dt[, Short := sub("^[0-9]+_", "", Master)]
m_dt <- m_dt[order(TA_ALS)]
m_dt[, Short := factor(Short, levels = Short)]

p5b <- ggplot(m_dt, aes(x = Short, y = TA_ALS, fill = Group)) +
  geom_col(width = 0.68) +
  coord_flip() +
  scale_fill_manual(values = c("Negative Strips" = "#64748b", "Positive Strips" = "#7c3aed")) +
  labs(title = "B. Rolling T_A Signal Across Real Masters",
       subtitle = "Gaussian Test-line prior: clean pos/neg separation",
       x = NULL, y = "Quantified T_A Signal (ALS = Warrick)") +
  theme_pub

fig5 <- (p5a | p5b) + plot_layout(widths = c(1.05, 1.0))
ggsave("docs/figures/fig5_guided_100_benchmark.png", fig5, width = 10.8, height = 4.6, dpi = 240)

cat("[PASS] All ggplot2 figures generated cleanly in docs/figures/\n")
