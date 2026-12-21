import { useEffect, useMemo, useRef, useState } from 'react'
import { makeGlobalPlugins, makeLayers, pluginsFromNative, preset, setlist, status } from '../data.js'
import { native, nativeAvailable, useNativeLevels, useNativeSetlist, useNativeStatus } from '../native.js'
import ImportPanel from '../ImportPanel.jsx'
import {
  EngineBadge,
  Fader,
  KeyRange,
  Knob,
  Meter,
  MiniButton,
  PluginStack,
  PowerDot,
  clamp,
  useSmoothedLevel,
} from '../ui.jsx'

function LayerMeter({ index, active, className = '' }) {
  const levels = useNativeLevels()
  const raw = active ? (levels.layers?.[index] ?? 0) * 100 : 0
  const level = useSmoothedLevel(raw)
  return <Meter level={level} className={className} />
}

function useMasterLevel() {
  const { peak } = useNativeLevels()
  return useSmoothedLevel((peak ?? 0) * 100)
}

function MasterMeter() {
  const level = useMasterLevel()
  return (
    <div className="flex items-center gap-2" data-testid="master-meter">
      <span className="font-mono text-[9px] tracking-wider text-white/35">MASTER</span>
      <div className="flex h-3 items-center gap-[2px]" aria-hidden="true">
        {Array.from({ length: 22 }).map((_, i) => {
          const threshold = (i / 22) * 100
          const on = level > threshold
          const color = i > 18 ? 'var(--color-coral)' : i > 14 ? 'var(--color-spot)' : 'var(--color-signal)'
          return (
            <div
              key={i}
              className="h-full w-1 rounded-[1px]"
              style={{ background: on ? color : 'var(--color-line)' }}
            />
          )
        })}
      </div>
    </div>
  )
}

function MasterStripMeter({ className = '' }) {
  const level = useMasterLevel()
  return <Meter level={level} segments={24} className={className} />
}

const TIMBRES = [
  { group: 'SF2', items: ['Steinway Grand.sf2', 'Slow Strings.sf2', 'EP Mark I.sf2'] },
  { group: 'WAV', items: ['sub-c2.wav'] },
]

const PALETTE = ['var(--color-spot)', 'var(--color-spot)', 'var(--color-signal)', 'var(--color-signal)', 'var(--color-coral)', 'var(--color-spot)', 'var(--color-signal)', 'var(--color-spot)']

// One layer pushed by the native engine, in the shape the Rack already uses.
const fromNative = (layer, index) => ({
  id: layer.id || `layer-${index + 1}`,
  name: layer.name || `Camada ${index + 1}`,
  engine: layer.engine || 'SF2',
  source: layer.source || 'sem timbre',
  color: layer.color || PALETTE[index % PALETTE.length],
  volume: Math.round((layer.volume ?? 0.8) * 100),
  pan: Math.round((layer.pan ?? 0) * 50),
  cutoff: Math.round((layer.cutoff ?? 1) * 100),
  reverb: Math.round((layer.reverb ?? 0) * 100),
  attack: Math.round((layer.attack ?? 0) * 100),
  velocity: Math.round((layer.velocity ?? 1) * 100),
  release: Math.round((layer.release ?? 0.1) * 100),
  on: layer.enabled !== false,
  muted: Boolean(layer.mute),
  solo: Boolean(layer.solo),
  low: layer.noteLow ?? 0,
  high: layer.noteHigh ?? 127,
  velocityLow: layer.velLow ?? 1,
  velocityHigh: layer.velHigh ?? 127,
  transpose: layer.transpose ?? 0,
  midiChannel: layer.midiChannel ?? -1,
  reverbAuId: layer.reverbAuId || '',
  reverbAuName: layer.reverbAuName || '',
  reverbAuBypassed: Boolean(layer.reverbAuBypassed),
  voices: 0,
})

// Rack field -> engine parameter, with the Rack's display range converted.
const PARAMS = [
  ['on', 'enabled', (v) => (v ? 1 : 0)],
  ['muted', 'mute', (v) => (v ? 1 : 0)],
  ['solo', 'solo', (v) => (v ? 1 : 0)],
  ['volume', 'volume', (v) => v / 100],
  ['pan', 'pan', (v) => v / 50],
  ['cutoff', 'cutoff', (v) => v / 100],
  ['reverb', 'reverb', (v) => v / 100],
  ['attack', 'attack', (v) => v / 100],
  ['velocity', 'velocity', (v) => v / 100],
  ['release', 'release', (v) => v / 100],
  ['low', 'noteLow', (v) => v],
  ['high', 'noteHigh', (v) => v],
  ['velocityLow', 'velLow', (v) => v],
  ['velocityHigh', 'velHigh', (v) => v],
  ['transpose', 'transpose', (v) => v],
  ['midiChannel', 'midiChannel', (v) => v],
]

const channelLabel = (channel) => (channel < 0 ? 'Omni' : channel + 1)

