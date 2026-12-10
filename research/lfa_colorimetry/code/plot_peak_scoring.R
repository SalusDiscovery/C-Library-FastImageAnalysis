#!/usr/bin/env Rscript
# ============================================================================
# Generate Fig 11: Unified Warrick + Beta Peak Scoring Monte Carlo Study
# Reads:
#   research/lfa_colorimetry/data/peak_scoring_negatives.csv
#   research/lfa_colorimetry/data/peak_scoring_positives.csv
# Writes:
#   research/lfa_colorimetry/figures/fig11_peak_scoring_monte_carlo.png (300 DPI)
# ============================================================================

suppressPackageStartupMessages({
  library(ggplot2)
  library(patchwork)
  library(scales)
})

neg <- read.csv("research/lfa_colorimetry/data/peak_scoring_negatives.csv", stringsAsFactors = FALSE)
pos <- read.csv("research/lfa_colorimetry/data/peak_scoring_positives.csv", stringsAsFactors = FALSE)

# Colorblind-safe Okabe-Ito-inspired palette for sigma values
sigma_levels <- c("0.6", "1.0", "1.5", "2.5")
sigma_labels <- c(
  "0.6" = "\u03c3 = 0.6 mm (k = 25, tight)",
  "1.0" = "\u03c3 = 1.0 mm (k = 9, legacy)",
  "1.5" = "\u03c3 = 1.5 mm (k = 4, default)",
  "2.5" = "\u03c3 = 2.5 mm (k = 2, broad)"
)
sigma_cols <- c(
  "0.6" = "#64748b",
  "1.0" = "#2563eb",
  "1.5" = "#059669",
  "2.5" = "#d97706"
)

neg$sigma_f <- factor(sprintf("%.1f", neg$sigma_mm), levels = sigma_levels)
pos$sigma_f <- factor(sprintf("%.1f", pos$sigma_mm), levels = sigma_levels)
neg$mode_lbl <- factor(ifelse(neg$mode == "single", "Single Frame (bgMAD = 0.65 DN)",
                              "9-Frame Rolling (bgMAD = 0.19 DN)"),
                       levels = c("Single Frame (bgMAD = 0.65 DN)", "9-Frame Rolling (bgMAD = 0.19 DN)"))

base_theme <- theme_minimal(base_size = 10.5) +
  theme(
    plot.title = element_text(face = "bold", size = 11.5, color = "#0f172a", margin = margin(b = 3)),
    plot.subtitle = element_text(size = 8.8, color = "#475569", margin = margin(b = 6)),
    axis.title = element_text(face = "bold", size = 9.5, color = "#1e293b"),
    axis.text = element_text(size = 8.5, color = "#334155"),
    panel.grid.minor = element_blank(),
    panel.grid.major = element_line(color = "#e2e8f0", linewidth = 0.4),
    legend.title = element_text(face = "bold", size = 8.8),
    legend.text = element_text(size = 8.2),
    strip.text = element_text(face = "bold", size = 8.8, color = "#0f172a"),
    strip.background = element_rect(fill = "#f1f5f9", color = "#cbd5e1", linewidth = 0.4),
    plot.background = element_rect(fill = "white", color = NA)
  )

# ============================================================================
# PANEL A: Explicit Beta Weight Curves W_Beta(d) vs Python/R 1/DistRank^p
# ============================================================================
eval_beta_w <- function(d_mm, sigma_mm, d_min = 3.5, d_mode = 5.0, mode_t = 0.2) {
  L_win <- (d_mode - d_min) / mode_t
  d_max <- d_min + L_win
  w <- numeric(length(d_mm))
  inside <- d_mm > d_min & d_mm < d_max
  t <- (d_mm[inside] - d_min) / L_win
  k <- max(2.0, min(40.0, mode_t * (1.0 - mode_t) * (L_win / sigma_mm)^2))
  w[inside] <- exp(k * (mode_t * log(t / mode_t) + (1.0 - mode_t) * log((1.0 - t) / (1.0 - mode_t))))
  w
}

