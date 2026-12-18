import { useEffect, useState } from 'react'
import { preset, setlist as mockSetlist, status } from '../data.js'
import { native, nativeAvailable, useNativeSetlist, useNativeStatus } from '../native.js'

const MOCK_SONGS = mockSetlist.map((song) => ({
  name: song.name,
  key: song.key,
  scene: song.scene,
  scenes: [{ label: song.scene, chart: [] }],
}))

export default function Focus() {
  const snapshot = useNativeSetlist()
  const nativeStatus = useNativeStatus()
  const [localIndex, setLocalIndex] = useState(0)
  const [sceneIndex, setSceneIndex] = useState(0)

  const live = Boolean(snapshot?.entries?.length)
  const songs = live ? snapshot.entries : MOCK_SONGS
  const index = live ? Math.min(snapshot.index ?? 0, songs.length - 1) : localIndex
  const song = songs[index] ?? songs[0]
  const scenes = song?.scenes?.length ? song.scenes : [{ label: song?.scene || 'Cena 1', chart: [] }]
  const scene = scenes[Math.min(sceneIndex, scenes.length - 1)]

  useEffect(() => {
    setSceneIndex(0)
  }, [index])

  const goToSong = (next) => {
    const count = songs.length
    if (count === 0) return
    const target = (next + count) % count
    if (live && nativeAvailable) native.setlistGoTo(target)
    else setLocalIndex(target)
  }

  const stepSong = (delta) => {
    if (live && nativeAvailable) {
      if (delta > 0) native.setlistNext()
      else native.setlistPrev()
    } else {
      goToSong(index + delta)
    }
  }

  const stepScene = (delta) => {
    setSceneIndex((current) => (current + delta + scenes.length) % scenes.length)
  }

  return (
    <div className="flex h-screen min-h-[640px] flex-col bg-ink text-white/90">
      <header className="flex shrink-0 items-center gap-4 px-8 py-5">
        <div className="flex items-center gap-2.5">
          <div className="flex items-end gap-0.5">
            {[9, 14, 6, 11].map((h, i) => (
              <div key={i} className="w-[3px] rounded-sm bg-coral" style={{ height: h }} />
            ))}
          </div>
          <span className="text-[13px] font-display font-semibold tracking-tight">StagEasy</span>
        </div>
        <span className="rounded-full border border-white/10 px-2 py-0.5 font-mono text-[9px] tracking-wider text-white/35">
          MODO SHOW
        </span>
        <div className="ml-auto flex items-center gap-5 font-mono text-[10px] text-white/35">
          <span className="flex items-center gap-1.5">
            <span className="size-1.5 rounded-full bg-signal shadow-[0_0_6px_var(--color-signal)]" />
            MIDI
          </span>
          <span>{status.latency}</span>
          <span>{preset.bpm} BPM</span>
        </div>
      </header>

      <div className="grid min-h-0 flex-1 grid-cols-[220px_minmax(0,1fr)] gap-8 px-8">
        <nav
          aria-label="Setlist"
          className="flex min-h-0 flex-col gap-1 overflow-y-auto border-r border-white/8 pr-4"
        >
          <div className="mb-2 font-mono text-[10px] tracking-[0.16em] text-white/30">SETLIST</div>
          {songs.map((entry, i) => {
            const active = i === index
            return (
              <button
                key={`${entry.name}-${i}`}
                type="button"
                onClick={() => goToSong(i)}
                aria-current={active ? 'true' : undefined}
                className={`group relative rounded-lg px-3 py-2.5 text-left outline-none transition focus-visible:ring-2 focus-visible:ring-coral ${
                  active ? 'bg-coral/10' : 'hover:bg-white/[.04]'
                }`}
              >
                {active && (
                  <span className="absolute inset-y-2 left-0 w-0.5 rounded-full bg-coral" />
                )}
                <div className="flex items-baseline justify-between">
                  <span className={`font-mono text-[10px] ${active ? 'text-coral' : 'text-white/25'}`}>
                    {entry.scenes?.[0]?.label ?? entry.scene}
                  </span>
                  <span className="font-mono text-[9px] text-white/25">{entry.key}</span>
                </div>
                <div className={`mt-0.5 text-[13px] ${active ? 'font-medium text-white' : 'text-white/45'}`}>
                  {entry.name}
                </div>
              </button>
            )
          })}
          <div className="mt-2 rounded-lg border border-dashed border-white/8 px-3 py-2 text-[10px] text-white/25">
            Pedal avança a setlist
          </div>
        </nav>

        <main className="flex min-h-0 flex-col pb-6">
          <div className="font-mono text-[10px] tracking-[0.2em] text-coral/70">
            TOCANDO AGORA
          </div>
          <h1 className="mt-2 text-5xl font-display leading-[0.95] font-semibold tracking-tight xl:text-6xl">
            {song?.name}
          </h1>
          <div className="mt-3 flex flex-wrap items-center gap-3 text-[12px] text-white/35">
            <span>{nativeStatus.preset || preset.name}</span>
            <span className="size-1 rounded-full bg-white/20" />
            <span>{preset.bank}</span>
            <span className="size-1 rounded-full bg-white/20" />
            <span>tom {song?.key || '—'}</span>
            <span className="size-1 rounded-full bg-white/20" />
            <span>capo {song?.capo ?? 0}</span>
            <span className="size-1 rounded-full bg-white/20" />
            <span>cifra em {song?.writtenKey || '—'}</span>
          </div>

          <div className="mt-6 flex flex-wrap gap-1.5" role="tablist" aria-label="Cenas da música">
            {scenes.map((item, i) => {
              const active = i === Math.min(sceneIndex, scenes.length - 1)
              return (
                <button
                  key={`${item.label}-${i}`}
                  type="button"
                  role="tab"
                  aria-selected={active}
                  onClick={() => setSceneIndex(i)}
                  className={`rounded-full border px-3 py-1 text-[10px] outline-none transition focus-visible:ring-2 focus-visible:ring-coral ${
                    active
                      ? 'border-coral/45 bg-coral/12 text-coral'
                      : 'border-white/10 text-white/45 hover:border-white/25 hover:text-white/75'
                  }`}
                >
                  {item.label}
                </button>
              )
            })}
          </div>

          <section className="mt-4 flex min-h-0 flex-1 flex-col rounded-2xl border border-white/8 bg-white/[.02] p-5">
            <div className="flex items-center justify-between">
              <span className="font-mono text-[9px] tracking-[0.16em] text-white/30">
                {scene?.label}
              </span>
              <span className="font-mono text-[9px] text-white/20">
                somente leitura
              </span>
            </div>
            <pre className="mt-3 min-h-0 flex-1 overflow-y-auto font-mono text-[15px] leading-[1.9] whitespace-pre-wrap text-white/80">
              {scene?.chart?.length ? scene.chart.join('\n') : 'Sem cifra nesta cena.'}
            </pre>
          </section>

          <div className="mt-4 flex items-center gap-2">
            <button
              type="button"
              onClick={() => stepSong(-1)}
              className="rounded-md border border-white/12 px-3 py-1.5 text-[10px] text-white/60 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
            >
              ‹ Música
            </button>
            <button
              type="button"
              onClick={() => stepSong(1)}
              className="rounded-md border border-white/12 px-3 py-1.5 text-[10px] text-white/60 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
            >
              Música ›
            </button>
            <div className="ml-auto flex items-center gap-2">
              <button
                type="button"
                onClick={() => stepScene(-1)}
                aria-label="Cena anterior"
                className="rounded-md border border-white/12 px-2 py-1.5 text-[10px] text-white/60 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
              >
                ‹ Cena
              </button>
              <span className="font-mono text-[9px] text-white/30">
                {Math.min(sceneIndex, scenes.length - 1) + 1}/{scenes.length}
              </span>
              <button
                type="button"
                onClick={() => stepScene(1)}
                aria-label="Próxima cena"
                className="rounded-md border border-white/12 px-2 py-1.5 text-[10px] text-white/60 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
              >
                Cena ›
              </button>
            </div>
          </div>
        </main>
      </div>

      <footer className="flex shrink-0 items-center gap-4 border-t border-white/8 px-8 py-3">
        <span className="font-mono text-[9px] tracking-wider text-white/30">MASTER</span>
        <div className="flex h-2 flex-1 items-center gap-[2px]" aria-hidden="true">
          {Array.from({ length: 48 }).map((_, i) => {
            const on = i < 18
            const color = i > 40 ? 'var(--color-coral)' : i > 32 ? 'var(--color-spot)' : 'var(--color-signal)'
            return (
              <div
                key={i}
                className="h-full flex-1 rounded-[1px]"
                style={{ background: on ? color : 'var(--color-line)' }}
              />
            )
          })}
        </div>
        <span className="ml-auto font-mono text-[9px] text-white/20">
          {status.buffer} · segure ESPAÇO para pânico
        </span>
      </footer>
    </div>
  )
}
