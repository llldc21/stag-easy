import { useEffect, useRef, useState } from 'react'
import { useNativeLevels } from './native.js'

export const clamp = (n, min, max) => Math.min(max, Math.max(min, n))

// Meter ballistics: jump up with the sound, fall back smoothly between pushes.
export function useSmoothedLevel(target) {
  const targetRef = useRef(target)
  targetRef.current = target
  const shownRef = useRef(0)
  const [shown, setShown] = useState(0)
  useEffect(() => {
    let frame = 0
    const tick = () => {
      const wanted = targetRef.current
      const current = shownRef.current
      const next = wanted >= current ? wanted : Math.max(wanted, current * 0.9)
      if (Math.abs(next - current) > 0.3) {
        shownRef.current = next
        setShown(next)
      }
      frame = requestAnimationFrame(tick)
    }
    frame = requestAnimationFrame(tick)
    return () => cancelAnimationFrame(frame)
  }, [])
  return shown
}

// Pointer drag shared by knobs and faders. dy up = increase, dx right = increase.
export function useDragValue(value, onChange, { min = 0, max = 100, sensitivity = 180 } = {}) {
  const start = useRef(null)
  return {
    onPointerDown(e) {
      e.currentTarget.setPointerCapture(e.pointerId)
      start.current = { x: e.clientX, y: e.clientY, value }
    },
    onPointerMove(e) {
      if (!start.current) return
      const dy = start.current.y - e.clientY
      const dx = e.clientX - start.current.x
      const delta = ((dy + dx) / sensitivity) * (max - min)
      onChange(clamp(Math.round(start.current.value + delta), min, max))
    },
    onPointerUp() {
      start.current = null
    },
  }
}

export function sliderKeyDown(value, onChange, min, max, step = 1) {
  return (e) => {
    const moves = {
      ArrowUp: step,
      ArrowRight: step,
      ArrowDown: -step,
      ArrowLeft: -step,
      PageUp: step * 10,
      PageDown: -step * 10,
    }
    if (e.key in moves) {
      e.preventDefault()
      onChange(clamp(value + moves[e.key], min, max))
    } else if (e.key === 'Home') {
      e.preventDefault()
      onChange(min)
    } else if (e.key === 'End') {
      e.preventDefault()
      onChange(max)
    }
  }
}

const R = 16
const C = 2 * Math.PI * R
const SPAN = 0.75 // 270 degrees

export function Knob({
  label,
  value,
  onChange,
  min = 0,
  max = 100,
  size = 44,
  color = 'var(--color-spot)',
  unit = '%',
  showValue = true,
}) {
  const drag = useDragValue(value, onChange, { min, max })
  const pct = (value - min) / (max - min)
  const angle = ((135 + pct * 270) * Math.PI) / 180
  const arc = (r1, r2) => ({
    x1: 20 + Math.cos(angle) * r1,
    y1: 20 + Math.sin(angle) * r1,
    x2: 20 + Math.cos(angle) * r2,
    y2: 20 + Math.sin(angle) * r2,
  })
  const line = arc(6, 12.5)

  return (
    <div className="no-select flex flex-col items-center gap-1">
      <div
        role="slider"
        tabIndex={0}
        aria-label={label}
        aria-valuemin={min}
        aria-valuemax={max}
        aria-valuenow={value}
        aria-valuetext={`${value}${unit}`}
        onKeyDown={sliderKeyDown(value, onChange, min, max)}
        className="cursor-ns-resize rounded-full outline-none focus-visible:ring-2 focus-visible:ring-white/60 focus-visible:ring-offset-2 focus-visible:ring-offset-ink"
        style={{ width: size, height: size }}
        {...drag}
      >
        <svg viewBox="0 0 40 40" width={size} height={size} aria-hidden="true">
          <circle
            cx="20"
            cy="20"
            r={R}
            fill="none"
            stroke="var(--color-line-strong)"
            strokeWidth="3"
            strokeLinecap="round"
            strokeDasharray={`${SPAN * C} ${C}`}
            transform="rotate(135 20 20)"
          />
          <circle
            cx="20"
            cy="20"
            r={R}
            fill="none"
            stroke={color}
            strokeWidth="3"
            strokeLinecap="round"
            strokeDasharray={`${pct * SPAN * C} ${C}`}
            transform="rotate(135 20 20)"
          />
          <circle cx="20" cy="20" r="13" fill="var(--color-surface)" />
          <line
            x1={line.x1}
            y1={line.y1}
            x2={line.x2}
            y2={line.y2}
            stroke={color}
            strokeWidth="2"
            strokeLinecap="round"
          />
        </svg>
      </div>
      <div className="text-[9px] font-medium tracking-[0.12em] text-white/40 uppercase">{label}</div>
      {showValue && (
        <div className="font-mono text-[10px] text-white/65">
          {value}
          {unit}
        </div>
      )}
    </div>
  )
}

