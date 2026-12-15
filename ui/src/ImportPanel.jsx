import { useEffect, useRef, useState } from 'react'
import { native, nativeAvailable, useImportResult } from './native.js'

const requestId = () =>
  globalThis.crypto?.randomUUID?.() ?? `req-${Date.now()}-${Math.random().toString(16).slice(2)}`

export default function ImportPanel({ open, onClose }) {
  const [text, setText] = useState('')
  const [fileName, setFileName] = useState('')
  const [pending, setPending] = useState(null)
  const [answer, setAnswer] = useState(null)
  const [busy, setBusy] = useState(false)
  const fileRef = useRef(null)
  const result = useImportResult()

  useEffect(() => {
    if (!open) {
      setAnswer(null)
      setPending(null)
      setBusy(false)
    }
  }, [open])

  useEffect(() => {
    if (!result || !pending || result.requestId !== pending.id) return
    setAnswer(result)
    setBusy(false)
    if (result.type === 'import' && result.ok) {
      setText('')
      setFileName('')
      setPending(null)
      if (fileRef.current) fileRef.current.value = ''
    }
  }, [result, pending])

  if (!open) return null

  const changeText = (value) => {
    setText(value)
    setAnswer(null)
  }

  const pickFile = async (file) => {
    if (!file) return
    setFileName(file.name)
    changeText(await file.text())
  }

  const send = (kind) => {
    if (!nativeAvailable || !text.trim()) return
    const id = requestId()
    setPending({ id, kind })
    setAnswer(null)
    setBusy(true)
    if (kind === 'preview') native.previewChart(id, text, fileName)
    else native.importChart(id, text, fileName)
  }

  const error = answer && !answer.ok ? answer : null
  const preview = answer?.type === 'preview' && answer.ok ? answer : null
  const imported = answer?.type === 'import' && answer.ok ? answer : null
  const canImport = Boolean(preview) && !busy

  return (
    <div
      className="fixed inset-0 z-50 grid place-items-center bg-black/65 p-6 backdrop-blur-sm"
      onClick={onClose}
    >
      <div
        role="dialog"
        aria-modal="true"
        aria-labelledby="import-title"
        onClick={(event) => event.stopPropagation()}
        className="flex max-h-[86vh] w-full max-w-2xl flex-col overflow-hidden rounded-xl border border-white/12 bg-[#0d1014] shadow-[0_24px_80px_rgba(0,0,0,.7)]"
      >
        <header className="flex items-center gap-3 border-b border-white/8 px-5 py-3">
          <div className="min-w-0 flex-1">
            <h2 id="import-title" className="text-[13px] font-medium">
              Importar cifra
            </h2>
            <div className="font-mono text-[9px] text-white/30">
              .txt ou .md · uma música por arquivo
            </div>
          </div>
          <button
            type="button"
            onClick={onClose}
            aria-label="Fechar importação"
            className="grid size-7 place-items-center rounded-md border border-white/10 text-[13px] text-white/50 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50"
          >
            ×
          </button>
        </header>

        <div className="min-h-0 flex-1 overflow-y-auto px-5 py-4">
          {!nativeAvailable && (
            <p className="mb-3 rounded-md border border-amber-300/25 bg-amber-300/10 px-3 py-2 text-[11px] text-amber-100/80">
              A importação roda no app StagEasy. No navegador a prévia fica desligada.
            </p>
          )}

          <label className="mb-3 block">
            <span className="mb-1 block font-mono text-[8px] tracking-wider text-white/30 uppercase">
              Arquivo
            </span>
            <input
              ref={fileRef}
              type="file"
              accept=".txt,.md,text/plain,text/markdown"
              onChange={(event) => pickFile(event.target.files?.[0])}
              className="block w-full text-[11px] text-white/60 file:mr-3 file:rounded-md file:border file:border-white/12 file:bg-white/5 file:px-2.5 file:py-1 file:text-[10px] file:text-white/70 hover:file:border-white/25"
            />
          </label>

          <label className="block">
            <span className="mb-1 block font-mono text-[8px] tracking-wider text-white/30 uppercase">
              Ou cole a cifra
            </span>
            <textarea
              value={text}
              onChange={(event) => changeText(event.target.value)}
              rows={10}
              spellCheck={false}
              placeholder={'Seja exaltado\nF(CAPO 1 CASA) - E\n\nVerso 1\nA - E'}
              className="w-full resize-y rounded-md border border-white/10 bg-[#12151a] px-3 py-2 font-mono text-[11px] leading-relaxed text-white/80 outline-none focus:border-[#f5b544]/50"
            />
          </label>

          {error && (
            <p role="alert" className="mt-3 rounded-md border border-red-400/25 bg-red-400/10 px-3 py-2 text-[11px] text-red-100/85">
              {error.line > 0 ? `Linha ${error.line}: ` : ''}
              {error.message}
            </p>
          )}

          {preview && (
            <section className="mt-3 rounded-md border border-white/8 bg-white/[.02] p-3">
              <div className="text-[13px] font-medium">{preview.name}</div>
              <div className="mt-1 font-mono text-[9px] text-white/40">
                tom {preview.key} · capo {preview.capo} · cifra em {preview.writtenKey}
              </div>
              <div className="mt-2 flex flex-wrap gap-1">
                {preview.labels.map((label, index) => (
                  <span
                    key={`${label}-${index}`}
                    className="rounded-full border border-white/10 px-2 py-0.5 text-[9px] text-white/55"
                  >
                    {label}
                  </span>
                ))}
              </div>
            </section>
          )}

          {imported && (
            <p className="mt-3 rounded-md border border-emerald-300/25 bg-emerald-300/10 px-3 py-2 text-[11px] text-emerald-100/85">
              {imported.name} importada com {imported.scenes} cenas.
            </p>
          )}
        </div>

        <footer className="flex items-center justify-between gap-2 border-t border-white/8 px-5 py-3">
          <span className="font-mono text-[9px] text-white/25">
            Nada é gravado antes de confirmar
          </span>
          <div className="flex gap-2">
            <button
              type="button"
              onClick={() => send('preview')}
              disabled={!nativeAvailable || !text.trim() || busy}
              className="rounded-md border border-white/12 px-3 py-1.5 text-[10px] text-white/70 outline-none hover:border-white/25 hover:text-white focus-visible:ring-2 focus-visible:ring-white/50 disabled:cursor-not-allowed disabled:opacity-30"
            >
              Prévia
            </button>
            <button
              type="button"
              onClick={() => send('import')}
              disabled={!canImport}
              className="rounded-md bg-[#f5b544] px-3 py-1.5 text-[10px] font-semibold text-black outline-none hover:brightness-110 focus-visible:ring-2 focus-visible:ring-white/60 disabled:cursor-not-allowed disabled:opacity-30"
            >
              Importar
            </button>
          </div>
        </footer>
      </div>
    </div>
  )
}
