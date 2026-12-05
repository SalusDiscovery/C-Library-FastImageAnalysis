# Live Dino-Lite / USB Camera LFA Reader (R Shiny + USBCamera + FastImageAnalysis WASM)
#
# Run from the repository root in an external browser (Chrome/Safari/Edge):
#   options(shiny.launch.browser = .rs.invokeShinyWindowExternal)
#   shiny::runApp("examples/shiny_lfa_demo")

library(shiny)
library(htmltools)

# Load local R-Package-USBCamera if not installed yet
if (!requireNamespace("USBCamera", quietly = TRUE)) {
  usb_pkg_dir <- normalizePath(file.path("..", "..", "..", "R-Package-USBCamera"), mustWork = FALSE)
  if (!dir.exists(usb_pkg_dir)) {
    usb_pkg_dir <- "/Users/jaywarrick/Documents/GitHub/R-Package-USBCamera"
  }
  if (dir.exists(usb_pkg_dir) && requireNamespace("pkgload", quietly = TRUE)) {
    pkgload::load_all(usb_pkg_dir)
  } else {
    stop("Please install or load the 'USBCamera' package first.")
  }
}
library(USBCamera)

# Resolve C-Library-FastImageAnalysis wasm/ directory and expose it to the browser
resolve_fia_wasm_dir <- function() {
  candidates <- c(
    normalizePath(file.path("..", "..", "wasm"), mustWork = FALSE),
    normalizePath("wasm", mustWork = FALSE),
    "/Users/jaywarrick/Documents/GitHub/C-Library-FastImageAnalysis/wasm"
  )
  for (cand in candidates) {
    if (dir.exists(cand) && file.exists(file.path(cand, "dist", "lfa_computer.wasm"))) {
      return(cand)
    }
  }
  stop("Could not locate wasm/dist/lfa_computer.wasm. Run `make wasm` first.")
}

fia_wasm_dir <- resolve_fia_wasm_dir()
shiny::addResourcePath("fia-wasm", fia_wasm_dir)