function TopBar({ active, onPrev, onNext, onImport, snapshot }) {
  const live = useNativeStatus()
  const entries = snapshot?.entries?.length ? snapshot.entries : setlist
  const index = snapshot?.entries?.length
    ? Math.min(snapshot.index ?? 0, entries.length - 1)
    : active % entries.length
  const current = entries[index]
  const presetName = live.preset || preset.name
  return (
    <header className="flex h-14 shrink-0 items-center gap-5 border-b border-white/8 bg-surface px-4">
      <div className="flex items-center gap-2.5">
        <div className="flex items-end gap-0.5">
          {[9, 14, 6, 11].map((h, i) => (
            <div key={i} className="w-[3px] rounded-sm bg-spot" style={{ height: h }} />
          ))}
        </div>
        <span className="text-[13px] font-display font-semibold tracking-tight">StagEasy</span>
      </div>

      <div className="h-6 w-px bg-white/10" />

      <div className="flex min-w-0 items-center gap-2">
        <button
          type="button"
          onClick={onPrev}
          aria-label="Preset anterior"
          className="grid size-6 place-items-center rounded border border-white/10 text-white/40 outline-none hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
        >
          ‹
        </button>
        <div className="min-w-0">
          <div className="flex items-center gap-1.5 truncate text-[13px] font-medium">
            <span className="truncate">{presetName}</span>
            {live.dirty && (
              <span
                title="Alterações não salvas"
                aria-label="Alterações não salvas"
                className="size-1.5 shrink-0 rounded-full bg-spot"
              />
            )}
          </div>
          <div className="truncate font-mono text-[9px] text-white/35">
            {current.name} · {preset.bank} · {current.key} · {preset.bpm} BPM
            <span aria-live="polite">
              {snapshot?.message ? ` · ${snapshot.message}` : ''}
            </span>
          </div>
        </div>
        <button
          type="button"
          onClick={onNext}
          aria-label="Próximo preset"
          className="grid size-6 place-items-center rounded border border-white/10 text-white/40 outline-none hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
        >
          ›
        </button>
      </div>

      <div className="ml-auto flex items-center gap-5">
        <button
          type="button"
          onClick={onImport}
          className="flex items-center gap-1.5 rounded-md border border-white/12 px-2 py-1 font-mono text-[9px] text-white/55 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
        >
          Importar cifra
        </button>
        <button
          type="button"
          onClick={() => (live.recording ? native.recordStop() : native.recordStart())}
          aria-pressed={Boolean(live.recording)}
          aria-label={live.recording ? 'Parar gravação MIDI' : 'Gravar MIDI'}
          className={`flex items-center gap-1.5 rounded-md border px-2 py-1 font-mono text-[9px] outline-none focus-visible:ring-2 focus-visible:ring-white/50 ${
            live.recording
              ? 'border-coral/60 bg-coral/15 text-coral'
              : 'border-white/12 text-white/45 hover:border-white/25 hover:text-white'
          }`}
        >
          <span
            className={`size-2 rounded-full bg-coral ${live.recording ? 'animate-pulse' : 'opacity-45'}`}
          />
          {live.recording ? `STOP ${live.recorded ?? 0}` : 'REC'}
        </button>
        <div className="flex items-center gap-1.5">
          <span className="size-1.5 rounded-full bg-signal shadow-[0_0_6px_var(--color-signal)]" />
          <span className="font-mono text-[9px] text-white/40">MIDI</span>
        </div>
        <div className="hidden items-center gap-4 font-mono text-[10px] text-white/40 lg:flex">
          <span>
            <span className="text-white/70">{live.latency}</span> latência
          </span>
          <span>{live.buffer}</span>
          <span className="max-w-40 truncate">{live.midi}</span>
        </div>
        <MasterMeter />
      </div>
    </header>
  )
}

const PADS = [
  ['Kick', 36],
  ['Snare', 38],
  ['Clap', 39],
  ['Hat C', 42],
  ['Hat O', 46],
  ['Perc', 69],
]

const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']
const FLAT_NAMES = { 'C#': 'Db', 'D#': 'Eb', 'F#': 'Gb', 'G#': 'Ab', 'A#': 'Bb' }

const CONTINUOUS_PADS = [
  ...NOTE_NAMES.map((label, i) => ({
    label,
    flat: FLAT_NAMES[label] ?? null,
    note: 36 + i,
    color: FLAT_NAMES[label] ? 'var(--color-spot)' : 'var(--color-signal)',
  })),
  { label: 'Noise', flat: null, note: null, color: 'var(--color-coral)' },
]

const PAD_BASE =
  'relative flex flex-col justify-between rounded-md border border-white/10 bg-gradient-to-b from-white/[.055] to-white/[.015] p-1.5 text-left outline-none transition-colors hover:border-white/20 hover:from-white/[.09] focus-visible:ring-2 focus-visible:ring-white/50'

function ContinuousPad({ label, flat, note, color, active, onToggle }) {
  return (
    <button
      type="button"
      aria-pressed={active}
      aria-label={`Pad contínuo ${label}${flat ? ` (${flat})` : ''}${
        note ? `, nota MIDI ${note}` : ''
      }. Clique para ${active ? 'desligar' : 'ligar'}.`}
      onClick={onToggle}
      className={`${PAD_BASE} aspect-square`}
      style={
        active
          ? { borderColor: `${color}99`, background: `${color}1f`, boxShadow: `0 0 18px ${color}33` }
          : undefined
      }
    >
      <span
        aria-hidden="true"
        className={`pointer-events-none absolute inset-0 rounded-md ${active ? 'pad-sustain' : 'opacity-0'}`}
        style={{ background: color }}
      />
      <span className="relative flex items-baseline gap-1 truncate text-[10px] font-medium text-white/70">
        {label}
        {flat && <span className="font-mono text-[7px] text-white/30">{flat}</span>}
      </span>
      <span className="relative flex items-center justify-between font-mono text-[8px] text-white/25">
        <span>{note ?? 'FX'}</span>
        <span
          className="size-1.5 rounded-full"
          style={{ background: active ? color : 'var(--color-line-strong)', boxShadow: active ? `0 0 6px ${color}` : undefined }}
        />
      </span>
    </button>
  )
}

function PadVolume({ label, value, onChange, color, inputRef }) {
  return (
    <div className="flex items-center gap-2 px-3 pb-2">
      <span className="w-6 shrink-0 font-mono text-[8px] tracking-[0.12em] text-white/30">VOL</span>
      <Fader
        label={label}
        value={value}
        onChange={onChange}
        color={color}
        orientation="horizontal"
        inputRef={inputRef}
      />
      <span className="w-7 shrink-0 text-right font-mono text-[8px] text-white/40">{value}%</span>
    </div>
  )
}