d_grid <- seq(3.0, 11.4, by = 0.02)
beta_df <- do.call(rbind, lapply(c(0.6, 1.0, 1.5, 2.5), function(s) {
  data.frame(
    d_mm = d_grid,
    weight = eval_beta_w(d_grid, s),
    sigma_f = factor(sprintf("%.1f", s), levels = sigma_levels)
  )
}))

# Illustrative discrete candidate peaks every 1.0 mm away from 5.0 mm for Python 1/DistRank
cand_d <- c(4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0)
cand_rank <- rank(abs(cand_d - 5.0), ties.method = "average")
rank_df <- data.frame(
  d_mm = cand_d,
  w_p1 = 1.0 / cand_rank,
  w_p2 = 1.0 / (cand_rank^2)
)

pA <- ggplot(beta_df, aes(x = d_mm, y = weight, color = sigma_f)) +
  geom_vline(xintercept = c(3.5, 11.0), linetype = "dashed", color = "#94a3b8", linewidth = 0.45) +
  geom_vline(xintercept = 5.0, linetype = "dotted", color = "#0f172a", linewidth = 0.5) +
  geom_line(data = rank_df, aes(x = d_mm, y = w_p1), inherit.aes = FALSE,
            color = "#94a3b8", linetype = "longdash", linewidth = 0.65) +
  geom_point(data = rank_df, aes(x = d_mm, y = w_p1), inherit.aes = FALSE,
             color = "#64748b", shape = 1, size = 2.0, stroke = 0.8) +
  geom_line(linewidth = 1.1) +
  annotate("text", x = 3.56, y = 0.96, label = "d_min=3.5", hjust = 0, size = 2.6, color = "#64748b") +
  annotate("text", x = 5.08, y = 1.03, label = "mode=5.0 mm", hjust = 0, size = 2.7, fontface = "bold", color = "#0f172a") +
  annotate("text", x = 10.92, y = 0.14, label = "d_max=11.0", hjust = 1, size = 2.6, color = "#64748b") +
  annotate("text", x = 7.55, y = 0.09, label = "Legacy 1/DistRank (metric-blind)", hjust = 0, size = 2.5, color = "#64748b") +
  annotate("point", x = c(4.2, 5.0, 6.5, 8.0), y = rep(-0.03, 4), shape = 17, size = 2.2, color = "#dc2626") +
  annotate("text", x = 6.2, y = -0.085, label = "\u25b2 Simulated true Test positions (4.2, 5.0, 6.5, 8.0 mm)",
           size = 2.5, color = "#b91c1c") +
  scale_color_manual(values = sigma_cols, labels = sigma_labels, name = "Beta Prior Width") +
  scale_x_continuous(breaks = seq(3, 11, by = 1), limits = c(3.0, 11.4)) +
  scale_y_continuous(breaks = seq(0, 1, by = 0.25), limits = c(-0.11, 1.07)) +
  labs(
    title = "A. Skewed Beta Positional Weight W_Beta(d) vs. Legacy Rank Penalty",
    subtitle = "Zero outside [3.5, 11.0] mm; k = clamp(9 / \u03c3\u00b2, 2, 40) multiplies local Warrick prominence H_i",
    x = "Distance from Control Line |x \u2212 x_C| (mm)",
    y = "Positional Weight W(d)"
  ) +
  base_theme +
  theme(legend.position = c(0.76, 0.74),
        legend.background = element_rect(fill = alpha("white", 0.92), color = "#cbd5e1", linewidth = 0.35),
        legend.key.height = unit(0.40, "cm"))

# ============================================================================
# PANEL B: True-Negative Peak Location Distribution (Single vs 9-Frame Rolling)
# ============================================================================
neg_valid <- neg[neg$edges_valid == 1, ]
neg_stats <- do.call(rbind, lapply(split(neg_valid, list(neg_valid$mode_lbl, neg_valid$sigma_f)), function(df) {
  data.frame(
    mode_lbl = df$mode_lbl[1],
    sigma_f = df$sigma_f[1],
    mu = mean(df$peak_x_mm),
    sd_x = sd(df$peak_x_mm),
    lbl = sprintf("\u03c3=%.1f: %.2f \u00b1 %.2f mm", df$sigma_mm[1], mean(df$peak_x_mm), sd(df$peak_x_mm))
  )
}))
y_map <- c("0.6" = 0.72, "1.0" = 0.59, "1.5" = 0.46, "2.5" = 0.33)
neg_stats$y_pos <- as.numeric(y_map[as.character(neg_stats$sigma_f)])

