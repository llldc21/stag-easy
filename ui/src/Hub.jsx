const PROTOTYPES = [
  {
    href: '#/rack',
    name: 'Rack',
    tag: 'denso · Ableton',
    blurb:
      'Camadas empilhadas em linhas, com browser de timbres à esquerda e o detalhe da camada à direita. Feito para montar presets rápido.',
    accent: 'var(--color-spot)',
    sketch: (
      <div className="flex h-full gap-1.5 p-2">
        <div className="w-1/5 rounded-sm bg-white/10" />
        <div className="flex flex-1 flex-col gap-1.5">
          {[0, 1, 2, 3].map((i) => (
            <div key={i} className="flex flex-1 items-center gap-1.5 rounded-sm bg-white/8 px-2">
              <div className="size-1.5 rounded-full bg-spot" />
              <div className="h-1 w-10 rounded bg-white/25" />
              <div className="ml-auto h-1 w-6 rounded bg-white/15" />
              <div className="h-3 w-1 rounded bg-white/30" />
            </div>
          ))}
        </div>
        <div className="w-1/4 rounded-sm bg-white/10" />
      </div>
    ),
  },
  {
    href: '#/console',
    name: 'Console',
    tag: 'ao vivo · mesa de som',
    blurb:
      'Uma faixa vertical por camada, com fader longo e meter grande. Alvos grandes: pensado para tocar no escuro, em cima do palco.',
    accent: 'var(--color-signal)',
    sketch: (
      <div className="flex h-full items-end gap-2 p-3">
        {[0, 1, 2, 3, 4].map((i) => (
          <div key={i} className="flex flex-1 flex-col items-center gap-1">
            <div className="h-3 w-3 rounded-full border border-white/20" />
            <div className="flex h-full w-full items-end gap-1">
              <div className="flex-1 rounded-sm bg-white/8" />
              <div
                className="w-0.5 rounded bg-signal"
                style={{ height: `${30 + ((i * 17) % 60)}%` }}
              />
              <div className="w-1 rounded bg-white/25" />
            </div>
            <div className="h-1 w-4 rounded bg-white/20" />
          </div>
        ))}
      </div>
    ),
  },
  {
    href: '#/focus',
    name: 'Focus',
    tag: 'palco · modo show',
    blurb:
      'Um preset por vez, tipografia enorme e só quatro knobs na frente. O que importa é achar o próximo som sem pensar.',
    accent: 'var(--color-coral)',
    sketch: (
      <div className="flex h-full flex-col justify-center gap-2 p-4">
        <div className="h-1.5 w-16 rounded bg-white/20" />
        <div className="h-3 w-2/3 rounded bg-white/60" />
        <div className="h-1.5 w-1/3 rounded bg-white/20" />
        <div className="mt-2 flex gap-3">
          {[0, 1, 2, 3].map((i) => (
            <div key={i} className="size-5 rounded-full border-2 border-coral/70" />
          ))}
        </div>
      </div>
    ),
  },
]

export default function Hub() {
  return (
    <div className="relative min-h-screen overflow-hidden bg-surface-deep">
      <div className="pointer-events-none absolute -top-40 left-1/4 size-[600px] rounded-full bg-spot/6 blur-3xl" />
      <div className="pointer-events-none absolute -right-40 bottom-0 size-[500px] rounded-full bg-signal/6 blur-3xl" />

      <main className="relative mx-auto max-w-5xl px-6 py-14">
        <div className="flex items-center gap-3">
          <div className="grid size-9 place-items-center rounded-lg border border-white/15 bg-white/5">
            <div className="flex items-end gap-0.5">
              {[10, 16, 7, 13].map((h, i) => (
                <div key={i} className="w-1 rounded-sm bg-spot" style={{ height: h }} />
              ))}
            </div>
          </div>
          <div>
            <div className="text-sm font-display font-semibold tracking-tight">StagEasy</div>
            <div className="text-xs text-white/40">teclado ao vivo · protótipos de UI</div>
          </div>
        </div>

        <h1 className="mt-12 max-w-2xl text-4xl font-display leading-[1.1] font-semibold tracking-tight text-balance">
          Três direções para a tela de performance.
        </h1>
        <p className="mt-4 max-w-xl text-sm leading-relaxed text-white/50">
          Mesmo conteúdo mockado nos três: cinco camadas, setlist, faders, knobs e meters.
          O que muda é a hierarquia. Clique para abrir cada uma em tamanho real.
        </p>

        <div className="mt-10 grid gap-4 md:grid-cols-3">
          {PROTOTYPES.map((p) => (
            <a
              key={p.href}
              href={p.href}
              className="group flex flex-col overflow-hidden rounded-xl border border-white/10 bg-white/[.03] outline-none transition hover:border-white/25 hover:bg-white/[.05] focus-visible:ring-2 focus-visible:ring-white/60"
            >
              <div className="h-32 border-b border-white/10 bg-surface">{p.sketch}</div>
              <div className="flex flex-1 flex-col gap-2 p-4">
                <div className="flex items-baseline justify-between">
                  <span className="text-base font-semibold">{p.name}</span>
                  <span className="font-mono text-[10px] text-white/35">{p.tag}</span>
                </div>
                <p className="text-xs leading-relaxed text-white/45">{p.blurb}</p>
                <span
                  className="mt-auto pt-2 text-xs font-medium"
                  style={{ color: p.accent }}
                >
                  Abrir protótipo →
                </span>
              </div>
            </a>
          ))}
        </div>

        <p className="mt-10 max-w-xl text-[11px] leading-relaxed text-white/30">
          Tudo é mock: os medidores são animação, os timbres são nomes inventados e nada
          toca áudio. Faders e knobs respondem a arraste, clique e setas do teclado.
        </p>
      </main>
    </div>
  )
}
