<p align="center"><img src="assets/brand/stageasy-icon.svg" width="96" height="96" alt="StagEasy"></p>

# StagEasy V1: núcleo

Implementação do núcleo portátil do artefato aprovado
`Shared/refinamentos/2026-12-13-stag-easy-v1-final.md`.
Plano em [`PLAN.md`](PLAN.md).

## Marca

Logo, paleta, tipografia e regras de uso em [`docs/BRAND.md`](docs/BRAND.md).
Versões do símbolo em [`assets/brand/`](assets/brand/).

## O que está implementado

- Filas RT-safe (SPSC, sem alocação nem lock): `src/core/ParamQueue.hpp`.
- `Layer`, `Mixer` e `Master` (reverb Schroeder + limiter) com regras de mute/solo.
- CC learn dinâmico sem mapa padrão: `src/core/CcLearn.*`.
- Setlist circular por botão/CC: `src/core/SetlistService.*`.
- Preset JSON versionado, migração por salto, validação campo a campo,
  preservação de campos desconhecidos, escrita atômica, corrupção com backup
  e versão futura somente leitura: `src/io/`.
- Settings validados com fallback para padrões: `src/io/SettingsStore.*`.
- Interfaces de plataforma para CoreAudio e CoreMIDI: `src/audio/`, `src/midi/`.

## O que falta (depende do alvo)

| Parte | Bloqueio |
|---|---|
| Setlist persistida | Próxima tarefa M6 |
| CC learn na UI, hotplug de MIDI/áudio | Próximas tarefas |

SFZ foi removido do V1: o app aceita SF2 e WAV.

## App nativo (macOS)

`app/` gera um app executável de verdade: janela AppKit com a UI Rack em
WKWebView (servida por HTTP local), saída CoreAudio, entrada CoreMIDI (inclui o
destino virtual `StagEasy In`), FluidSynth para SF2 e um leitor WAV próprio.

```sh
cd app
make ui   # copia a build da UI React para o bundle (UI_DIR sobrescreve o caminho)
make      # gera build/StagEasy.app
make run  # abre o app
make test # selftest: render SF2, WAV e round-trip de preset
```

Requisitos: `brew install fluid-synth json-c`. O `json-c` já era usado pelo núcleo.

Funciona hoje: tocar notas pelo drumpad e pelos pads contínuos, timbre SF2/WAV
carregado pelo diálogo de arquivo (por camada, e separado para os 6 pads do
drumpad e para os pads contínuos), volume do drumpad e dos pads contínuos,
volume/pan/corte/reverb/ataque/release,
mute/solo, faixa de notas e velocity, transpose e canal MIDI por camada, até 8
camadas (adicionar e remover), gravação MIDI em `.mid` (botão REC), volume master,
cadeia de plugins do master (EQ de 3 bandas, compressor e limiter) controlada pela
UI, até 4 inserts AU no master antes dos efeitos internos (adicionar, remover,
reordenar, bypass e editor do plugin), preset e settings
salvos em `~/Library/Application Support/StagEasy/`, latência de saída medida
exibida na UI, medidor master com o pico real e contador de xrun (estouro de
prazo do callback).

A UI de produção fica em `ui/` (React + Vite). `make ui` copia a build para o
bundle. As gravações vão para `~/Library/Application Support/StagEasy/recordings/`.

Cada pad do drumpad guarda um timbre próprio no preset da música. Carregue com
clique direito (desktop) ou toque longo de 3 s (mobile/tablet); o menu do pad
também abre com `Shift+F10` ou com o botão `⋯`. Pad sem timbre fica mudo e mostra
`+`. WAV e SF2 funcionam em qualquer pad, um timbre por slot (recarregar
substitui), com limite de 64 MB por pad e 256 MB no total. O `settings.json`
antigo só semeia os pads na primeira migração. Um SF2 melódico toca a nota do pad
como som melódico.

Trocar de música pela setlist (botões, teclado ou clique na lista) carrega o
preset da entrada: camadas, master, AUs e timbres do drumpad. O nome exibido é o
do preset; o da música fica na lista. Se houver alterações não salvas, o app
pergunta Salvar / Descartar / Cancelar. Entrada sem `presetId` carrega `main` e
avisa; no primeiro save o app cria um preset, grava o id na entrada e passa a
sobrescrever esse preset. Preset ausente ou corrompido mantém o atual e avisa.
O comparador de alterações ignora o volume master e a quantidade de efeitos.
A troca para as notas e os WAV antes de aplicar o preset, com um fade curto e sem
retomar notas.

Cada camada tem um slot próprio de reverb AU, escolhido no detalhe da camada:
selecionar, substituir, bypass, editor do plugin e remover. O AU processa só
aquela camada, com uma instância independente por camada mesmo quando duas usam o
mesmo plugin, e o estado sobrevive no preset. Com AU, o knob Reverb vira o wet
mix do insert (linear: 0 é seco, 1 é só efeito) e o send MIDI para o reverb do
master vai a zero. Sem AU, o knob continua sendo o send legado para o reverb
interno do master, então presets antigos soam igual. AU ausente ao abrir é
avisado e não impede a camada de abrir. Para separar o áudio de cada camada, o
app mantém um FluidSynth por camada, o que aumenta o uso de memória e CPU com o
número de camadas e AUs carregados. Não há compensação de latência do AU na v1.

## Build e testes

Requisitos: `clang++` com C++20 e `json-c` (`brew install json-c`).

```sh
make        # compila e roda os testes
make test
make clean
```

## DMG

O plano e as decisões de distribuição ficam em
[`docs/DMG-PLAN.md`](docs/DMG-PLAN.md). O script refaz o DMG do zero:

```sh
scripts/package-dmg.sh   # gera build/StagEasy-0.1.0-arm64.dmg
```

O script compila a UI e o app, roda os testes, copia as dylibs do Homebrew para
`Contents/Frameworks` com `@rpath`, assina ad-hoc de dentro para fora, monta
`LICENSES/` com textos e fontes e cria o DMG. O volume do DMG tem o ícone da
marca Arpejo, marcado com `SetFile`: o build precisa do Command Line Tools
(`xcode-select --install`). Sem hardened runtime, sandbox ou notarização no V1.
Sem timbre de fábrica: o app abre mudo e o usuário carrega o SF2/WAV dele.

O GitHub Actions também gera o DMG (`.github/workflows/dmg.yml`):

- Todo push em `main` publica uma pre-release própria `dmg-<sha7>`, com o DMG
  nomeado pelo commit. O histórico fica em Releases; `dmg-latest` não é mais
  atualizada.
- O artefato `stag-easy-dmg` fica disponível por 30 dias.
- Push de tag `v*` anexa o DMG à release daquela tag, criando a release se ela
  não existir.
- `workflow_dispatch` roda o build manualmente.
- O job roda em runner macOS arm64 e usa só o `GITHUB_TOKEN`, sem secrets
  extras. `concurrency` com `cancel-in-progress: false` não derruba um build em
  andamento.

A assinatura é ad-hoc, sem Developer ID nem notarização: o macOS avisa na
primeira abertura. Abra com clique direito > Abrir, ou em Ajustes > Privacidade
e Segurança > Abrir mesmo assim.

O app empacotado mantém os inserts AU. Os plugins de efeito vêm do sistema ou do
usuário e não são copiados para o bundle. Presets com entradas `au:` reidratam o
AU ao abrir; um AU ausente não impede o app de abrir.

## Próximo passo

Setlist persistida, CC learn na UI e hotplug de MIDI/áudio. O spike S1
(latência ida-e-volta) roda no MacBook alvo.