function DrumPad({ label, note, timbre, onHit }) {
  const [flash, setFlash] = useState(0)
  const [menuOpen, setMenuOpen] = useState(false)
  const [pressing, setPressing] = useState(false)
  const buttonRef = useRef(null)
  const menuRef = useRef(null)
  const timer = useRef(null)
  const origin = useRef(null)
  const touchHit = useRef(false)
  const touchPress = useRef(false)

  const clearPress = () => {
    if (timer.current) {
      clearTimeout(timer.current)
      timer.current = null
    }
    origin.current = null
    setPressing(false)
  }

  const closeMenu = (focus = true) => {
    setMenuOpen(false)
    if (focus) requestAnimationFrame(() => buttonRef.current?.focus())
  }

  const openMenu = () => {
    clearPress()
    setMenuOpen(true)
    navigator.vibrate?.(10)
  }

  useEffect(() => {
    if (!menuOpen) return
    menuRef.current?.querySelector('[role="menuitem"]:not([disabled])')?.focus()
  }, [menuOpen])

  useEffect(() => {
    if (!menuOpen) return
    const onPointer = (event) => {
      if (menuRef.current?.contains(event.target)) return
      if (buttonRef.current?.contains(event.target)) return
      closeMenu(false)
    }
    document.addEventListener('pointerdown', onPointer)
    return () => document.removeEventListener('pointerdown', onPointer)
  }, [menuOpen])

  useEffect(() => {
    if (!pressing) return
    const cancel = () => clearPress()
    window.addEventListener('scroll', cancel, true)
    document.addEventListener('visibilitychange', cancel)
    return () => {
      window.removeEventListener('scroll', cancel, true)
      document.removeEventListener('visibilitychange', cancel)
    }
  }, [pressing])

  const hit = () => {
    setFlash((value) => value + 1)
    onHit()
  }

  const onPointerDown = (event) => {
    if (event.pointerType === 'mouse') {
      touchPress.current = false
      return
    }
    touchPress.current = true
    touchHit.current = true
    hit()
    origin.current = { x: event.clientX, y: event.clientY }
    setPressing(true)
    // 3 s hold opens the same menu as the right click.
    timer.current = setTimeout(() => {
      timer.current = null
      setPressing(false)
      setMenuOpen(true)
      navigator.vibrate?.(10)
    }, 3000)
  }

  const onPointerMove = (event) => {
    if (!origin.current) return
    if (Math.hypot(event.clientX - origin.current.x, event.clientY - origin.current.y) > 10) {
      clearPress()
    }
  }

  const onClick = () => {
    // A touch already played on pointerdown; the click after it is a duplicate.
    if (touchHit.current) {
      touchHit.current = false
      return
    }
    hit()
  }

  const onKeyDown = (event) => {
    if ((event.shiftKey && event.key === 'F10') || event.key === 'ContextMenu') {
      event.preventDefault()
      openMenu()
    } else if (event.key === 'Enter' || event.key === ' ') {
      event.preventDefault()
      hit()
    }
  }

  const onMenuKeyDown = (event) => {
    const items = [...(menuRef.current?.querySelectorAll('[role="menuitem"]:not([disabled])') ?? [])]
    if (items.length === 0) return
    const index = items.indexOf(document.activeElement)
    const focusAt = (i) => items[(i + items.length) % items.length].focus()
    if (event.key === 'Escape') {
      event.preventDefault()
      closeMenu()
    } else if (event.key === 'ArrowDown') {
      event.preventDefault()
      focusAt(index + 1)
    } else if (event.key === 'ArrowUp') {
      event.preventDefault()
      focusAt(index - 1)
    } else if (event.key === 'Home') {
      event.preventDefault()
      focusAt(0)
    } else if (event.key === 'End') {
      event.preventDefault()
      focusAt(items.length - 1)
    } else if (event.key === 'Tab') {
      event.preventDefault()
      focusAt(index + (event.shiftKey ? -1 : 1))
    }
  }

  const loaded = Boolean(timbre?.loaded)
  const name = timbre?.name ?? ''
  const stateLabel = loaded ? `timbre ${name}` : 'sem timbre'
  return (
    <div className="group relative min-w-0">
      <button
        ref={buttonRef}
        type="button"
        onClick={onClick}
        onPointerDown={onPointerDown}
        onPointerMove={onPointerMove}
        onPointerUp={clearPress}
        onPointerCancel={clearPress}
        onPointerLeave={clearPress}
        onContextMenu={(event) => {
          event.preventDefault()
          // A touch long press fires contextmenu early: the 3 s timer owns the
          // menu there. A mouse right click opens it at once.
          if (touchPress.current) return
          openMenu()
        }}
        onKeyDown={onKeyDown}
        aria-haspopup="menu"
        aria-expanded={menuOpen}
        aria-label={`Pad ${label}, nota ${note}, ${stateLabel}`}
        className={`${PAD_BASE} aspect-square w-full touch-none select-none [-webkit-touch-callout:none] active:border-spot/50 active:from-spot/25`}
      >
        <span
          key={flash}
          aria-hidden="true"
          className={`pointer-events-none absolute inset-0 rounded-md bg-spot ${
            flash ? 'pad-flash' : 'opacity-0'
          }`}
        />
        {pressing && (
          <span
            aria-hidden="true"
            className="pad-longpress pointer-events-none absolute inset-0 rounded-md"
          />
        )}
        <span className="relative truncate text-[10px] font-medium text-white/70">{label}</span>
        <span className="relative flex items-center justify-between font-mono text-[8px] text-white/25">
          <span>{note}</span>
          <span
            title={loaded ? `Timbre: ${name}` : 'Sem timbre'}
            aria-label={loaded ? `Timbre ${name}` : 'Sem timbre'}
            className={
              loaded
                ? 'max-w-10 truncate rounded bg-spot/20 px-1 text-spot'
                : 'rounded border border-dashed border-white/25 px-1 text-white/40'
            }
          >
            {loaded ? (name[0]?.toUpperCase() ?? '•') : '+'}
          </span>
        </span>
      </button>
      <button
        type="button"
        aria-haspopup="menu"
        aria-expanded={menuOpen}
        aria-label={`Opções do pad ${label}`}
        onClick={() => (menuOpen ? closeMenu() : openMenu())}
        className="pad-menu-button absolute top-1 right-1 z-20 grid place-items-center rounded border border-white/10 bg-surface/90 font-mono text-[10px] text-white/50 outline-none hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
      >
        ⋯
      </button>
      {menuOpen && (
        <div
          ref={menuRef}
          role="menu"
          aria-label={`Opções do pad ${label}`}
          onKeyDown={onMenuKeyDown}
          className="absolute inset-x-0 top-full z-40 mt-1 min-w-40 rounded-md border border-white/12 bg-surface p-1 shadow-[0_12px_40px_rgba(0,0,0,.6)]"
        >
          <p className="truncate px-2 py-1 font-mono text-[8px] tracking-wider text-white/35 uppercase">
            {loaded ? name : 'Sem timbre'}
          </p>
          <button
            type="button"
            role="menuitem"
            onClick={() => {
              native.loadPadTimbre(note)
              closeMenu(false)
            }}
            className="w-full rounded px-2 py-1.5 text-left text-[10px] text-white/70 outline-none hover:bg-white/5 focus-visible:bg-white/10"
          >
            Carregar timbre…
          </button>
          <button
            type="button"
            role="menuitem"
            disabled={!loaded}
            onClick={() => {
              native.removePadTimbre(note)
              closeMenu(false)
            }}
            className="w-full rounded px-2 py-1.5 text-left text-[10px] text-white/70 outline-none hover:bg-white/5 focus-visible:bg-white/10 disabled:cursor-not-allowed disabled:text-white/20"
          >
            Remover timbre
          </button>
        </div>
      )}
    </div>
  )
}

