#!/usr/bin/env Rscript
# ============================================================================
# Generate Fig 12: 3D Rounded-Bezel Recessed Cassette Validation Dataset
# Reads:
#   research/lfa_colorimetry/data/cassette_sim_dataset_results.csv
#   /tmp/cassette_preview_{0_0104, 1_0109, 2_0106}.png
# Writes:
#   research/lfa_colorimetry/figures/fig12_cassette_phantom_validation.png
# ============================================================================

suppressPackageStartupMessages({
  library(ggplot2)
  library(patchwork)
  library(grid)
  library(png)
})

d <- read.csv("research/lfa_colorimetry/data/cassette_sim_dataset_results.csv", stringsAsFactors = FALSE)

ctx_levels <- c(
  "PhoneA_Daylight_22deg",
  "PhoneB_Warm_52degSideShad",
  "PhoneC_Fluor_48deg_Blur",
  "PhoneB_Dim_54deg_WetSheen"
)
ctx_labels <- c(
  "PhoneA_Daylight_22deg"     = "Phone A • Daylight 22° (Sharp)",
  "PhoneB_Warm_52degSideShad" = "Phone B • Warm S-Curve + 52° Shadow",
  "PhoneC_Fluor_48deg_Blur"   = "Phone C • Fluor + 48° Shadow + Blur",
  "PhoneB_Dim_54deg_WetSheen" = "Phone B • Dim + 54° Shadow + 8% Wet"
)
ctx_cols <- c(
  "PhoneA_Daylight_22deg"     = "#2563eb",
  "PhoneB_Warm_52degSideShad" = "#dc2626",
  "PhoneC_Fluor_48deg_Blur"   = "#059669",
  "PhoneB_Dim_54deg_WetSheen" = "#d97706"
)

d$ctx_f <- factor(d$context, levels = ctx_levels)

base_theme <- theme_minimal(base_size = 10.5) +
  theme(
    plot.title = element_text(face = "bold", size = 11.2, color = "#0f172a", margin = margin(b = 2)),
    plot.subtitle = element_text(size = 8.6, color = "#475569", margin = margin(b = 6)),
    axis.title = element_text(face = "bold", size = 9.5, color = "#1e293b"),
    axis.text = element_text(size = 8.5, color = "#334155"),
    panel.grid.minor = element_blank(),
    panel.grid.major = element_line(color = "#e2e8f0", linewidth = 0.4),
    legend.title = element_text(face = "bold", size = 8.6),
    legend.text = element_text(size = 8.0),
    plot.background = element_rect(fill = "white", color = NA)
  )

# ============================================================================
# PANEL A: 3 Simulated 3D Rounded-Bezel Cassette Camera Previews
# ============================================================================
make_img_panel <- function(png_path, title_txt, sub_txt) {
  img <- readPNG(png_path)
  # Crop tight around the 33x35 mm cassette inside the 720x960 frame
  h <- dim(img)[1]; w <- dim(img)[2]
  img_c <- img[round(0.06*h):round(0.94*h), round(0.03*w):round(0.97*w), ]
  g <- rasterGrob(img_c, interpolate = TRUE)
  ggplot() +
    annotation_custom(g, xmin = 0, xmax = 1, ymin = 0, ymax = 1) +
    coord_fixed(ratio = dim(img_c)[1] / dim(img_c)[2], xlim = c(0, 1), ylim = c(0, 1), expand = FALSE) +
    labs(title = title_txt, subtitle = sub_txt) +
    theme_void() +
    theme(
      plot.title = element_text(face = "bold", size = 9.5, hjust = 0.5, color = "#0f172a", margin = margin(b = 2)),
      plot.subtitle = element_text(size = 7.8, hjust = 0.5, color = "#475569", margin = margin(b = 4)),
      plot.margin = margin(2, 6, 2, 6)
    )
}

pImg1 <- make_img_panel(
  "/tmp/cassette_preview_0_0104.png",
  "A1. #0104 • Phone A Daylight (22°)",
  "Centered window • ID=0104 ✓ • r=0.474"
)
pImg2 <- make_img_panel(
  "/tmp/cassette_preview_1_0109.png",
  "A2. #0109 • Phone B Warm + 52° Shadow",
  "Shifted (+0.9,-0.7 mm) • ID=0109 ✓ • r=0.478"
)
pImg3 <- make_img_panel(
  "/tmp/cassette_preview_2_0106.png",
  "A3. #0106 • Phone C Fluor + 48° + Blur",
  "Defocus PSF=0.21 mm • Strong r=0.962"
)

# ============================================================================
# PANEL B: Parity Plot (SmartFiducial Calibrated AUC_lin vs Legacy sRGB)
# ============================================================================
# Stack SmartFiducial & Legacy into long format for clean side-by-side comparison
sf_df <- data.frame(
  true_ratio = d$true_ratio,
  measured = d$sf_ratio,
  ctx_f = d$ctx_f,
  method = "SmartFiducial Calibrated AUC_lin (48/48 OK)"
)
leg_df <- data.frame(
  true_ratio = d$true_ratio,
  measured = d$leg_ratio,
  ctx_f = d$ctx_f,
  method = "Legacy Uncalibrated sRGB (24/48 Failed!)"
)
par_df <- rbind(sf_df, leg_df)
par_df$method <- factor(par_df$method, levels = c(
  "SmartFiducial Calibrated AUC_lin (48/48 OK)",
  "Legacy Uncalibrated sRGB (24/48 Failed!)"
))

