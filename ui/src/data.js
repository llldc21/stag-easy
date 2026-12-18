// Mock data for the StagEasy live-keyboard prototypes.
// Everything here is fake: no sampler engine, no MIDI, no audio.

const LAYERS = [
  {
    id: 'piano',
    name: 'Grand Piano',
    engine: 'SF2',
    source: 'Steinway Grand.sf2',
    color: 'var(--color-spot)',
    volume: 78,
    pan: -12,
    cutoff: 82,
    reverb: 24,
    attack: 0,
    on: true,
    muted: false,
    solo: false,
    low: 21,
    high: 108,
    voices: 6,
  },
  {
    id: 'pad',
    name: 'Warm Pad',
    engine: 'SF2',
    source: 'warm-pad.sf2',
    color: 'var(--color-spot)',
    volume: 56,
    pan: 8,
    cutoff: 48,
    reverb: 62,
    attack: 42,
    on: true,
    muted: false,
    solo: false,
    low: 36,
    high: 96,
    voices: 4,
  },
  {
    id: 'bass',
    name: 'Sub Bass',
    engine: 'WAV',
    source: 'sub-c2.wav',
    color: 'var(--color-signal)',
    volume: 44,
    pan: 0,
    cutoff: 70,
    reverb: 8,
    attack: 0,
    on: true,
    muted: false,
    solo: false,
    low: 21,
    high: 48,
    voices: 1,
  },
  {
    id: 'strings',
    name: 'Strings',
    engine: 'SF2',
    source: 'slow-strings.sf2',
    color: 'var(--color-signal)',
    volume: 62,
    pan: -24,
    cutoff: 66,
    reverb: 48,
    attack: 28,
    on: false,
    muted: false,
    solo: false,
    low: 28,
    high: 100,
    voices: 3,
  },
  {
    id: 'bell',
    name: 'Bell FX',
    engine: 'SF2',
    source: 'bell-fx.sf2',
    color: 'var(--color-coral)',
    volume: 34,
    pan: 20,
    cutoff: 90,
    reverb: 70,
    attack: 4,
    on: true,
    muted: false,
    solo: false,
    low: 60,
    high: 108,
    voices: 2,
  },
]

export const makeLayers = () =>
  LAYERS.map((layer, i) => ({
    velocityLow: 1,
    velocityHigh: 127,
    transpose: 0,
    release: 30,
    midiChannel: i + 1,
    ...layer,
  }))

export const setlist = [
  { id: 's1', name: 'Intro Pad', scene: '01', key: 'Dm' },
  { id: 's2', name: 'Piano Ballad', scene: '02', key: 'Bb' },
  { id: 's3', name: 'Big Chorus', scene: '03', key: 'F' },
  { id: 's4', name: 'Interlude', scene: '04', key: 'Gm' },
  { id: 's5', name: 'Finale', scene: '05', key: 'D' },
]

export const preset = {
  name: 'Piano Ballad',
  bank: 'Show 01 · Acústico',
  bpm: 92,
}

export const status = {
  latency: '5.3 ms',
  buffer: '256 samples',
  cpu: 18,
  midiDevice: 'Nord Stage 4',
}

// Global master insert chain. Scope is global until per-layer plugins exist.
export const makeGlobalPlugins = () => [
  {
    id: 'eq',
    name: 'Master EQ',
    format: 'INT',
    on: true,
    scope: 'global',
    params: [
      { label: 'Low', value: 52, unit: '%' },
      { label: 'Mid', value: 48, unit: '%' },
      { label: 'High', value: 55, unit: '%' },
    ],
  },
  {
    id: 'comp',
    name: 'Bus Comp',
    format: 'INT',
    on: false,
    scope: 'global',
    params: [
      { label: 'Thresh', value: 62, unit: '%' },
      { label: 'Ratio', value: 40, unit: '%' },
      { label: 'Makeup', value: 18, unit: '%' },
    ],
  },
  {
    id: 'limit',
    name: 'Limiter',
    format: 'INT',
    on: true,
    scope: 'global',
    params: [
      { label: 'Ceiling', value: 94, unit: '%' },
      { label: 'Release', value: 35, unit: '%' },
    ],
  },
]

// Merge the engine's plugin state (normalized 0..1) into the Rack defaults, so
// labels and units stay in the UI and values come from the preset.
export const pluginsFromNative = (incoming) => {
  const defaults = makeGlobalPlugins()
  if (!Array.isArray(incoming) || incoming.length === 0) return defaults
  return defaults.map((plugin) => {
    const live = incoming.find((entry) => entry.id === plugin.id)
    if (!live) return plugin
    return {
      ...plugin,
      on: Boolean(live.on),
      params: plugin.params.map((param, index) => ({
        ...param,
        value: Math.round((live.params?.[index] ?? param.value / 100) * 100),
      })),
    }
  })
}
