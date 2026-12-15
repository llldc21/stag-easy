import { useEffect, useRef, useState } from 'react'
import {
  makeGlobalPlugins,
  makeLayers,
  pluginsFromNative,
  preset,
  setlist,
  status,
} from '../data.js'
import { native, nativeAvailable, useNativeStatus } from '../native.js'
import {
  EngineBadge,
  Fader,
  KeyRange,
  Knob,
  Meter,
  MiniButton,
  PluginStack,
  PowerDot,
  useMeter,
} from '../ui.jsx'

function StripMeter({ active, seed }) {
  const level = useMeter(active, seed)
  return <Meter level={level} segments={24} className="h-full w-2.5" />
}

function MasterStrip() {
  const level = useMeter(true, 7)
  const live = useNativeStatus()
  const [plugins, setPlugins] = useState(makeGlobalPlugins)
  const synced = useRef(false)

  // One-time sync from the preset; after that the UI is the source of changes.
  useEffect(() => {
    if (synced.current || !Array.isArray(live.plugins) || live.plugins.length === 0) return
    synced.current = true
    setPlugins(pluginsFromNative(live.plugins))
  }, [live.plugins])

  const updatePlugins = (next) => {
    setPlugins(next)
    if (nativeAvailable) native.setPlugins(next)
  }

  return (
    <div className="flex min-w-[170px] flex-col rounded-xl border border-[#38bdf8]/25 bg-[#0a1420] p-3">
      <div className="mb-3 flex items-center justify-between">
        <span className="font-mono text-[10px] tracking-[0.14em] text-[#38bdf8]">MASTER</span>
        <span className="size-1.5 rounded-full bg-emerald-300 shadow-[0_0_8px_#34d399]" />
      </div>
      <PluginStack plugins={plugins} onChange={updatePlugins} compact />
      <div className="flex flex-1 items-stretch justify-center gap-5 pt-3">
        <Meter level={level} segments={24} className="w-3" />
        <Fader label="Volume master" value={82} onChange={() => {}} color="#38bdf8" />
      </div>
      <div className="mt-3 space-y-1 border-t border-white/8 pt-2 font-mono text-[9px] text-white/35">
        <div className="flex justify-between">
          <span>SAÍDA</span>
          <span className="text-white/70">-6.2 dB</span>
        </div>
        <div className="flex justify-between">
          <span>LAT</span>
          <span className="text-white/70">{status.latency}</span>
        </div>
        <div className="flex justify-between">
          <span>BUF</span>
          <span className="text-white/70">256</span>
        </div>
      </div>
    </div>
  )
}

function ChannelStrip({ layer, index, selected, onSelect, onChange }) {
  const set = (patch) => onChange({ ...layer, ...patch })
  const active = layer.on && !layer.muted
  return (
    <div
      onClick={() => onSelect(layer.id)}
      className={`flex min-w-[128px] flex-1 cursor-pointer flex-col rounded-xl border bg-[#0c131d] p-3 transition ${
        selected ? 'border-[#38bdf8]/50 ring-1 ring-[#38bdf8]/25' : 'border-[#1b2836] hover:border-[#2a3d50]'
      }`}
    >
      <div className="mb-2 flex items-center gap-1.5">
        <PowerDot on={layer.on} onToggle={() => set({ on: !layer.on })} />
        <span
          className={`truncate text-[11px] font-medium ${layer.on ? 'text-white/85' : 'text-white/30'}`}
        >
          {layer.name}
        </span>
      </div>
      <div className="mb-2 flex items-center justify-between">
        <EngineBadge engine={layer.engine} />
        <span className="font-mono text-[8px] text-white/25">{layer.voices}v</span>
      </div>

      <div className="mb-2 flex justify-center">
        <Knob
          label="Pan"
          value={layer.pan}
          min={-50}
          max={50}
          onChange={(v) => set({ pan: v })}
          unit=""
          color="#38bdf8"
          size={38}
          showValue={false}
        />
      </div>

      <div className="flex flex-1 items-stretch justify-center gap-3 py-1">
        <StripMeter active={active} seed={index + 2} />
        <Fader
          label={`Volume de ${layer.name}`}
          value={layer.volume}
          onChange={(v) => set({ volume: v })}
          color={layer.color}
        />
      </div>

      <div className="mt-1 text-center font-mono text-[10px] text-white/60">
        {layer.volume}
        <span className="text-white/25">%</span>
      </div>

      <div className="mt-2 flex justify-center gap-1">
        <MiniButton
          active={layer.muted}
          onClick={() => set({ muted: !layer.muted })}
          label={`Mudo em ${layer.name}`}
          activeClass="border-red-400 bg-red-400 text-black"
        >
          M
        </MiniButton>
        <MiniButton
          active={layer.solo}
          onClick={() => set({ solo: !layer.solo })}
          label={`Solo em ${layer.name}`}
          activeClass="border-amber-300 bg-amber-300 text-black"
        >
          S
        </MiniButton>
      </div>

      <div className="mt-2.5 border-t border-white/8 pt-2">
        <KeyRange low={layer.low} high={layer.high} />
      </div>
    </div>
  )
}