function Drumpad() {
  const [activePad, setActivePad] = useState(null)
  const live = useNativeStatus()
  const [drumVolume, setDrumVolume] = useState(() => Math.round((live.drumVolume ?? 1) * 100))
  const [continuousVolume, setContinuousVolume] = useState(() =>
    Math.round((live.continuousVolume ?? 1) * 100),
  )
  const drumVolumeRef = useRef(null)
  const continuousVolumeRef = useRef(null)
  const padTimbres = live.drumPads ?? []

  // The engine owns the saved value. Do not fight the user while a slider has focus.
  useEffect(() => {
    if (document.activeElement !== drumVolumeRef.current) {
      setDrumVolume(Math.round((live.drumVolume ?? 1) * 100))
    }
  }, [live.drumVolume])
  useEffect(() => {
    if (document.activeElement !== continuousVolumeRef.current) {
      setContinuousVolume(Math.round((live.continuousVolume ?? 1) * 100))
    }
  }, [live.continuousVolume])

  const changePadVolume = (pad, setValue, value) => {
    setValue(value)
    native.padVolume(pad, value)
  }

  // Continuous pads are monophonic: at most one active, and the previous
  // note is released before the next one starts.
  const toggleContinuous = (pad) => {
    if (activePad === pad.label) {
      setActivePad(null)
      if (pad.note != null) native.noteOff(pad.note, false, true)
      return
    }
    const previous = CONTINUOUS_PADS.find((entry) => entry.label === activePad)
    if (previous?.note != null) native.noteOff(previous.note, false, true)
    setActivePad(pad.label)
    if (pad.note != null) native.noteOn(pad.note, 100, false, true)
  }

  return (
    <aside className="flex min-h-0 flex-col border-r border-white/8 bg-ink">
      <div className="flex items-center justify-between px-3 pt-3 pb-2">
        <h2 className="font-mono text-[10px] tracking-[0.14em] text-white/40">DRUMPAD</h2>
        <span className="font-mono text-[8px] text-white/30">VOL {drumVolume}%</span>
      </div>
      <PadVolume
        label="Volume do drumpad"
        value={drumVolume}
        onChange={(value) => changePadVolume('drum', setDrumVolume, value)}
        color="var(--color-spot)"
        inputRef={drumVolumeRef}
      />
      <div className="grid grid-cols-3 gap-1.5 px-3 pb-3">
        {PADS.map(([label, note]) => (
          <DrumPad
            key={label}
            label={label}
            note={note}
            timbre={padTimbres.find((pad) => pad.note === note)}
            onHit={() => native.noteOn(note, 112, true)}
          />
        ))}
      </div>

      <div className="flex items-center justify-between border-t border-white/8 px-3 pt-3 pb-2">
        <h2 className="font-mono text-[10px] tracking-[0.14em] text-white/40">CONTÍNUOS</h2>
        <button
          type="button"
          onClick={() => native.loadPadTimbre('continuous')}
          title="Carregar timbre dos pads contínuos"
          className="max-w-24 truncate rounded border border-white/12 px-1.5 py-0.5 font-mono text-[8px] text-white/40 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
        >
          {live.continuousTimbre || 'camadas'} · carregar
        </button>
      </div>
      <PadVolume
        label="Volume dos pads contínuos"
        value={continuousVolume}
        onChange={(value) => changePadVolume('continuous', setContinuousVolume, value)}
        color="var(--color-signal)"
        inputRef={continuousVolumeRef}
      />
      <div className="grid grid-cols-3 gap-1.5 px-3 pb-3">
        {CONTINUOUS_PADS.map((pad) => (
          <ContinuousPad
            key={pad.label}
            {...pad}
            active={activePad === pad.label}
            onToggle={() => toggleContinuous(pad)}
          />
        ))}
      </div>

      <div className="mt-auto space-y-2 border-t border-white/8 px-3 py-2.5">
        <p className="font-mono text-[9px] leading-relaxed text-white/25">
          Clique para tocar · contínuos ligam e desligam
        </p>
      </div>
    </aside>
  )
}

function LayerRow({ layer, index, selected, onSelect, onChange, onDetails, onRemove }) {
  const set = (patch) => onChange({ ...layer, ...patch })
  const active = layer.on && !layer.muted

  return (
    <div
      onClick={() => onSelect(layer.id)}
      className={`group relative grid cursor-pointer grid-cols-[auto_minmax(0,1fr)_auto_34px_auto_auto] items-center gap-x-4 rounded-lg border px-3 py-2.5 ${
        selected
          ? 'border-spot/35 bg-spot/[.05]'
          : 'border-white/6 bg-white/[.02] hover:border-white/15 hover:bg-white/[.04]'
      }`}
    >
      <div
        className="absolute inset-y-2 left-0 w-0.5 rounded-full"
        style={{ background: selected ? layer.color : 'transparent' }}
      />
      <PowerDot on={layer.on} onToggle={() => set({ on: !layer.on })} />

      <div className="min-w-0">
        <div className="flex items-center gap-1.5">
          <span
            className={`truncate text-[12px] font-medium ${layer.on ? 'text-white/90' : 'text-white/35'}`}
          >
            {layer.name}
          </span>
          <EngineBadge engine={layer.engine} />
        </div>
        <div className="mt-0.5 truncate font-mono text-[9px] text-white/30">{layer.source}</div>
        <div className="mt-1.5 w-full max-w-48">
          <KeyRange low={layer.low} high={layer.high} />
        </div>
      </div>

      <div className="flex items-center gap-2.5 rounded-md border border-white/6 bg-black/20 px-2 py-1">
        <Knob
          label="Corte"
          value={layer.cutoff}
          onChange={(v) => set({ cutoff: v })}
          color={layer.color}
          size={34}
          showValue={false}
        />
        <Knob
          label="Reverb"
          value={layer.reverb}
          onChange={(v) => set({ reverb: v })}
          color={layer.color}
          size={34}
          showValue={false}
        />
        <Knob
          label="Ataque"
          value={layer.attack}
          onChange={(v) => set({ attack: v })}
          color={layer.color}
          size={34}
          showValue={false}
        />
        <Knob
          label="Vel"
          value={layer.velocity}
          onChange={(v) => set({ velocity: v })}
          color={layer.color}
          size={34}
          showValue={false}
        />
      </div>
      <Fader
        label={`Volume de ${layer.name}`}
        value={layer.volume}
        onChange={(v) => set({ volume: v })}
        color={layer.color}
        height={44}
      />

      <div className="flex items-center gap-1.5">
        <LayerMeter index={index} active={active} className="h-9 w-1.5" />
        <div className="flex flex-col gap-1">
          <MiniButton
            active={layer.muted}
            onClick={() => set({ muted: !layer.muted })}
            label={`Mudo em ${layer.name}`}
            activeClass="border-coral bg-coral text-black"
          >
            M
          </MiniButton>
          <MiniButton
            active={layer.solo}
            onClick={() => set({ solo: !layer.solo })}
            label={`Solo em ${layer.name}`}
            activeClass="border-spot bg-spot text-black"
          >
            S
          </MiniButton>
        </div>
      </div>

      <div className="flex items-center gap-1">
        <button
          type="button"
          onClick={(e) => {
            e.stopPropagation()
            onRemove(layer.id)
          }}
          aria-label={`Remover ${layer.name}`}
          title={`Remover ${layer.name}`}
          className="grid size-7 place-items-center rounded-md border border-white/10 text-[13px] text-white/30 outline-none hover:border-coral/40 hover:text-coral focus-visible:ring-2 focus-visible:ring-white/50"
        >
          ×
        </button>
        <button
          type="button"
          onClick={(e) => {
            e.stopPropagation()
            onDetails(layer.id)
          }}
          aria-label={`Mais configurações de ${layer.name}`}
          className="grid size-7 place-items-center rounded-md border border-white/10 text-[13px] text-white/40 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
        >
          ⋯
        </button>
      </div>
    </div>
  )
}

