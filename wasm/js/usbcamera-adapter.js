/**
 * FastImageAnalysis -> R-Package-USBCamera Plugin Adapter (wasm/js/usbcamera-adapter.js)
 *
 * Registers compiled FIA WASM computers (starting with "fia_lfa") into `window.USBCameraAnalyzers`
 * so any Shiny app using USBCamera can attach live client-side analysis with one R call:
 *   cam$attach_analyzer("fia_lfa", config = list(channel = "G", ...), fps = 12)
 */
(function(global) {
  'use strict';

  // Auto-resolve base URL from this script's own tag so Shiny addResourcePath / htmlDependency works anywhere
  const currentScript = (typeof document !== 'undefined') ? document.currentScript : null;
  const scriptBaseUrl = currentScript && currentScript.src
    ? currentScript.src.substring(0, currentScript.src.lastIndexOf('/') + 1)
    : './';

  function createFiaWorkerAnalyzer(opts) {
    const workerUrl = new URL(opts.workerUrl || 'fia-worker.js', scriptBaseUrl).href;
    const wasmJsUrl = new URL(opts.wasmJsUrl || '../dist/lfa_computer.js', scriptBaseUrl).href;
    const factoryName = opts.factoryName || 'createFiaLfaModule';
    const createFnName = opts.createFnName || '_fia_lfa_create';

    let worker = null;
    let nextReqId = 1;
    const pending = new Map();

    function sendRequest(payload, transferables) {
      return new Promise((resolve, reject) => {
        if (!worker) {
          reject(new Error('FIA Worker is not initialized.'));
          return;
        }
        const reqId = nextReqId++;
        pending.set(reqId, { resolve, reject });
        const msg = Object.assign({}, payload, { requestId: reqId });
        if (transferables && transferables.length > 0) {
          worker.postMessage(msg, transferables);
        } else {
          worker.postMessage(msg);
        }
      });
    }

    return {
      async init(config) {
        worker = new Worker(workerUrl);
        worker.onmessage = (ev) => {
          const msg = ev.data || {};
          if (msg.requestId && pending.has(msg.requestId)) {
            const { resolve, reject } = pending.get(msg.requestId);
            pending.delete(msg.requestId);
            if (msg.type === 'error') reject(new Error(msg.error || 'WASM Worker error'));
            else resolve(msg);
          }
        };
        worker.onerror = (err) => {
          for (const [, p] of pending) p.reject(err);
          pending.clear();
        };

        await sendRequest({
          type: 'init',
          wasmJsUrl: wasmJsUrl,
          factoryName: factoryName,
          createFnName: createFnName,
          config: config || {}
        });
      },

      async analyzeFrame(rgbaBuffer, width, height, meta) {
        const res = await sendRequest({
          type: 'frame',
          rgbaBuffer: rgbaBuffer,
          width: width,
          height: height,
          frameIndex: (meta && meta.frameIndex) || 0,
          timestampMs: (meta && meta.timestampMs) || performance.now(),
          jsonVectorMode: 0,
          extractBinaryVectors: true
        }, [rgbaBuffer]);

        return {
          packet: res.packet,
          vectors: res.vectors,
          burstCount: res.burstCount || 0
        };
      },

      async updateConfig(config) {
        return await sendRequest({ type: 'configure', config: config || {} });
      },

      async captureBurst(burstOpts) {
        const res = await sendRequest({
          type: 'burstCapture',
          maxFrames: (burstOpts && burstOpts.maxFrames) || 16,
          jsonVectorMode: 0
        });
        return {
          packet: res.packet,
          vectors: res.vectors
        };
      },

      async reset() {
        await sendRequest({ type: 'reset' });
      },

      async destroy() {
        if (!worker) return;
        try {
          await sendRequest({ type: 'destroy' });
        } catch (e) {}
        worker.terminate();
        worker = null;
        pending.clear();
      }
    };
  }

  function registerWithUSBCamera(name, opts) {
    if (!global.USBCameraAnalyzers || typeof global.USBCameraAnalyzers.register !== 'function') {
      return false;
    }
    global.USBCameraAnalyzers.register(name, () => createFiaWorkerAnalyzer(opts || {}));
    return true;
  }

  // Expose helper so future FIA computers (e.g., fia_tube_array, fia_focus) register in one line
  global.FIARegisterUSBCameraAnalyzer = registerWithUSBCamera;

  // Auto-register the default LFA computer as "fia_lfa" (retrying briefly if script loaded before usb_camera.js)
  const defaultOpts = {
    workerUrl: 'fia-worker.js',
    wasmJsUrl: '../dist/lfa_computer.js',
    factoryName: 'createFiaLfaModule',
    createFnName: '_fia_lfa_create'
  };

  if (!registerWithUSBCamera('fia_lfa', defaultOpts)) {
    let tries = 0;
    const timer = setInterval(() => {
      tries++;
      if (registerWithUSBCamera('fia_lfa', defaultOpts) || tries >= 40) {
        clearInterval(timer);
      }
    }, 100);
  }
})(typeof window !== 'undefined' ? window : globalThis);