export default function Console() {
  const [layers, setLayers] = useState(makeLayers)
  const [selectedId, setSelectedId] = useState('piano')
  const [activeSet, setActiveSet] = useState(1)

  const update = (next) => setLayers((ls) => ls.map((l) => (l.id === next.id ? next : l)))

  return (
    <div className="flex h-screen min-h-[640px] flex-col bg-[#070b12] text-slate-200">
      <header className="flex shrink-0 items-center gap-6 border-b border-[#16222f] px-5 py-3">
        <div>
          <div className="font-mono text-[9px] tracking-[0.16em] text-[#38bdf8]/70">
            {preset.bank}
          </div>
          <h1 className="text-xl font-semibold tracking-tight">{setlist[activeSet].name}</h1>
        </div>

        <div className="flex min-w-0 flex-1 items-center gap-1.5 overflow-x-auto">
          {setlist.map((s, i) => (
            <button
              key={s.id}
              type="button"
              onClick={() => setActiveSet(i)}
              className={`shrink-0 rounded-md border px-2.5 py-1.5 text-left outline-none focus-visible:ring-2 focus-visible:ring-[#38bdf8] ${
                i === activeSet
                  ? 'border-[#38bdf8]/50 bg-[#38bdf8]/12 text-white'
                  : 'border-transparent text-white/35 hover:bg-white/5 hover:text-white/70'
              }`}
            >
              <span className="mr-1.5 font-mono text-[9px] opacity-60">{s.scene}</span>
              <span className="text-[11px]">{s.name}</span>
            </button>
          ))}
        </div>

        <div className="hidden shrink-0 items-center gap-4 font-mono text-[10px] text-white/35 lg:flex">
          <span>{preset.bpm} BPM</span>
          <span>{setlist[activeSet].key}</span>
          <span className="flex items-center gap-1.5">
            <span className="size-1.5 rounded-full bg-emerald-300" /> MIDI
          </span>
        </div>
      </header>

      <main className="flex min-h-0 flex-1 gap-3 overflow-x-auto p-4">
        {layers.map((layer, i) => (
          <ChannelStrip
            key={layer.id}
            layer={layer}
            index={i}
            selected={layer.id === selectedId}
            onSelect={setSelectedId}
            onChange={update}
          />
        ))}
        <MasterStrip />
      </main>

      <footer className="flex h-9 shrink-0 items-center justify-between border-t border-[#16222f] px-5 font-mono text-[9px] text-white/25">
        <span>{layers.length} camadas · {status.midiDevice}</span>
        <span>Arraste os faders · M/S por faixa · setlist no topo</span>
        <span>48 kHz · 256 samples</span>
      </footer>
    </div>
  )
}