function LayerStack({ layers, selectedId, onSelect, onChange, onAdd, onRemove, onDetails }) {
  return (
    <section className="flex min-h-0 min-w-0 flex-col bg-ink">
      <div className="flex items-center justify-between px-4 pt-3 pb-2">
        <div className="flex items-baseline gap-2">
          <h2 className="font-mono text-[10px] tracking-[0.14em] text-white/40">CAMADAS</h2>
          <span className="font-mono text-[9px] text-white/25">{layers.length}/8</span>
        </div>
        <button
          type="button"
          onClick={onAdd}
          disabled={layers.length >= 8}
          className="rounded-md border border-white/12 px-2.5 py-1 text-[10px] text-white/60 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50 disabled:cursor-not-allowed disabled:opacity-30"
        >
          + Camada
        </button>
      </div>

      <div className="flex min-h-0 flex-1 flex-col gap-1.5 overflow-y-auto px-4 pb-4">
        {layers.map((layer, i) => (
          <LayerRow
            key={layer.id}
            layer={layer}
            index={i}
            selected={layer.id === selectedId}
            onSelect={onSelect}
            onChange={(next) => onChange(next)}
            onDetails={onDetails}
            onRemove={onRemove}
          />
        ))}
        {layers.length < 8 && (
          <button
            type="button"
            onClick={onAdd}
            className="grid h-14 shrink-0 place-items-center rounded-lg border border-dashed border-white/10 text-[11px] text-white/25 outline-none hover:border-white/25 hover:text-white/50 focus-visible:ring-2 focus-visible:ring-white/40"
          >
            Slot vazio · adicionar camada
          </button>
        )}
      </div>
    </section>
  )
}

function AuSlots({ slots }) {
  const list = Array.isArray(slots) ? slots : []
  const action =
    'rounded border border-white/12 px-1.5 py-0.5 text-[9px] text-white/55 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50 disabled:opacity-25'
  return (
    <section aria-label="Plugins AU externos" className="border-t border-white/8 px-4 py-3">
      <div className="mb-2 flex items-center justify-between gap-2">
        <span className="font-mono text-[9px] tracking-[0.14em] text-white/35">
          AU INSERT {list.length > 0 ? `· ${list.length}` : ''}
        </span>
        <button
          type="button"
          disabled={list.length >= 4}
          onClick={() => native.pickPlugin()}
          className={action}
        >
          Adicionar AU
        </button>
      </div>
      {list.length === 0 && (
        <p className="text-[10px] leading-relaxed text-white/30">
          Nenhum AU. O insert processa antes dos efeitos internos.
        </p>
      )}
      <div className="flex flex-col gap-1.5">
        {list.map((au, index) => (
          <div key={`${au.id}-${index}`} className="rounded-md border border-white/6 bg-white/[.02] p-1.5">
            <div className="flex items-center gap-1.5">
              <span
                aria-hidden="true"
                className={`size-1.5 shrink-0 rounded-full ${
                  au.bypassed ? 'bg-white/25' : 'bg-signal shadow-[0_0_6px_var(--color-signal)]'
                }`}
              />
              <span className="min-w-0 flex-1 truncate text-[10px] text-white/70">
                {au.name || au.id}
              </span>
              <span className="shrink-0 font-mono text-[8px] text-white/25">
                {au.bypassed ? 'BYPASS' : 'ATIVO'}
              </span>
            </div>
            <div className="mt-1.5 flex flex-wrap gap-1">
              <button type="button" className={action} onClick={() => native.openPluginUi(index)}>
                UI
              </button>
              <button
                type="button"
                className={action}
                aria-pressed={au.bypassed}
                onClick={() => native.setPluginBypass(index, !au.bypassed)}
              >
                {au.bypassed ? 'Ativar' : 'Bypass'}
              </button>
              <button
                type="button"
                className={action}
                disabled={index === 0}
                aria-label="Mover AU para cima"
                onClick={() => native.movePlugin(index, -1)}
              >
                ↑
              </button>
              <button
                type="button"
                className={action}
                disabled={index === list.length - 1}
                aria-label="Mover AU para baixo"
                onClick={() => native.movePlugin(index, 1)}
              >
                ↓
              </button>
              <button
                type="button"
                className={`${action} hover:border-coral/40 hover:text-coral`}
                onClick={() => native.removePlugin(index)}
              >
                Remover
              </button>
            </div>
          </div>
        ))}
      </div>
    </section>
  )
}

