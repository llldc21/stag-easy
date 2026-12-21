import { useEffect, useState } from 'react'

const bridge =
  typeof window !== 'undefined' ? window.webkit?.messageHandlers?.stag : undefined

export const nativeAvailable = Boolean(bridge)

function call(payload) {
  bridge?.postMessage(payload)
}

export const native = {
  noteOn: (note, velocity = 100, drum = false, continuous = false) =>
    call({ cmd: 'noteOn', note, velocity, drum, continuous }),
  noteOff: (note, drum = false, continuous = false) =>
    call({ cmd: 'noteOff', note, drum, continuous }),
  setMaster: (value) => call({ cmd: 'master', value }),
  padVolume: (pad, value) => call({ cmd: 'padVolume', drum: pad === 'drum', value }),
  setLowCut: (value) => call({ cmd: 'lowCut', value }),
  loadTimbre: (layer = 0) => call({ cmd: 'loadTimbre', layer }),
  loadPadTimbre: (target) => call({ cmd: 'loadPadTimbre', pad: target }),
  removePadTimbre: (note) => call({ cmd: 'removePadTimbre', pad: note }),
  savePreset: () => call({ cmd: 'savePreset' }),
  panic: () => call({ cmd: 'panic' }),
  requestStatus: () => call({ cmd: 'status' }),
  layerParam: (layer, param, value) => call({ cmd: 'layerParam', layer, param, value }),
  setPlugins: (plugins) =>
    call({
      cmd: 'plugins',
      plugins: plugins.map((plugin) => ({
        id: plugin.id,
        on: plugin.on,
        params: plugin.params.map((param) => param.value / 100),
      })),
    }),
  layerAdd: () => call({ cmd: 'layerAdd' }),
  layerRemove: (layer) => call({ cmd: 'layerRemove', layer }),
  pickPlugin: () => call({ cmd: 'pickPlugin' }),
  pickLayerPlugin: (layer) => call({ cmd: 'pickLayerPlugin', layer }),
  openLayerPluginUi: (layer) => call({ cmd: 'openLayerPluginUi', layer }),
  setLayerPluginBypass: (layer, value) =>
    call({ cmd: 'setLayerPluginBypass', layer, value }),
  removeLayerPlugin: (layer) => call({ cmd: 'removeLayerPlugin', layer }),
  openPluginUi: (index) => call({ cmd: 'openPluginUi', index }),
  setPluginBypass: (index, value) => call({ cmd: 'setPluginBypass', index, value }),
  removePlugin: (index) => call({ cmd: 'removePlugin', index }),
  movePlugin: (index, delta) => call({ cmd: 'movePlugin', index, delta }),
  recordStart: () => call({ cmd: 'recordStart' }),
  recordStop: () => call({ cmd: 'recordStop' }),
  previewChart: (requestId, text, fileName = '') =>
    call({ cmd: 'previewChart', requestId, text, fileName }),
  importChart: (requestId, text, fileName = '') =>
    call({ cmd: 'importChart', requestId, text, fileName }),
  setlistSnapshot: () => call({ cmd: 'setlist' }),
  setlistNext: () => call({ cmd: 'setlistNext' }),
  setlistPrev: () => call({ cmd: 'setlistPrev' }),
  setlistGoTo: (index) => call({ cmd: 'setlistGoTo', index }),
}

const FALLBACK = {
  latency: 'mock',
  buffer: '256 samples',
  sampleRate: '48 kHz',
  midi: 'mock',
  timbre: 'nenhum timbre',
  preset: 'StagEasy Live',
  presetId: 'main',
  masterVolume: 0.8,
  peak: 0,
  recording: false,
  recorded: 0,
  lastRecording: '',
  layersRevision: 0,
  layers: [],
  plugins: [],
  drumPads: [],
  continuousTimbre: '',
  auSlots: [],
  auRevision: 0,
  drumVolume: 1,
  continuousVolume: 1,
  lowCut: 0,
  dirty: false,
}

let currentStatus = FALLBACK
const listeners = new Set()
let currentLevels = { peak: 0, layers: [] }
const levelListeners = new Set()
let currentSetlist = null
const setlistListeners = new Set()
let lastImportResult = null
const importListeners = new Set()

if (typeof window !== 'undefined') {
  window.stagEasyEvent = (event) => {
    if (event?.type === 'status') {
      currentStatus = { ...FALLBACK, ...event }
      listeners.forEach((listener) => listener(currentStatus))
    }
  }
  window.stagEasyLevels = (event) => {
    currentLevels = { ...currentLevels, ...event }
    levelListeners.forEach((listener) => listener(currentLevels))
  }
  window.stagEasySetlist = (event) => {
    currentSetlist = event
    setlistListeners.forEach((listener) => listener(currentSetlist))
  }
  window.stagEasyImportResult = (event) => {
    lastImportResult = event
    importListeners.forEach((listener) => listener(lastImportResult))
  }
}

// Real status pushed by the native shell; falls back to mock values in a browser.
export function useNativeStatus() {
  const [status, setStatus] = useState(currentStatus)
  useEffect(() => {
    listeners.add(setStatus)
    setStatus(currentStatus)
    if (nativeAvailable) native.requestStatus()
    return () => listeners.delete(setStatus)
  }, [])
  return status
}

// Fast meter levels, pushed by the native shell about 20 times a second.
export function useNativeLevels() {
  const [levels, setLevels] = useState(currentLevels)
  useEffect(() => {
    levelListeners.add(setLevels)
    setLevels(currentLevels)
    return () => levelListeners.delete(setLevels)
  }, [])
  return levels
}

// Active setlist snapshot, pushed on load, import and music navigation.
export function useNativeSetlist() {
  const [setlist, setSetlist] = useState(currentSetlist)
  useEffect(() => {
    setlistListeners.add(setSetlist)
    setSetlist(currentSetlist)
    if (nativeAvailable) native.setlistSnapshot()
    return () => setlistListeners.delete(setSetlist)
  }, [])
  return setlist
}

// Last preview/import answer from the native parser.
export function useImportResult() {
  const [result, setResult] = useState(lastImportResult)
  useEffect(() => {
    importListeners.add(setResult)
    setResult(lastImportResult)
    return () => importListeners.delete(setResult)
  }, [])
  return result
}
