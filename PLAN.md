# StagEasy V1: plano de implementação (núcleo verificável)

Fonte: `Shared/refinamentos/2026-12-13-stag-easy-v1-final.md` (aprovado).
Escopo desta execução: o núcleo portátil que compila e testa nesta máquina.
Dependências ausentes aqui (JUCE, FluidSynth, CoreAudio/CoreMIDI) ficam atrás
de interfaces próprias, com implementação de plataforma documentada no README.

## Ordem de execução

| # | Passo | Arquivos | Estado verificável |
|---|---|---|---|
| 1 | Scaffold e build | `Makefile` | `make` compila o projeto vazio |
| 2 | Tipos, filas RT-safe e interface de engine | `src/core/Types.hpp`, `src/core/ParamQueue.hpp`, `src/engine/SamplerEngine.hpp` | teste de ordem, cheio/vazio e SPSC concorrente |
| 3 | Camada, mixer e master | `src/core/Layer.*`, `src/core/Mixer.*`, `src/core/Master.*` | solo/mute, pan, limiter no teto, reverb com cauda |
| 4 | CC learn e setlist | `src/core/CcLearn.*`, `src/core/SetlistService.*` | learn prende/religa CC, normaliza valor; navegação circular |
| 5 | Modelo de preset e migração | `src/io/Json.*`, `src/io/Preset.*`, `src/io/Migrations.*` | round-trip de 8 camadas; v0 migra; v99 é futura |
| 6 | Persistência atômica e settings | `src/io/FileUtil.*`, `src/io/PresetRepository.*`, `src/io/SettingsStore.*` | grava/relê; corrompido faz backup e não sobrescreve; futuro é read-only; buffer inválido cai no padrão |
| 7 | Interfaces de plataforma | `src/audio/AudioEngine.hpp`, `src/midi/MidiInput.hpp`, `README.md` | headers compilam; passos de build nativo documentados |
| 8 | Timbre por drumpad (issue #3) | `src/core/DrumPads.hpp`, `src/io/Preset.*`, `app/src/AppCore.*`, `app/src/FluidEngine.*`, `ui/src/prototypes/Rack.jsx` | preset v3 com `drumPads`; 6 pads independentes; migração única do global; limites 64/256 MB; selftest A1-A15 |
| 9 | Troca de preset em runtime (issue #4) | `src/core/SetlistService.*`, `src/io/Preset.*`, `app/src/AppCore.*`, `app/src/main.mm`, `ui/src/prototypes/*.jsx` | next/prev/goTo aplicam o preset inteiro; guard Salvar/Descartar/Cancelar; save no preset da entrada; entrada sem id cria um; selftest de troca, dirty e alvo do save |
| 10 | Logo e identidade visual (issue #7) | `assets/brand/`, `docs/BRAND.md`, `ui/src/index.css`, `ui/public/`, `app/Info.plist`, `app/Makefile`, `scripts/make-icons.sh` | tokens na UI sem hex fora de `index.css`; favicon e `.icns` gerados da mesma logo; DMG com ícone novo |
| 11 | Reverb por camada com AU próprio (issue #13) | `src/io/Preset.*`, `src/core/ReverbMix.hpp`, `app/src/AppCore.*`, `app/src/main.mm`, `ui/src/native.js`, `ui/src/prototypes/Rack.jsx` | `reverbAu` por camada no preset; AU por camada com bypass/editor; wet mix linear; fallback legado do send; AU ausente avisado sem bloquear; selftest de slot por camada |

Cada passo termina com `make test` verde. Regras de thread do contrato 5.2 valem:
nenhuma alocação, lock ou I/O no caminho de render.

## Fora desta execução (depende do alvo)

- JUCE/UI Rack e Focus: bloqueado pelo spike S2 (licença) e pela direção visual.
- FluidSynth: dependência não instalada; implementa `SamplerEngine`.
- CoreAudio/CoreMIDI: requerem o MacBook alvo e o spike S1.