function Inspector({ layer, plugins, onPluginsChange, onOpenDetails, onLoadTimbre, auSlots }) {
  const live = useNativeStatus()
  const [master, setMaster] = useState(80)
  const [lowCut, setLowCut] = useState(0)
  const [saved, setSaved] = useState(false)
  useEffect(() => {
    if (live.dirty) setSaved(false)
  }, [live.dirty])
  // A preset switch replaces the engine state: resync the local controls.
  useEffect(() => {
    setMaster(Math.round((live.masterVolume ?? 0.8) * 100))
    setLowCut(Math.round((live.lowCut ?? 0) * 100))
    setSaved(false)
  }, [live.presetId])
  if (!layer) return null
  const db = master > 0 ? (20 * Math.log10(master / 100)).toFixed(1) : '-∞'

  return (
    <aside className="flex min-h-0 flex-col border-l border-white/8 bg-ink">
      <div className="flex items-center gap-2 border-b border-white/8 px-3 py-2.5">
        <span className="size-2 rounded-full" style={{ background: layer.color }} />
        <div className="min-w-0">
          <div className="truncate text-[11px] font-medium">{layer.name}</div>
          <div className="truncate font-mono text-[9px] text-white/30">
            {layer.engine} · {layer.voices} vozes · MIDI {channelLabel(layer.midiChannel)}
          </div>
        </div>
      </div>

      <div className="px-4 py-3">
        <div className="mb-2 flex items-center justify-between font-mono text-[9px] text-white/35">
          <span>RANGE</span>
          <span>
            {layer.low}–{layer.high}
          </span>
        </div>
        <KeyRange low={layer.low} high={layer.high} />
        <div className="mt-2 flex justify-between font-mono text-[9px] text-white/25">
          <span>A0</span>
          <span>C8</span>
        </div>
        <div className="mt-3 grid grid-cols-2 gap-2 font-mono text-[9px] text-white/30">
          <span>VEL {layer.velocityLow}–{layer.velocityHigh}</span>
          <span className="text-right">TRANS {layer.transpose > 0 ? '+' : ''}{layer.transpose}</span>
        </div>
        <button
          type="button"
          onClick={onOpenDetails}
          className="mt-3 w-full rounded-md border border-white/12 px-2 py-1.5 text-[10px] text-white/60 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
        >
          Abrir detalhes da camada
        </button>
        <button
          type="button"
          onClick={onLoadTimbre}
          className="mt-1.5 w-full rounded-md border border-white/12 px-2 py-1.5 text-[10px] text-white/60 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
        >
          Carregar timbre nesta camada
        </button>
      </div>

      <AuSlots slots={auSlots} />

      <PluginStack plugins={plugins} onChange={onPluginsChange} />

      <div className="mt-auto border-t border-white/8 p-4">
        <div className="mb-2 flex items-center justify-between font-mono text-[9px] text-white/35">
          <span>MASTER</span>
          <span>{db} dB</span>
        </div>
        <div className="flex items-end gap-4">
          <Fader
            label="Volume master"
            value={master}
            onChange={(value) => {
              setMaster(value)
              native.setMaster(value)
            }}
            color="var(--color-spot)"
            height={72}
          />
          <MasterStripMeter className="h-[72px] w-2" />
          <Knob
            label="LowCut"
            value={lowCut}
            onChange={(value) => {
              setLowCut(value)
              native.setLowCut(value)
            }}
            color="var(--color-spot)"
            size={40}
            showValue={false}
          />
          <div className="ml-auto flex flex-col gap-1.5">
            <button
              type="button"
              onClick={() => {
                native.savePreset()
                setSaved(true)
              }}
              className="rounded-md bg-spot px-3 py-1.5 text-[10px] font-semibold text-black outline-none hover:brightness-110 focus-visible:ring-2 focus-visible:ring-white/60"
            >
              {saved && !live.dirty ? 'Preset salvo ✓' : 'Salvar preset'}
            </button>
            <span className="text-center font-mono text-[8px] text-white/20">⌘S · ⇧⌘S</span>
          </div>
        </div>
      </div>
    </aside>
  )
}

const DETAIL_KNOBS = [
  ['Corte', 'cutoff', 0, 100, '%'],
  ['Reverb', 'reverb', 0, 100, '%'],
  ['Ataque', 'attack', 0, 100, '%'],
  ['Release', 'release', 0, 100, '%'],
  ['Pan', 'pan', -50, 50, ''],
]