pB <- ggplot(neg_valid, aes(x = peak_x_mm, color = sigma_f, fill = sigma_f)) +
  geom_vline(xintercept = -5.0, linetype = "dotted", color = "#0f172a", linewidth = 0.5) +
  geom_density(alpha = 0.14, linewidth = 0.9, adjust = 1.15) +
  geom_text(data = neg_stats, aes(x = -10.5, y = y_pos, label = lbl, color = sigma_f),
            hjust = 0, size = 2.75, fontface = "bold", show.legend = FALSE) +
  facet_wrap(~mode_lbl, ncol = 1) +
  scale_color_manual(values = sigma_cols, labels = sigma_labels, name = "Beta Prior Width") +
  scale_fill_manual(values = sigma_cols, labels = sigma_labels, name = "Beta Prior Width") +
  scale_x_continuous(breaks = seq(-10, -4, by = 1), limits = c(-10.6, -3.4)) +
  scale_y_continuous(limits = c(0, 0.82), breaks = seq(0, 0.8, by = 0.2)) +
  labs(
    title = "B. True-Negative (T = 0) Detected Test Peak Location (100% Valid Warrick)",
    subtitle = "Pure Warrick chord-prominence scan (no fallback); SD stays ~0.5\u20130.8 mm for \u03c3 \u2264 1.5 mm",
    x = "Detected Blank Noise Peak Position peak_x_mm (mm relative to Control)",
    y = "Density"
  ) +
  base_theme +
  theme(legend.position = "none")

# ============================================================================
# PANEL C: True-Negative Blank Signal & 95th-Percentile Limit of Blank (LoB)
# ============================================================================
lob_df <- do.call(rbind, lapply(split(neg, list(neg$mode_lbl, neg$sigma_f)), function(df) {
  data.frame(
    mode_lbl = df$mode_lbl[1],
    sigma_f = df$sigma_f[1],
    p95 = as.numeric(quantile(df$signal, 0.95)),
    mu = mean(df$signal)
  )
}))

pC <- ggplot(neg, aes(x = sigma_f, y = signal, fill = sigma_f, color = sigma_f)) +
  geom_jitter(width = 0.16, alpha = 0.22, size = 0.9, show.legend = FALSE) +
  geom_boxplot(width = 0.45, alpha = 0.35, outlier.shape = NA, linewidth = 0.65, show.legend = FALSE) +
  geom_point(data = lob_df, aes(x = sigma_f, y = p95), shape = 23, size = 2.6,
             fill = "#dc2626", color = "#7f1d1d", stroke = 0.7, inherit.aes = FALSE) +
  geom_text(data = lob_df, aes(x = sigma_f, y = p95 + 0.16, label = sprintf("LoB %.2f", p95)),
            size = 2.75, fontface = "bold", color = "#991b1b", inherit.aes = FALSE) +
  facet_wrap(~mode_lbl, ncol = 2) +
  scale_color_manual(values = sigma_cols) +
  scale_fill_manual(values = sigma_cols) +
  scale_y_continuous(limits = c(0, 2.35), breaks = seq(0, 2.2, by = 0.4)) +
  labs(
    title = "C. True-Negative Blank Signal & 95th-Percentile LoB (Red Diamonds)",
    subtitle = "9-frame rolling cuts LoB 3.4\u00d7; \u03c3 = 1.5 mm matches \u03c3 = 1.0 mm LoB while \u03c3 = 2.5 mm doubles rolling LoB",
    x = "Beta Prior Scale \u03c3 (mm)",
    y = "Quantified Blank Peak Height (DN)"
  ) +
  base_theme

