# Shared HTML5 Canvas Image Display Controls (Single Source of Truth)
# Reused directly by both `fia_inspect()` (inspect.R) and `fia_get_user_roi()` (user_roi.R)
# so histogram, Min/Max sliders, Auto/Full/0-255 presets, Gamma, 7 Colormaps, and Zoom/Pan
# stay 100% identical with zero duplicated code.

.fia_display_window_css <- function() {
  '
  #histCanvas { width: 100%; height: 54px; background: #0f172a; border: 1px solid #334155; border-radius: 4px; }
  '
}

.fia_display_window_html <- function(include_zoom = TRUE) {
  zoom_html <- if (isTRUE(include_zoom)) {
    '
      <div class="sec-title">Zoom &amp; Pan</div>
      <div class="row-ctrl">
        <button class="btn" id="btnFit">Fit</button>
        <button class="btn" id="btn1to1">1:1</button>
        <button class="btn" id="btnZoomIn">+</button>
        <button class="btn" id="btnZoomOut">&minus;</button>
      </div>'
  } else ""

  paste0('
      <div class="sec-title">Display Window</div>
      <canvas id="histCanvas" width="230" height="54"></canvas>
      <div class="row-ctrl"><span>Min</span><input id="minNum" type="number" step="any" style="width:88px" /></div>
      <input id="minSlider" type="range" min="0" max="1000" value="0" />
      <div class="row-ctrl"><span>Max</span><input id="maxNum" type="number" step="any" style="width:88px" /></div>
      <input id="maxSlider" type="range" min="0" max="1000" value="1000" />
      <div class="row-ctrl" style="gap:4px;">
        <button class="btn" id="btnAuto">Auto 1-99%</button>
        <button class="btn" id="btnFull">Full</button>
        <button class="btn" id="btn255">0-255</button>
      </div>
      <div class="row-ctrl"><span>Gamma</span><span id="gammaVal">1.00</span></div>
      <input id="gammaSlider" type="range" min="0.2" max="3.0" step="0.05" value="1.0" />
      <div class="row-ctrl">
        <span>Colormap</span>
        <select id="cmapSel">
          <option value="gray">Grayscale</option>
          <option value="viridis">Viridis</option>
          <option value="magma">Magma</option>
          <option value="turbo">Turbo</option>
          <option value="red">Red</option>
          <option value="green">Green</option>
          <option value="blue">Blue</option>
        </select>
      </div>', zoom_html)
}

.fia_display_window_js <- function() {
  '
const GLASBEY = [
  [230,25,75],[60,180,75],[255,225,25],[0,130,200],[245,130,48],[145,30,180],
  [70,240,240],[240,50,230],[210,245,60],[250,190,212],[0,128,128],[220,190,255],
  [170,110,40],[255,250,200],[128,0,0],[170,255,195],[128,128,0],[255,215,180],
  [0,0,128],[128,128,128],[255,102,102],[102,204,255],[255,178,102],[178,102,255]
];

function lerpPalette(stops) {
  const lut = new Uint8Array(256 * 3);
  for (let i = 0; i < 256; i++) {
    const t = i / 255 * (stops.length - 1);
    const k = Math.min(stops.length - 2, Math.floor(t));
    const f = t - k;
    for (let c = 0; c < 3; c++) lut[i*3+c] = Math.round(stops[k][c]*(1-f) + stops[k+1][c]*f);
  }
  return lut;
}

const CMAPS = {
  gray: lerpPalette([[0,0,0],[255,255,255]]),
  red: lerpPalette([[0,0,0],[255,0,0]]),
  green: lerpPalette([[0,0,0],[0,255,0]]),
  blue: lerpPalette([[0,0,0],[0,0,255]]),
  viridis: lerpPalette([[68,1,84],[59,82,139],[33,145,140],[94,201,98],[253,231,37]]),
  magma: lerpPalette([[0,0,4],[59,15,112],[140,41,129],[222,73,104],[254,159,109],[252,253,191]]),
  turbo: lerpPalette([[48,18,59],[70,107,227],[40,187,236],[50,242,152],[164,252,60],[250,186,57],[228,70,10],[122,4,3]])
};

function decodeB64(b64) {
  const bin = atob(b64);
  const arr = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) arr[i] = bin.charCodeAt(i);
  return arr;
}

function getDecoded(imgEntry) {
  if (!imgEntry._decoded) {
    const u8 = decodeB64(imgEntry.b64);
    if (imgEntry.kind === "f32") imgEntry._decoded = new Float32Array(u8.buffer, u8.byteOffset, u8.byteLength / 4);
    else if (imgEntry.kind === "labels") imgEntry._decoded = new Int32Array(u8.buffer, u8.byteOffset, u8.byteLength / 4);
    else imgEntry._decoded = u8;
  }
  return imgEntry._decoded;
}

function computeAutoWindow(arr, kind) {
  if (kind === "rgb8" || kind === "mask" || kind === "labels") return [0, 255];
  const step = Math.max(1, Math.floor(arr.length / 20000));
  const samp = [];
  for (let i = 0; i < arr.length; i += step) if (Number.isFinite(arr[i])) samp.push(arr[i]);
  if (samp.length === 0) return [0, 1];
  samp.sort((a, b) => a - b);
  const lo = samp[Math.floor(samp.length * 0.01)];
  const hi = samp[Math.min(samp.length - 1, Math.floor(samp.length * 0.99))];
  return hi > lo ? [lo, hi] : [samp[0], samp[samp.length - 1] + 1e-6];
}

function fiaDrawHistogram(arr, kind, dispState) {
  const hc = document.getElementById("histCanvas");
  if (!hc) return;
  const ctx = hc.getContext("2d");
  ctx.clearRect(0, 0, hc.width, hc.height);
  if ((kind !== "f32" && kind !== "rgb8") || arr.length === 0) return;
  const bins = 64, counts = new Uint32Array(bins);
  const dmin = dispState.dataMin, dspan = Math.max(dispState.dataMax - dmin, 1e-9);
  let maxC = 1;
  if (kind === "rgb8") {
    const nPx = Math.floor(arr.length / 3);
    const step = Math.max(1, Math.floor(nPx / 40000));
    for (let i = 0; i < nPx; i += step) {
      const lum = 0.2126 * arr[i*3] + 0.7152 * arr[i*3+1] + 0.0722 * arr[i*3+2];
      const b = Math.max(0, Math.min(bins - 1, Math.floor((lum - dmin) / dspan * (bins - 1))));
      counts[b]++;
      if (counts[b] > maxC) maxC = counts[b];
    }
  } else {
    const step = Math.max(1, Math.floor(arr.length / 40000));
    for (let i = 0; i < arr.length; i += step) {
      const b = Math.max(0, Math.min(bins - 1, Math.floor((arr[i] - dmin) / dspan * (bins - 1))));
      counts[b]++;
      if (counts[b] > maxC) maxC = counts[b];
    }
  }
  ctx.fillStyle = "#38bdf8";
  const bw = hc.width / bins;
  for (let b = 0; b < bins; b++) {
    const h = Math.log1p(counts[b]) / Math.log1p(maxC) * (hc.height - 4);
    ctx.fillRect(b * bw, hc.height - h, Math.max(1, bw - 0.5), h);
  }
  const xLo = (dispState.vmin - dmin) / dspan * hc.width;
  const xHi = (dispState.vmax - dmin) / dspan * hc.width;
  ctx.strokeStyle = "#facc15"; ctx.lineWidth = 1.5;
  ctx.beginPath(); ctx.moveTo(xLo, 0); ctx.lineTo(xLo, hc.height); ctx.moveTo(xHi, 0); ctx.lineTo(xHi, hc.height); ctx.stroke();
}

function fiaRenderEntryToOffscreen(entry, dispState) {
  if (!entry) return;
  const arr = getDecoded(entry);
  const w = entry.width, h = entry.height;
  dispState.offscreen.width = w; dispState.offscreen.height = h;
  const octx = dispState.offscreen.getContext("2d");
  const imgData = octx.createImageData(w, h);
  const d = imgData.data;
  const n = w * h;
  if (entry.kind === "rgb8") {
    const lo = dispState.vmin, span = Math.max(dispState.vmax - lo, 1e-6), g = dispState.gamma;
    for (let i = 0; i < n; i++) {
      for (let c = 0; c < 3; c++) {
        let t = Math.max(0, Math.min(1, (arr[i*3+c] - lo) / span));
        if (g !== 1.0) t = Math.pow(t, g);
        d[i*4+c] = Math.round(t * 255);
      }
      d[i*4+3] = 255;
    }
  } else if (entry.kind === "mask") {
    for (let i = 0; i < n; i++) {
      const v = arr[i] ? 255 : 0;
      d[i*4] = v; d[i*4+1] = v; d[i*4+2] = v; d[i*4+3] = 255;
    }
  } else if (entry.kind === "labels") {
    for (let i = 0; i < n; i++) {
      const id = arr[i];
      if (id > 0) {
        const col = GLASBEY[(id - 1) % GLASBEY.length];
        d[i*4] = col[0]; d[i*4+1] = col[1]; d[i*4+2] = col[2]; d[i*4+3] = 255;
      } else {
        d[i*4] = 0; d[i*4+1] = 0; d[i*4+2] = 0; d[i*4+3] = 255;
      }
    }
  } else {
    const lut = CMAPS[dispState.cmap] || CMAPS.gray;
    const lo = dispState.vmin, span = Math.max(dispState.vmax - lo, 1e-9), g = dispState.gamma;
    for (let i = 0; i < n; i++) {
      let t = Math.max(0, Math.min(1, (arr[i] - lo) / span));
      if (g !== 1.0) t = Math.pow(t, g);
      const ci = Math.min(255, Math.max(0, Math.round(t * 255))) * 3;
      d[i*4] = lut[ci]; d[i*4+1] = lut[ci+1]; d[i*4+2] = lut[ci+2]; d[i*4+3] = 255;
    }
  }
  octx.putImageData(imgData, 0, 0);
  fiaDrawHistogram(arr, entry.kind, dispState);
}

function fiaSyncDisplaySliders(dispState) {
  const dmin = dispState.dataMin, dspan = Math.max(dispState.dataMax - dmin, 1e-9);
  document.getElementById("minNum").value = Number(dispState.vmin.toPrecision(5));
  document.getElementById("maxNum").value = Number(dispState.vmax.toPrecision(5));
  document.getElementById("minSlider").value = Math.max(0, Math.min(1000, Math.round((dispState.vmin - dmin) / dspan * 1000)));
  document.getElementById("maxSlider").value = Math.max(0, Math.min(1000, Math.round((dispState.vmax - dmin) / dspan * 1000)));
}

function fiaBindDisplayControls(opts) {
  const dispState = opts.state;
  const getEntry = opts.getEntry;
  const onDisplayUpdate = opts.onDisplayUpdate;
  const onDraw = opts.onDraw;
  const onFit = opts.onFit;
  const wrapEl = document.getElementById("canvasWrap");

  document.getElementById("minSlider").oninput = e => {
    dispState.vmin = dispState.dataMin + (e.target.value / 1000) * Math.max(dispState.dataMax - dispState.dataMin, 1e-9);
    if (dispState.vmin >= dispState.vmax) dispState.vmax = dispState.vmin + 1e-6;
    document.getElementById("minNum").value = Number(dispState.vmin.toPrecision(5));
    onDisplayUpdate();
  };
  document.getElementById("maxSlider").oninput = e => {
    dispState.vmax = dispState.dataMin + (e.target.value / 1000) * Math.max(dispState.dataMax - dispState.dataMin, 1e-9);
    if (dispState.vmax <= dispState.vmin) dispState.vmin = dispState.vmax - 1e-6;
    document.getElementById("maxNum").value = Number(dispState.vmax.toPrecision(5));
    onDisplayUpdate();
  };
  document.getElementById("minNum").onchange = e => { dispState.vmin = parseFloat(e.target.value); fiaSyncDisplaySliders(dispState); onDisplayUpdate(); };
  document.getElementById("maxNum").onchange = e => { dispState.vmax = parseFloat(e.target.value); fiaSyncDisplaySliders(dispState); onDisplayUpdate(); };
  document.getElementById("btnAuto").onclick = () => {
    const entry = getEntry(); if (!entry) return;
    [dispState.vmin, dispState.vmax] = computeAutoWindow(getDecoded(entry), entry.kind);
    fiaSyncDisplaySliders(dispState); onDisplayUpdate();
  };
  document.getElementById("btnFull").onclick = () => { dispState.vmin = dispState.dataMin; dispState.vmax = dispState.dataMax; fiaSyncDisplaySliders(dispState); onDisplayUpdate(); };
  document.getElementById("btn255").onclick = () => { dispState.vmin = 0; dispState.vmax = 255; fiaSyncDisplaySliders(dispState); onDisplayUpdate(); };
  document.getElementById("gammaSlider").oninput = e => {
    dispState.gamma = parseFloat(e.target.value);
    document.getElementById("gammaVal").textContent = dispState.gamma.toFixed(2);
    onDisplayUpdate();
  };
  document.getElementById("cmapSel").onchange = e => { dispState.cmap = e.target.value; onDisplayUpdate(); };

  const btnFit = document.getElementById("btnFit");
  if (btnFit) btnFit.onclick = onFit;
  const btn1to1 = document.getElementById("btn1to1");
  if (btn1to1) {
    btn1to1.onclick = () => {
      const entry = getEntry();
      dispState.zoom = 1; dispState.needsFit = false;
      if (entry && wrapEl && wrapEl.clientWidth > 0) {
        dispState.panX = (wrapEl.clientWidth - entry.orig_width) / 2;
        dispState.panY = (wrapEl.clientHeight - entry.orig_height) / 2;
      } else {
        dispState.panX = 10; dispState.panY = 10;
      }
      onDraw();
    };
  }
  function zoomByCenter(factor) {
    if (!wrapEl) return;
    const cx = wrapEl.clientWidth / 2, cy = wrapEl.clientHeight / 2;
    dispState.panX = cx - (cx - dispState.panX) * factor;
    dispState.panY = cy - (cy - dispState.panY) * factor;
    dispState.zoom *= factor;
    dispState.needsFit = false;
    onDraw();
  }
  const btnIn = document.getElementById("btnZoomIn");
  if (btnIn) btnIn.onclick = () => zoomByCenter(1.3);
  const btnOut = document.getElementById("btnZoomOut");
  if (btnOut) btnOut.onclick = () => zoomByCenter(1 / 1.3);
}
'
}