function LayerDetail({ layer, index, onChange, onClose }) {
  const [query, setQuery] = useState('')
  const set = (patch) => onChange({ ...layer, ...patch })

  useEffect(() => {
    const onKey = (e) => {
      if (e.key === 'Escape') onClose()
    }
    document.addEventListener('keydown', onKey)
    return () => document.removeEventListener('keydown', onKey)
  }, [onClose])

  const groups = useMemo(
    () =>
      TIMBRES.map((g) => ({
        ...g,
        items: g.items.filter((i) => i.toLowerCase().includes(query.toLowerCase())),
      })).filter((g) => g.items.length),
    [query],
  )

  const num = (key, min, max) => (e) => {
    const v = Number(e.target.value)
    if (Number.isNaN(v)) return
    set({ [key]: clamp(v, min, max) })
  }

  const field =
    'w-full rounded-md border border-white/10 bg-surface px-2 py-1.5 font-mono text-[11px] text-white/80 outline-none focus:border-spot/50'

  return (
    <div
      className="fixed inset-0 z-50 grid place-items-center bg-black/65 p-6 backdrop-blur-sm"
      onClick={onClose}
    >
      <div
        role="dialog"
        aria-modal="true"
        aria-labelledby="layer-detail-title"
        onClick={(e) => e.stopPropagation()}
        className="flex max-h-[86vh] w-full max-w-2xl flex-col overflow-hidden rounded-xl border border-white/12 bg-surface shadow-[0_24px_80px_rgba(0,0,0,.7)]"
      >
        <header className="flex items-center gap-3 border-b border-white/8 px-5 py-3">
          <span className="size-2.5 rounded-full" style={{ background: layer.color }} />
          <div className="min-w-0 flex-1">
            <input
              id="layer-detail-title"
              value={layer.name}
              onChange={(e) => set({ name: e.target.value })}
              aria-label="Nome da camada"
              className="w-full bg-transparent text-[13px] font-medium outline-none focus-visible:underline"
            />
            <div className="truncate font-mono text-[9px] text-white/30">{layer.source}</div>
          </div>
          <EngineBadge engine={layer.engine} />
          <button
            type="button"
            onClick={onClose}
            aria-label="Fechar detalhes"
            className="grid size-7 place-items-center rounded-md border border-white/10 text-[13px] text-white/50 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
          >
            ×
          </button>
        </header>

        <div className="min-h-0 flex-1 overflow-y-auto px-5 py-4">
          <section className="mb-5">
            <h3 className="mb-2 font-mono text-[9px] tracking-[0.14em] text-white/35">SOM</h3>
            <input
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              placeholder="Filtrar timbres…"
              className={field}
            />
            <div className="mt-2 grid max-h-36 grid-cols-2 gap-x-3 overflow-y-auto">
              {groups.map((g) => (
                <div key={g.group} className="mb-2">
                  <div className="px-1 py-0.5 font-mono text-[8px] tracking-wider text-white/25">
                    {g.group}
                  </div>
                  {g.items.map((item) => (
                    <button
                      key={item}
                      type="button"
                      onClick={() => set({ source: item, engine: item.endsWith('.wav') ? 'WAV' : 'SF2' })}
                      className={`flex w-full items-center gap-1.5 rounded px-1.5 py-1 text-left text-[10px] outline-none focus-visible:ring-2 focus-visible:ring-white/50 ${
                        layer.source === item
                          ? 'bg-spot/12 text-spot'
                          : 'text-white/55 hover:bg-white/5 hover:text-white/85'
                      }`}
                    >
                      <span className="size-1 shrink-0 rounded-full bg-current opacity-60" />
                      <span className="truncate">{item}</span>
                    </button>
                  ))}
                </div>
              ))}
              {!groups.length && (
                <p className="col-span-2 px-1 py-4 text-center text-[10px] text-white/30">
                  Nenhum timbre encontrado.
                </p>
              )}
            </div>
          </section>

          <section className="mb-5">
            <h3 className="mb-2 font-mono text-[9px] tracking-[0.14em] text-white/35">
              FAIXA E RESPOSTA
            </h3>
            <div className="grid grid-cols-3 gap-3">
              {[
                ['Nota mínima', 'low', 21, layer.high],
                ['Nota máxima', 'high', layer.low, 108],
                ['Velocity mínima', 'velocityLow', 1, layer.velocityHigh],
                ['Velocity máxima', 'velocityHigh', layer.velocityLow, 127],
                ['Transpose', 'transpose', -24, 24],
              ].map(([label, key, min, max]) => (
                <label key={key} className="block">
                  <span className="mb-1 block font-mono text-[8px] tracking-wider text-white/30 uppercase">
                    {label}
                  </span>
                  <input
                    type="number"
                    min={min}
                    max={max}
                    value={layer[key]}
                    onChange={num(key, min, max)}
                    className={field}
                  />
                </label>
              ))}
              <label className="block">
                <span className="mb-1 block font-mono text-[8px] tracking-wider text-white/30 uppercase">
                  Canal MIDI
                </span>
                <select
                  value={layer.midiChannel}
                  onChange={(e) => set({ midiChannel: Number(e.target.value) })}
                  className={field}
                >
                  <option value={-1}>Omni</option>
                  {Array.from({ length: 16 }).map((_, i) => (
                    <option key={i} value={i}>
                      {i + 1}
                    </option>
                  ))}
                </select>
              </label>
            </div>
            <div className="mt-3">
              <KeyRange low={layer.low} high={layer.high} />
              <div className="mt-1 flex justify-between font-mono text-[8px] text-white/25">
                <span>A0</span>
                <span>C8</span>
              </div>
            </div>
          </section>

          <section className="mb-5">
            <h3 className="mb-2 font-mono text-[9px] tracking-[0.14em] text-white/35">
              REVERB AU
            </h3>
            {layer.reverbAuId ? (
              <div className="rounded-lg border border-white/8 bg-white/[.02] p-2.5">
                <div className="flex items-center gap-2">
                  <span
                    aria-hidden="true"
                    className={`size-1.5 shrink-0 rounded-full ${
                      layer.reverbAuBypassed
                        ? 'bg-white/25'
                        : 'bg-signal shadow-[0_0_6px_var(--color-signal)]'
                    }`}
                  />
                  <span className="min-w-0 flex-1 truncate text-[11px] text-white/75">
                    {layer.reverbAuName || layer.reverbAuId}
                  </span>
                  <span className="font-mono text-[8px] text-white/25">
                    {layer.reverbAuBypassed ? 'BYPASS' : 'ATIVO'}
                  </span>
                </div>
                <div className="mt-2 flex flex-wrap gap-1.5">
                  <button
                    type="button"
                    className="rounded border border-white/12 px-1.5 py-0.5 text-[9px] text-white/55 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
                    onClick={() => native.openLayerPluginUi(index)}
                  >
                    Editar
                  </button>
                  <button
                    type="button"
                    aria-pressed={layer.reverbAuBypassed}
                    className="rounded border border-white/12 px-1.5 py-0.5 text-[9px] text-white/55 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
                    onClick={() =>
                      native.setLayerPluginBypass(index, !layer.reverbAuBypassed)
                    }
                  >
                    {layer.reverbAuBypassed ? 'Ativar' : 'Bypass'}
                  </button>
                  <button
                    type="button"
                    className="rounded border border-white/12 px-1.5 py-0.5 text-[9px] text-white/55 outline-none hover:border-coral/40 hover:text-coral focus-visible:ring-2 focus-visible:ring-white/50"
                    onClick={() => native.removeLayerPlugin(index)}
                  >
                    Remover
                  </button>
                  <button
                    type="button"
                    className="rounded border border-white/12 px-1.5 py-0.5 text-[9px] text-white/55 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
                    onClick={() => native.pickLayerPlugin(index)}
                  >
                    Substituir
                  </button>
                </div>
              </div>
            ) : (
              <div className="rounded-lg border border-white/8 bg-white/[.02] p-2.5">
                <p className="text-[10px] text-white/35">
                  Sem AU, usando o reverb do master.
                </p>
                <button
                  type="button"
                  className="mt-2 rounded border border-white/12 px-1.5 py-0.5 text-[9px] text-white/55 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
                  onClick={() => native.pickLayerPlugin(index)}
                >
                  Selecionar AU
                </button>
              </div>
            )}
          </section>

          <section>
            <h3 className="mb-2 font-mono text-[9px] tracking-[0.14em] text-white/35">
              ENVELOPE E MIX
            </h3>
            <div className="grid grid-cols-5 gap-2">
              {DETAIL_KNOBS.map(([label, key, min, max, unit]) => (
                <div
                  key={key}
                  className="flex justify-center rounded-lg border border-white/6 bg-white/[.02] py-2.5"
                >
                  <Knob
                    label={key === 'reverb' && layer.reverbAuId ? 'Reverb (mix)' : label}
                    value={layer[key]}
                    onChange={(v) => set({ [key]: v })}
                    min={min}
                    max={max}
                    unit={unit}
                    color={layer.color}
                    size={40}
                  />
                </div>
              ))}
            </div>
          </section>
        </div>

        <footer className="flex items-center justify-between border-t border-white/8 px-5 py-3">
          <span className="font-mono text-[9px] text-white/25">
            Alterações aplicadas na hora · Esc fecha
          </span>
          <button
            type="button"
            onClick={onClose}
            className="rounded-md bg-spot px-3 py-1.5 text-[10px] font-semibold text-black outline-none hover:brightness-110 focus-visible:ring-2 focus-visible:ring-white/60"
          >
            Concluído
          </button>
        </footer>
      </div>
    </div>
  )
}