export function Fader({
  value,
  onChange,
  color = 'var(--color-spot)',
  height = 96,
  label,
  orientation = 'vertical',
  inputRef,
}) {
  const drag = useDragValue(value, onChange, { min: 0, max: 100 })
  const horizontal = orientation === 'horizontal'
  return (
    <div
      ref={inputRef}
      role="slider"
      tabIndex={0}
      aria-label={label}
      aria-valuemin={0}
      aria-valuemax={100}
      aria-valuenow={value}
      onKeyDown={sliderKeyDown(value, onChange, 0, 100)}
      className={
        horizontal
          ? 'no-select relative h-7 w-full cursor-ew-resize rounded outline-none focus-visible:ring-2 focus-visible:ring-white/60'
          : `no-select relative w-7 cursor-ns-resize rounded outline-none focus-visible:ring-2 focus-visible:ring-white/60 ${height ? '' : 'self-stretch'}`
      }
      style={!horizontal && height ? { height } : undefined}
      {...drag}
    >
      {horizontal ? (
        <>
          <div className="absolute top-1/2 right-1 left-1 h-1 -translate-y-1/2 rounded-full bg-white/10" />
          <div
            className="absolute top-1/2 left-1 h-1 -translate-y-1/2 rounded-full"
            style={{ width: `calc(${value}% - 2px)`, background: color, opacity: 0.85 }}
          />
          <div
            className="absolute top-1/2 h-4 w-3.5 -translate-x-1/2 -translate-y-1/2 rounded-[3px] border border-white/25 bg-line shadow-[0_2px_6px_rgba(0,0,0,.6)]"
            style={{ left: `${value}%` }}
          >
            <div className="absolute top-1 bottom-1 left-1/2 w-px -translate-x-1/2 bg-white/40" />
          </div>
        </>
      ) : (
        <>
          <div className="absolute top-1 bottom-1 left-1/2 w-1 -translate-x-1/2 rounded-full bg-white/10" />
          <div
            className="absolute bottom-1 left-1/2 w-1 -translate-x-1/2 rounded-full"
            style={{ height: `calc(${value}% - 2px)`, background: color, opacity: 0.85 }}
          />
          <div
            className="absolute left-1/2 h-3.5 w-6 -translate-x-1/2 -translate-y-1/2 rounded-[3px] border border-white/25 bg-line shadow-[0_2px_6px_rgba(0,0,0,.6)]"
            style={{ bottom: `${value}%` }}
          >
            <div className="absolute top-1/2 right-1 left-1 h-px -translate-y-1/2 bg-white/40" />
          </div>
        </>
      )}
    </div>
  )
}

const METER_COLORS = ['var(--color-signal)', 'var(--color-signal)', 'var(--color-signal)', 'var(--color-signal)', 'var(--color-spot)', 'var(--color-spot)', 'var(--color-coral)']

export function Meter({ level, segments = 14, className = '' }) {
  return (
    <div className={`flex flex-col-reverse gap-[2px] ${className}`} aria-hidden="true">
      {Array.from({ length: segments }).map((_, i) => {
        const threshold = (i / segments) * 100
        const on = level > threshold
        const color = METER_COLORS[Math.min(METER_COLORS.length - 1, Math.floor((i / segments) * METER_COLORS.length))]
        return (
          <div
            key={i}
            className="w-full flex-1 rounded-[1px]"
            style={{ background: on ? color : 'var(--color-line)' }}
          />
        )
      })}
    </div>
  )
}