# ============================================================================
# PANEL D: Positive-Strip Hit Rate vs Amplitude across Position & Sigma
# ============================================================================
pos_sum <- do.call(rbind, lapply(split(pos, list(pos$mode, pos$true_x_mm, pos$true_amp, pos$sigma_f)), function(df) {
  if (nrow(df) == 0) return(NULL)
  data.frame(
    mode = df$mode[1],
    true_x_mm = df$true_x_mm[1],
    true_amp = df$true_amp[1],
    sigma_f = df$sigma_f[1],
    hit_pct = 100 * mean(df$hit),
    mean_snr = mean(df$true_amp / df$bg_mad)
  )
}))
pos_sum$pos_lbl <- factor(
  sprintf("True Test Line at %+.1f mm (%s)",
          pos_sum$true_x_mm,
          ifelse(pos_sum$true_x_mm == -5.0, "Beta mode",
                 sprintf("%.1f mm off guess", abs(pos_sum$true_x_mm + 5.0)))),
  levels = c(
    "True Test Line at -4.2 mm (0.8 mm off guess)",
    "True Test Line at -5.0 mm (Beta mode)",
    "True Test Line at -6.5 mm (1.5 mm off guess)",
    "True Test Line at -8.0 mm (3.0 mm off guess)"
  )
)
pos_sum$mode_lty <- factor(ifelse(pos_sum$mode == "single", "Single Frame", "9-Frame Rolling"),
                           levels = c("Single Frame", "9-Frame Rolling"))

pD <- ggplot(pos_sum, aes(x = true_amp, y = hit_pct, color = sigma_f, linetype = mode_lty,
                          group = interaction(sigma_f, mode_lty))) +
  geom_hline(yintercept = 95, linetype = "dotted", color = "#64748b", linewidth = 0.5) +
  geom_line(linewidth = 0.85) +
  geom_point(aes(shape = mode_lty), size = 1.8) +
  facet_wrap(~pos_lbl, ncol = 2) +
  scale_color_manual(values = sigma_cols, labels = sigma_labels, name = "Beta Prior Width") +
  scale_linetype_manual(values = c("Single Frame" = "solid", "9-Frame Rolling" = "dashed"), name = "Acquisition") +
  scale_shape_manual(values = c("Single Frame" = 16, "9-Frame Rolling" = 1), name = "Acquisition") +
  scale_x_log10(breaks = c(1, 2, 3, 4.5, 7, 12, 25), labels = c("1", "2", "3", "4.5", "7", "12", "25")) +
  scale_y_continuous(limits = c(0, 105), breaks = c(0, 25, 50, 75, 100)) +
  guides(color = guide_legend(nrow = 2, byrow = TRUE),
         linetype = guide_legend(nrow = 1),
         shape = guide_legend(nrow = 1)) +
  labs(
    title = "D. Positive-Strip True-Peak Identification Rate (|err| \u2264 0.60 mm)",
    subtitle = "Dotted line = 95% LoD | \u03c3 = 1.5 mm recovers off-center (-8 mm) peaks without inflating LoB",
    x = "True Test Line Peak Amplitude (DN, log scale; single SNR \u2248 Amp/0.65, rolling-9 SNR \u2248 Amp/0.19)",
    y = "Correct Peak Hit Rate (%)"
  ) +
  base_theme +
  theme(legend.position = "bottom",
        legend.box = "vertical",
        legend.margin = margin(t = 0),
        legend.spacing.y = unit(0.08, "cm"))

# Combine into crisp 2x2 publication figure
fig <- (pA | pB) / (pC | pD) +
  plot_layout(heights = c(1.0, 1.15)) +
  plot_annotation(
    title = "Unified Warrick Chord-Prominence + Skewed Beta Peak Scoring: Monte Carlo Study",
    subtitle = "Real fia::LfaComputer C++17 pipeline | Control = 85 DN, FWHM = 0.90 mm, ISO 400\u2013800 CMOS noise | N = 6,800 simulated trials",
    theme = theme(
      plot.title = element_text(face = "bold", size = 14, color = "#0f172a"),
      plot.subtitle = element_text(size = 10, color = "#475569", margin = margin(b = 6)),
      plot.background = element_rect(fill = "white", color = NA)
    )
  )

out_path <- "research/lfa_colorimetry/figures/fig11_peak_scoring_monte_carlo.png"
ggsave(out_path, plot = fig, width = 14.5, height = 10.8, dpi = 300, bg = "white")
cat("Saved", out_path, "\n")