export default function Rack() {
  const live = useNativeStatus()
  const setlistLive = useNativeSetlist()
  const [layers, setLayers] = useState(makeLayers)
  const [plugins, setPlugins] = useState(makeGlobalPlugins)
  const [auSlots, setAuSlots] = useState([])
  const [selectedId, setSelectedId] = useState('pad')
  const [detailId, setDetailId] = useState(null)
  const [activeSet, setActiveSet] = useState(1)
  const [importOpen, setImportOpen] = useState(false)
  const selected = layers.find((l) => l.id === selectedId)
  const detailLayer = layers.find((l) => l.id === detailId)
  const revision = useRef(-1)
  const pluginsPreset = useRef(null)
  const auRevision = useRef(-1)

  // The engine is the source of truth for the layer list. Re-sync only when
  // the structure changes (start, add layer, new timbre), not on every knob move.
  useEffect(() => {
    if (!nativeAvailable || !Array.isArray(live.layers) || live.layers.length === 0) return
    const rev = live.layersRevision ?? 0
    if (rev === revision.current) return
    revision.current = rev
    const mapped = live.layers.map(fromNative)
    setLayers(mapped)
    setSelectedId((current) => (mapped.some((l) => l.id === current) ? current : mapped[0].id))
  }, [live.layers, live.layersRevision])

  // The preset is the source of truth. Resync when the active preset changes,
  // so an effect edit cannot overwrite the new preset's plugin list.
  useEffect(() => {
    if (!Array.isArray(live.plugins)) return
    const key = live.presetId ?? live.preset ?? ''
    if (pluginsPreset.current === key) return
    pluginsPreset.current = key
    setPlugins(pluginsFromNative(live.plugins))
  }, [live.plugins, live.presetId, live.preset])

  // The AU list is owned by the engine: it changes on add, remove, reorder and
  // bypass, and every change bumps the revision.
  useEffect(() => {
    if (!Array.isArray(live.auSlots)) return
    const rev = live.auRevision ?? 0
    if (rev === auRevision.current) return
    auRevision.current = rev
    setAuSlots(live.auSlots)
  }, [live.auSlots, live.auRevision])

  const updatePlugins = (next) => {
    setPlugins(next)
    if (nativeAvailable) native.setPlugins(next)
  }

  const update = (next) => {
    const index = layers.findIndex((l) => l.id === next.id)
    const prev = index >= 0 ? layers[index] : null
    if (prev && nativeAvailable) {
      for (const [key, param, scale] of PARAMS) {
        if (prev[key] !== next[key]) native.layerParam(index, param, scale(next[key]))
      }
    }
    setLayers((ls) => ls.map((l) => (l.id === next.id ? next : l)))
  }

  const addLayer = () => {
    if (nativeAvailable) {
      native.layerAdd()
      return
    }
    setLayers((ls) => {
      if (ls.length >= 8) return ls
      const id = `layer-${ls.length + 1}`
      return [
        ...ls,
        {
          id,
          name: 'Nova camada',
          engine: 'SF2',
          source: 'selecione um timbre',
          color: 'var(--color-paper)',
          volume: 60,
          pan: 0,
          cutoff: 100,
          reverb: 20,
          attack: 0,
          on: true,
          muted: false,
          solo: false,
          low: 21,
          high: 108,
          voices: 0,
          velocityLow: 1,
          velocityHigh: 127,
          transpose: 0,
          release: 30,
          midiChannel: ls.length + 1,
        },
      ]
    })
  }

  const removeLayer = (id) => {
    const index = layers.findIndex((l) => l.id === id)
    if (index < 0 || layers.length <= 1) return
    if (nativeAvailable) {
      setDetailId((current) => (current === id ? null : current))
      native.layerRemove(index)
      return
    }
    const next = layers.filter((l) => l.id !== id)
    setLayers(next)
    setSelectedId((current) =>
      current === id ? next[Math.min(index, next.length - 1)].id : current,
    )
    setDetailId((current) => (current === id ? null : current))
  }

  return (
    <div className="flex h-screen min-h-[640px] flex-col bg-ink text-white/90">
      <TopBar
        active={activeSet}
        snapshot={setlistLive}
        onPrev={() => {
          if (setlistLive?.entries?.length && nativeAvailable) native.setlistPrev()
          else setActiveSet((i) => (i - 1 + setlist.length) % setlist.length)
        }}
        onNext={() => {
          if (setlistLive?.entries?.length && nativeAvailable) native.setlistNext()
          else setActiveSet((i) => (i + 1) % setlist.length)
        }}
        onImport={() => setImportOpen(true)}
      />
      <div className="grid min-h-0 flex-1 grid-cols-[210px_minmax(0,1fr)_260px]">
        <Drumpad />
        <LayerStack
          layers={layers}
          selectedId={selectedId}
          onSelect={setSelectedId}
          onChange={update}
          onAdd={addLayer}
          onRemove={removeLayer}
          onDetails={setDetailId}
        />
        <Inspector
          layer={selected}
          plugins={plugins}
          onPluginsChange={updatePlugins}
          auSlots={auSlots}
          onOpenDetails={() => setDetailId(selectedId)}
          onLoadTimbre={() =>
            native.loadTimbre(Math.max(0, layers.findIndex((l) => l.id === selectedId)))
          }
        />
      </div>
      <footer className="flex h-8 shrink-0 items-center justify-between border-t border-white/8 bg-surface px-4 font-mono text-[9px] text-white/30">
        <span>MIDI · {live.midi} · {live.sampleRate}</span>
        <span className="hidden md:inline">Arraste faders e knobs · setas para ajuste fino · ⋯ abre os detalhes</span>
        {live.lastRecording ? (
          <span className="max-w-56 truncate" title={live.lastRecording}>
            {live.lastRecording.split('/').pop()}
          </span>
        ) : null}
        <span>{live.buffer} · {live.latency}</span>
      </footer>
      {detailLayer && (
        <LayerDetail
          layer={detailLayer}
          index={layers.findIndex((l) => l.id === detailLayer.id)}
          onChange={update}
          onClose={() => setDetailId(null)}
        />
      )}
      <ImportPanel open={importOpen} onClose={() => setImportOpen(false)} />
    </div>
  )
}