// Level meter fed by the real master output; it stays still when nothing plays.
export function useMeter(active = true, _seed = 1) {
  const { peak } = useNativeLevels()
  return useSmoothedLevel(active ? (peak ?? 0) * 100 : 0)
}

export function EngineBadge({ engine }) {
  const tone =
    engine === 'SF2'
      ? 'border-spot/25 bg-spot/10 text-spot'
      : 'border-signal/25 bg-signal/10 text-signal'
  return (
    <span className={`rounded border px-1 py-px font-mono text-[9px] leading-none ${tone}`}>
      {engine}
    </span>
  )
}

export function KeyRange({ low, high }) {
  const left = ((low - 21) / 87) * 100
  const width = ((high - low) / 87) * 100
  return (
    <div className="relative h-1.5 w-full overflow-hidden rounded-full bg-white/8" aria-hidden="true">
      {Array.from({ length: 14 }).map((_, i) => (
        <div key={i} className="absolute inset-y-0 w-px bg-black/40" style={{ left: `${(i / 14) * 100}%` }} />
      ))}
      <div
        className="absolute inset-y-0 rounded-full bg-white/45"
        style={{ left: `${left}%`, width: `${Math.max(width, 2)}%` }}
      />
    </div>
  )
}

export function PowerDot({ on, onToggle, label = 'Ativar camada' }) {
  return (
    <button
      type="button"
      aria-pressed={on}
      aria-label={label}
      onClick={onToggle}
      className={`grid size-5 place-items-center rounded-full border outline-none transition-colors focus-visible:ring-2 focus-visible:ring-white/60 ${
        on ? 'border-signal/50 bg-signal/15' : 'border-white/15 bg-white/5'
      }`}
    >
      <span className={`size-2 rounded-full ${on ? 'bg-signal shadow-[0_0_8px_var(--color-signal)]' : 'bg-white/25'}`} />
    </button>
  )
}

export function MiniButton({ active, onClick, children, activeClass = 'bg-white text-black border-white', label }) {
  return (
    <button
      type="button"
      aria-pressed={active}
      aria-label={label || children}
      onClick={onClick}
      className={`w-6 rounded border py-0.5 font-mono text-[9px] leading-none outline-none focus-visible:ring-2 focus-visible:ring-white/60 ${
        active ? activeClass : 'border-white/15 bg-white/5 text-white/50 hover:text-white/80'
      }`}
    >
      {children}
    </button>
  )
}