pB <- ggplot(par_df, aes(x = true_ratio, y = measured, color = ctx_f)) +
  geom_abline(slope = 1.0, intercept = 0.0, linetype = "dashed", color = "#64748b", linewidth = 0.55) +
  geom_abline(slope = 1.068, intercept = 0.0, linetype = "dotted", color = "#0f172a", linewidth = 0.5) +
  geom_point(size = 2.2, alpha = 0.88, position = position_jitter(width = 0.008, height = 0)) +
  facet_wrap(~method, ncol = 2) +
  scale_color_manual(values = ctx_cols, labels = ctx_labels, name = "Camera & Lighting Context") +
  scale_x_continuous(limits = c(-0.04, 1.28), breaks = seq(0, 1.2, by = 0.2)) +
  scale_y_continuous(limits = c(-0.04, 1.42), breaks = seq(0, 1.4, by = 0.2)) +
  labs(
    title = "B. Recovered AUC_lin(T)/AUC_lin(C) Parity Across All 48 Simulated Recessed-Window Scenes",
    subtitle = "Dotted line = 1.068x (constant 3 mm cavity AO factor on Control); SmartFiducial collapses all 4 phones/lights onto ONE repeatable line!",
    x = "Ground-Truth Intrinsic Absorbance Ratio (dG_T / dG_C)",
    y = "Measured AUC(T) / AUC(C)"
  ) +
  base_theme +
  theme(
    legend.position = "bottom",
    strip.text = element_text(face = "bold", size = 8.8, color = "#0f172a"),
    strip.background = element_rect(fill = "#f1f5f9", color = "#cbd5e1", linewidth = 0.4)
  ) +
  guides(color = guide_legend(nrow = 2, byrow = TRUE))

# ============================================================================
# PANEL C: Cross-Context Precision (CV%) per Phantom Including Misplaced Stickers
# ============================================================================
ph_ids <- unique(d$phantom_id)
prec_df <- do.call(rbind, lapply(ph_ids, function(pid) {
  sub <- d[d$phantom_id == pid, ]
  tr <- sub$true_ratio[1]
  mu <- mean(sub$sf_ratio, na.rm = TRUE)
  sdv <- sd(sub$sf_ratio, na.rm = TRUE)
  cv <- if (tr >= 0.10 && mu > 1e-4) 100 * sdv / mu else NA
  data.frame(
    id_lbl = sprintf("#%04d\n%s", pid, ifelse(tr == 0, "Neg", sprintf("r=%.2f", tr))),
    true_ratio = tr,
    mean_r = mu,
    sd_r = sdv,
    cv_pct = cv,
    shifted = (abs(sub$dx_mm[1]) > 0.01 || abs(sub$rot_deg[1]) > 0.01),
    id_rate = 100 * mean(sub$id_match)
  )
}))
prec_pos <- prec_df[!is.na(prec_df$cv_pct), ]
prec_pos$id_lbl <- factor(prec_pos$id_lbl, levels = prec_pos$id_lbl)
prec_pos$grp <- ifelse(prec_pos$shifted, "Misplaced / Skewed Sticker", "Centered Sticker")

pC <- ggplot(prec_pos, aes(x = id_lbl, y = cv_pct, fill = grp)) +
  geom_col(width = 0.65, alpha = 0.88) +
  geom_hline(yintercept = 5.0, linetype = "dashed", color = "#0f172a", linewidth = 0.45) +
  geom_text(aes(label = sprintf("%.1f%%", cv_pct)), vjust = -0.4, size = 2.7, fontface = "bold", color = "#0f172a") +
  scale_fill_manual(values = c("Centered Sticker" = "#0284c7", "Misplaced / Skewed Sticker" = "#7c3aed"), name = "Sticker Placement") +
  scale_y_continuous(limits = c(0, max(8.5, max(prec_pos$cv_pct) + 1.5)), breaks = seq(0, 10, by = 2)) +
  labs(
    title = "C. Cross-Camera/Light Precision CV% (All 4 Contexts Combined)",
    subtitle = "Even with 54° shadows on strip & ±1 mm / ±2.5° shift, SmartFiducial holds 0.6–2.7% CV for r ≥ 0.45 (5.8% at r=0.25)!",
    x = "Simulated Recessed Cassette Phantom",
    y = "Cross-Context Precision CV (%)"
  ) +
  base_theme +
  theme(legend.position = "bottom", axis.text.x = element_text(size = 7.6))

top_row <- (pImg1 | pImg2 | pImg3)
bot_row <- (pB | pC) + plot_layout(widths = c(1.25, 1.0))

fig <- top_row / bot_row +
  plot_layout(heights = c(0.95, 1.25)) +
  plot_annotation(
    title = "3D Rounded-Bezel Recessed Cassette Simulation Dataset (11.5×15.5 → 8.5×12.0 mm, 3 mm Deep, 5 mm Strip)",
    subtitle = "Real fia::LfaComputer pipeline | 48 scenes (12 phantoms × 4 phones/lights/blur) | 48/48 SmartFiducial OK | 36/36 (100%) Code 128C ID when PSF ≤ 0.16 mm",
    theme = theme(
      plot.title = element_text(face = "bold", size = 13.5, color = "#0f172a"),
      plot.subtitle = element_text(size = 9.5, color = "#475569", margin = margin(b = 4)),
      plot.background = element_rect(fill = "white", color = NA)
    )
  )

out_path <- "research/lfa_colorimetry/figures/fig12_cassette_phantom_validation.png"
ggsave(out_path, plot = fig, width = 14.5, height = 10.6, dpi = 300, bg = "white")
cat("Saved", out_path, "\n")