ui <- fluidPage(
  tags$head(
    tags$script(src = "fia-wasm/js/fia-overlay.js"),
    tags$script(src = "fia-wasm/js/usbcamera-adapter.js"),
    tags$style(HTML("
      .lfa-status-banner { padding: 8px 12px; border-radius: 6px; font-weight: 600; margin-bottom: 10px; }
      .lfa-state-locked   { background: #dcfce7; color: #166534; border: 1px solid #86efac; }
      .lfa-state-tracking { background: #e0f2fe; color: #075985; border: 1px solid #7dd3fc; }
      .lfa-state-degraded { background: #fef3c7; color: #92400e; border: 1px solid #fcd34d; }
      .lfa-state-searching{ background: #f1f5f9; color: #475569; border: 1px solid #cbd5e1; }
      .lfa-state-error    { background: #fee2e2; color: #991b1b; border: 1px solid #fca5a5; }
      .lfa-kpi-row { display: grid; grid-template-columns: repeat(4, 1fr); gap: 8px; margin-bottom: 12px; }
      .lfa-kpi { background: #f8fafc; border: 1px solid #e2e8f0; border-radius: 6px; padding: 8px 10px; }
      .lfa-kpi-label { font-size: 11px; color: #64748b; text-transform: uppercase; }
      .lfa-kpi-val { font-size: 18px; font-weight: 700; color: #0f172a; }
    "))
  ),
  titlePanel("Live LFA Reader — USBCamera + FastImageAnalysis (WASM)"),
  sidebarLayout(
    sidebarPanel(
      width = 4,
      h4("1. Camera Connection"),
      textInput("cam_filter", "Camera Filter Regex", value = "", placeholder = "e.g. dino|microscope (blank = any)"),
      uiOutput("device_picker_ui"),
      div(
        style = "display: flex; gap: 6px; margin-bottom: 10px;",
        actionButton("btn_perm", "Allow Camera", class = "btn-warning btn-xs"),
        actionButton("btn_rescan", "Rescan", class = "btn-default btn-xs")
      ),
      usbCameraControlsUI("cam"),
      hr(),
      h4("2. Live WASM LFA Analyzer"),
      checkboxInput("live_enabled", "Enable Live WASM Analysis", value = TRUE),
      sliderInput("analysis_fps", "Target Analysis FPS", min = 2, max = 25, value = 12, step = 1),
      selectInput(
        "reg_mode", "Registration Mode",
        choices = c("Free-Hand Auto Strip (Angle + Scale)" = "auto_strip", "Fixed ROI (ReferenceScripts Parity)" = "fixed_roi"),
        selected = "auto_strip"
      ),
      selectInput(
        "channel", "Color Channel",
        choices = c("Green (Gold NP Red Lines)" = "G", "Red" = "R", "Blue" = "B", "Luma" = "Luma", "G/R" = "G/R", "R/G" = "R/G"),
        selected = "G"
      ),
      sliderInput("als_lambda", "ALS Lambda Factor", min = 4, max = 30, value = 12, step = 1),
      sliderInput("supp_factor", "Noise Suppression Factor", min = 1, max = 5, value = 1, step = 0.5),
      checkboxInput("auto_noise", "Auto Background MAD Noise Floor", value = FALSE),
      hr(),
      h4("3. Paired Capture & Logging"),
      textInput("sample_note", "Sample ID / Note", value = ""),
      checkboxInput("use_burst", "Use 16-Frame Pose-Registered Burst Average", value = TRUE),
      div(
        style = "display: flex; gap: 8px; flex-wrap: wrap;",
        actionButton("btn_paired_capture", "Capture Paired Result", icon = icon("camera"), class = "btn-success btn-sm"),
        actionButton("btn_reset_lock", "Reset Lock", class = "btn-default btn-sm"),
        downloadButton("btn_download_csv", "Export CSV", class = "btn-default btn-sm")
      )
    ),
    mainPanel(
      width = 8,
      uiOutput("live_status_banner"),
      usbCameraUI("cam", width = "100%", height = "460px", reticle = FALSE),
      br(),
      uiOutput("live_kpis_ui"),
      plotOutput("live_profile_plot", height = "240px"),
      hr(),
      h4("Captured Paired Results Log"),
      tableOutput("results_table")
    )
  )
)

server <- function(input, output, session) {
  cam <- usbCameraServer("cam", filter = "", preferred_resolution = c(1280, 960))

  # Helper to build current LfaConfig list
  current_lfa_config <- reactive({
    list(
      registration_mode = input$reg_mode,
      channel = input$channel,
      als_lambda_factor = as.numeric(input$als_lambda),
      presmooth_w = 4.0,
      suppression_factor = as.numeric(input$supp_factor),
      auto_noise_level = isTRUE(input$auto_noise),
      lock_required_frames = 5L
    )
  })

  # Attach WASM LFA analyzer once camera session initializes (and whenever toggled/FPS changed)
  observe({
    if (isTRUE(input$live_enabled)) {
      cam$attach_analyzer(
        name = "fia_lfa",
        config = isolate(current_lfa_config()),
        fps = input$analysis_fps,
        auto_overlay = TRUE,
        send_to_shiny = TRUE,
        shiny_throttle_ms = 200,
        vectors_mode = "downsampled",
        max_vector_points = 200
      )
    } else {
      cam$detach_analyzer()
    }
  })

  # Hot-reload LFA parameters without stopping video stream
  observeEvent(current_lfa_config(), {
    if (isTRUE(input$live_enabled)) {
      cam$update_analyzer_config(current_lfa_config())
    }
  }, ignoreInit = TRUE)

  # Camera controls
  observeEvent(input$cam_filter, { cam$configure(filter = input$cam_filter) }, ignoreInit = TRUE)
  observeEvent(input$btn_perm, { cam$request_permission() })
  observeEvent(input$btn_rescan, { cam$refresh_devices() })
  observeEvent(input$btn_reset_lock, { cam$reset_analyzer() })

  output$device_picker_ui <- renderUI({
    devs <- cam$devices()
    if (nrow(devs) == 0) return(helpText("Scanning for cameras..."))
    choices <- stats::setNames(devs$deviceId, devs$label)
    selectInput("selected_cam", "Active Camera", choices = choices, selected = devs$deviceId[1])
  })

  observeEvent(input$selected_cam, {
    req(input$selected_cam)
    cam$select_device(input$selected_cam)
  }, ignoreInit = TRUE)

  # Paired burst capture button
  observeEvent(input$btn_paired_capture, {
    cam$capture(
      format = "png",
      quality = 0.95,
      include_analysis = TRUE,
      use_burst_average = isTRUE(input$use_burst),
      max_burst_frames = 16L
    )
  })

  # Live Status Banner
  output$live_status_banner <- renderUI({
    res <- cam$analysis_result()
    if (is.null(res) || is.null(res$status)) {
      return(div(class = "lfa-status-banner lfa-state-searching", "Waiting for live WASM LFA frames..."))
    }
    st <- res$status
    state <- as.character(st$state %||% "searching")
    codes <- if (length(st$codes) > 0) paste0(" [", paste(unlist(st$codes), collapse = ", "), "]") else ""
    ms <- if (!is.null(res$meta$elapsed_ms)) sprintf(" (%.1f ms WASM)", as.numeric(res$meta$elapsed_ms)) else ""
    div(
      class = paste0("lfa-status-banner lfa-state-", state),
      sprintf("%s: %s%s%s", toupper(state), as.character(st$message %||% ""), codes, ms)
    )
  })

  # Live KPI Cards
  output$live_kpis_ui <- renderUI({
    res <- cam$analysis_result()
    ok <- !is.null(res) && isTRUE(res$status$ok) && !is.null(res$data)
    c_val <- if (ok) sprintf("%.1f", as.numeric(res$data$control$signal)) else "--"
    tb_val <- if (ok && length(res$data$lines) >= 1) {
      sprintf("%.1f (%.2f)", as.numeric(res$data$lines[[1]]$signal), as.numeric(res$data$lines[[1]]$ratio_to_control))
    } else "--"
    ta_val <- if (ok && length(res$data$lines) >= 2) {
      sprintf("%.1f (%.2f)", as.numeric(res$data$lines[[2]]$signal), as.numeric(res$data$lines[[2]]$ratio_to_control))
    } else "--"
    pose_val <- if (ok) {
      sprintf("%.1f\u00b0 | %.1f px/mm", as.numeric(res$data$pose$angle_deg), as.numeric(res$data$pose$px_per_mm))
    } else "--"

    div(
      class = "lfa-kpi-row",
      div(class = "lfa-kpi", div(class = "lfa-kpi-label", "Control (C)"), div(class = "lfa-kpi-val", c_val)),
      div(class = "lfa-kpi", div(class = "lfa-kpi-label", "Test B (Ratio)"), div(class = "lfa-kpi-val", tb_val)),
      div(class = "lfa-kpi", div(class = "lfa-kpi-label", "Test A (Ratio)"), div(class = "lfa-kpi-val", ta_val)),
      div(class = "lfa-kpi", div(class = "lfa-kpi-label", "Pose / Scale"), div(class = "lfa-kpi-val", style = "font-size:14px;", pose_val))
    )
  })

  # Live 1D Baseline-Corrected Profile Plot
  output$live_profile_plot <- renderPlot({
    res <- cam$analysis_result()
    par(mar = c(4, 4.5, 1.5, 1))
    if (is.null(res) || is.null(res$vectors) || is.null(res$vectors$sig_rel) || length(res$vectors$sig_rel) < 2) {
      plot.new()
      text(0.5, 0.5, "No active strip profile yet", col = "#64748b", cex = 1.2)
      return()
    }
    x <- as.numeric(res$vectors$x_mm)
    y_rel <- as.numeric(res$vectors$sig_rel)
    y_sm <- as.numeric(res$vectors$smooth)
    plot(x, y_rel, type = "l", col = "#94a3b8", lwd = 1.2,
         xlab = "Position Relative to Control [mm]", ylab = "Baseline-Corrected Signal [au]",
         main = "Live 1D LFA Profile (Client-Side WASM)", las = 1)
    if (length(y_sm) == length(x)) {
      lines(x, y_sm, col = "#16a34a", lwd = 2.5)
    }
    abline(v = 0, col = "#ef4444", lty = 2)
  })

  # Logged Paired Captures Table
  log_rv <- reactiveVal(data.frame(
    Time = character(0),
    Note = character(0),
    BurstFrames = integer(0),
    Control = numeric(0),
    TestB = numeric(0),
    RatioB = numeric(0),
    TestA = numeric(0),
    RatioA = numeric(0),
    AngleDeg = numeric(0),
    PxPerMm = numeric(0),
    stringsAsFactors = FALSE
  ))

  observeEvent(cam$snapshot(), {
    snap <- cam$snapshot()
    req(snap, snap$analysis)
    an <- snap$analysis
    if (!isTRUE(an$status$ok) || is.null(an$data)) {
      showNotification("Captured snapshot, but strip was not quantifiable.", type = "warning")
      return()
    }
    d <- an$data
    tb <- if (length(d$lines) >= 1) d$lines[[1]] else list(signal = NA_real_, ratio_to_control = NA_real_)
    ta <- if (length(d$lines) >= 2) d$lines[[2]] else list(signal = NA_real_, ratio_to_control = NA_real_)
    new_row <- data.frame(
      Time = snap$time_str,
      Note = isolate(input$sample_note),
      BurstFrames = as.integer(d$quality$burst_frames %||% 1L),
      Control = round(as.numeric(d$control$signal), 2),
      TestB = round(as.numeric(tb$signal), 2),
      RatioB = round(as.numeric(tb$ratio_to_control), 4),
      TestA = round(as.numeric(ta$signal), 2),
      RatioA = round(as.numeric(ta$ratio_to_control), 4),
      AngleDeg = round(as.numeric(d$pose$angle_deg), 2),
      PxPerMm = round(as.numeric(d$pose$px_per_mm), 2),
      stringsAsFactors = FALSE
    )
    log_rv(rbind(log_rv(), new_row))
  })

  output$results_table <- renderTable({ log_rv() }, striped = TRUE, bordered = TRUE, hover = TRUE)

  output$btn_download_csv <- downloadHandler(
    filename = function() paste0("lfa_paired_results_", Sys.Date(), ".csv"),
    content = function(file) utils::write.csv(log_rv(), file, row.names = FALSE)
  )
}

`%||%` <- function(a, b) if (is.null(a) || length(a) == 0) b else a

shinyApp(ui = ui, server = server)