function PluginConfig({ plugin, onChange, onClose }) {
  useEffect(() => {
    const onKey = (e) => {
      if (e.key === 'Escape') onClose()
    }
    document.addEventListener('keydown', onKey)
    return () => document.removeEventListener('keydown', onKey)
  }, [onClose])

  const titleId = `plugin-config-${plugin.id}`

  return (
    <div
      className="fixed inset-0 z-50 grid place-items-center bg-black/65 p-6 backdrop-blur-sm"
      onClick={onClose}
    >
      <div
        role="dialog"
        aria-modal="true"
        aria-labelledby={titleId}
        onClick={(e) => e.stopPropagation()}
        className="w-full max-w-md overflow-hidden rounded-xl border border-white/12 bg-surface shadow-[0_24px_80px_rgba(0,0,0,.7)]"
      >
        <header className="flex items-center gap-2.5 border-b border-white/8 px-4 py-3">
          <span
            className={`size-2 rounded-full ${plugin.on ? 'bg-signal shadow-[0_0_8px_var(--color-signal)]' : 'bg-white/25'}`}
          />
          <div className="min-w-0 flex-1">
            <h2 id={titleId} className="truncate text-[13px] font-medium">
              {plugin.name}
            </h2>
            <p className="font-mono text-[9px] text-white/30">
              {plugin.format} · escopo global (saída master)
            </p>
          </div>
          <button
            type="button"
            onClick={() => onChange({ on: !plugin.on })}
            aria-pressed={plugin.on}
            aria-label={plugin.on ? `Desativar ${plugin.name}` : `Ativar ${plugin.name}`}
            className={`rounded border px-2 py-1 font-mono text-[9px] outline-none focus-visible:ring-2 focus-visible:ring-white/50 ${
              plugin.on
                ? 'border-signal/40 bg-signal/10 text-signal'
                : 'border-white/12 text-white/40 hover:text-white'
            }`}
          >
            {plugin.on ? 'ON' : 'BYPASS'}
          </button>
        </header>

        <div className="flex flex-wrap justify-center gap-3 px-4 py-6">
          {plugin.params.map((param, index) => (
            <div
              key={param.label}
              className="flex justify-center rounded-lg border border-white/6 bg-white/[.02] px-4 py-3"
            >
              <Knob
                label={param.label}
                value={param.value}
                unit={param.unit}
                onChange={(value) =>
                  onChange({
                    params: plugin.params.map((p, i) => (i === index ? { ...p, value } : p)),
                  })
                }
                color="var(--color-spot)"
                size={44}
              />
            </div>
          ))}
        </div>

        <footer className="flex items-center justify-between border-t border-white/8 px-4 py-3">
          <span className="font-mono text-[9px] text-white/25">
            Só este plugin · Esc fecha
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

// Global master insert stack. Per-layer plugins can reuse this with a scope prop.
export function PluginStack({ plugins, onChange, compact = false }) {
  const [configId, setConfigId] = useState(null)
  const config = plugins.find((plugin) => plugin.id === configId)
  const activeCount = plugins.filter((plugin) => plugin.on).length

  const setPlugin = (id, patch) =>
    onChange(plugins.map((plugin) => (plugin.id === id ? { ...plugin, ...patch } : plugin)))

  return (
    <section
      aria-label="Plugins globais do master"
      className={`border-t border-white/8 ${compact ? 'px-3 py-2' : 'px-4 py-3'}`}
    >
      <div className="mb-2 flex items-center justify-between gap-2">
        <div className="flex items-center gap-1.5">
          <span className="font-mono text-[9px] tracking-[0.14em] text-white/35">PLUGINS</span>
          <span className="rounded border border-signal/25 bg-signal/10 px-1 py-px font-mono text-[8px] leading-none text-signal">
            GLOBAL
          </span>
        </div>
        <span className="font-mono text-[8px] text-white/25">
          {activeCount}/{plugins.length} ativos
        </span>
      </div>

      <div className="flex flex-col gap-1">
        {plugins.map((plugin) => (
          <div
            key={plugin.id}
            className="flex items-center gap-1.5 rounded-md border border-white/6 bg-white/[.02] px-1.5 py-1"
          >
            <span
              aria-hidden="true"
              className={`size-1.5 shrink-0 rounded-full ${
                plugin.on ? 'bg-signal shadow-[0_0_6px_var(--color-signal)]' : 'bg-white/20'
              }`}
            />
            <span className={`min-w-0 flex-1 truncate text-[10px] ${plugin.on ? 'text-white/70' : 'text-white/30'}`}>
              {plugin.name}
            </span>
            <span className="shrink-0 font-mono text-[8px] text-white/25">{plugin.format}</span>
            <button
              type="button"
              onClick={() => setPlugin(plugin.id, { on: !plugin.on })}
              aria-pressed={plugin.on}
              aria-label={plugin.on ? `Desativar ${plugin.name}` : `Ativar ${plugin.name}`}
              className={`rounded border px-1 py-0.5 font-mono text-[8px] leading-none outline-none focus-visible:ring-2 focus-visible:ring-white/50 ${
                plugin.on
                  ? 'border-signal/35 text-signal'
                  : 'border-white/12 text-white/30 hover:text-white/70'
              }`}
            >
              {plugin.on ? 'ON' : 'BYP'}
            </button>
            <button
              type="button"
              onClick={() => setConfigId(plugin.id)}
              aria-label={`Configurar ${plugin.name}`}
              title={`Configurar ${plugin.name}`}
              className="grid size-5 shrink-0 place-items-center rounded border border-white/10 text-[10px] text-white/40 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
            >
              ⋯
            </button>
          </div>
        ))}
      </div>

      {config && (
        <PluginConfig
          plugin={config}
          onChange={(patch) => setPlugin(config.id, patch)}
          onClose={() => setConfigId(null)}
        />
      )}
    </section>
  )
}
