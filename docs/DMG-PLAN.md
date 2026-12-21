# Plano: empacotar o StagEasy em DMG

Status: script executado e DMG gerado; automação no GitHub Actions em
`.github/workflows/dmg.yml`. Notarização continua adiada.
Decisões do dono registradas em 2026-12-15.

## Estado atual

- `app/Makefile` gera `app/build/StagEasy.app` e assina ad-hoc (`codesign --sign -`).
- `Info.plist`: `com.stageasy.app`, versão `0.1.0` (build `1`), mínimo macOS 13.
- O binário é arm64, compilado neste Mac. As bibliotecas vêm do Homebrew
  (`/opt/homebrew`: `fluidsynth`, `json-c`).
- Sem certificado Developer ID, sem hardened runtime, sem notarização.
- Repositório público `llldc21/stag-easy` no GitHub, com `origin` configurado,
  tag `v0.1.0`, release e workflow de DMG.

## Decisões fechadas

| Decisão | Escolha |
|---|---|
| Arquitetura | arm64 no V1. |
| Identidade | Ad-hoc agora, sem hardened runtime. Developer ID, hardened runtime e notarização entram juntos depois; não bloqueiam esta entrega. |
| Conta Apple | Não é necessária agora. Fica junto com a notarização, quando houver Developer ID. |
| Timbres no pacote | Nenhum. O app abre sem som de fábrica. O usuário carrega o SF2 ou WAV dele. |
| Sandbox | Sem sandbox no V1. O app usa o disco do usuário e um servidor HTTP local. |
| Inserts AU | Até 4 AU de efeito no master, antes dos efeitos internos, com adicionar, remover, reordenar, bypass e editor. Persistidos no preset como `au:`. Os plugins vêm do sistema ou do usuário e não são copiados para o bundle. Sem `disable-library-validation`. A saída CoreAudio do app continua. |
| Dylibs de terceiros | Só as bibliotecas open-source do app (`libfluidsynth`, `libjson-c` e dependências transitivas) ficam no bundle e carregam ao abrir. Nenhum plugin ou dylib de terceiro é copiado para o bundle. Em execução, o usuário pode carregar AUs de efeito já instalados. Após a primeira execução, ele também carrega os sons dele (SF2/WAV). |
| Licença | Open-source em tudo. Código do app sob MIT. Todas as dependências precisam ter licença open-source, sem nenhuma proprietária ou restritiva. Textos e avisos em `LICENSES/`. FluidSynth LGPL-2.1+ como dylib separada. Componentes LGPL/GPL levam o código-fonte correspondente da versão exata para `LICENSES/source/`. |
| Repositório | Criar repositório público no GitHub (`llldc21/stag-easy`), enviar o histórico, tag `v0.1.0` e DMG na release. |

## Etapas

Cada etapa termina num estado verificável.

### 0. Inserts AU fora do bundle

1. O host de AU (`AuHost`), o carregamento de plugins de efeito, a UI de inserts
   e a ação "Inserir plugin AU" ficam no app.
2. Nenhum plugin AU é copiado para o bundle: ele vem do sistema ou do usuário.
3. Presets antigos com entradas `au:` reidratam o AU. Se o plugin não existir, o
   app abre e reporta o erro.
4. Manter a saída CoreAudio nativa do app. Ela não é insert.

Verificação: app abre com AU INSERT, adiciona um AU de efeito instalado e mostra
os slots. Nenhum arquivo de plugin AU existe dentro do bundle.

### 1. Build de release e conteúdo do bundle

1. `cd ui && npm run build`
2. `cd app && make ui && make app`
3. Conferir `file app/build/StagEasy.app/Contents/MacOS/StagEasy`: `arm64`.
4. Conferir que a UI copiada é a versão da Rack: raiz `''` aponta para `Rack`.
5. Conferir que o bundle não contém `.sf2` nem `.wav` de timbre.

Verificação: `app/build/StagEasy.app` abre com `open`, mostra a Rack, com AU
INSERT visível e o estado vazio de timbre.

### 2. Tornar o app portátil (dependências)

Hoje o executável aponta para `/opt/homebrew/...`, que não existe em outro Mac.
Isso quebra antes de qualquer DMG.

1. Criar `Contents/Frameworks`.
2. Copiar `libfluidsynth`, `libjson-c` e todas as dependências transitivas
   (fechar o grafo com `otool -L` recursivo; hoje inclui `libsndfile`,
   `libportaudio`, `libreadline`, `libogg`, `libvorbis`, `libvorbisenc`,
   `libFLAC`, `libopus`, `libmpg123`, `libmp3lame`).
3. Ajustar com `install_name_tool`: id `@rpath/<nome>` em cada dylib do bundle,
   dependências trocadas para `@rpath`, e `-add_rpath @executable_path/../Frameworks`
   no executável.
4. Assinar cada dylib ad-hoc.
5. Conferir `otool -L` recursivo em todo binário do bundle: nenhum caminho
   `/opt/homebrew` nem caminho absoluto da máquina de build.

Verificação: o teste da etapa 6 numa cópia do DMG em outro Mac, sem Homebrew,
abre o app e toca som carregado pelo usuário. Tirar Homebrew do `PATH` não basta.

### 3. Entitlements e assinatura

1. Criar `app/StagEasy.entitlements`. Começar vazio: sem sandbox, sem
   `disable-library-validation`, sem JIT extra.
2. Ad-hoc nesta entrega: **sem `--options runtime`**. Com ad-hoc, cada binário
   recebe Team ID próprio; com hardened runtime, o dyld recusa as dylibs do
   bundle com `mapping process and mapped file (non-platform) have different
   Team IDs`. A saída é não usar hardened runtime no ad-hoc, nunca liberar
   `disable-library-validation`.
3. Não usar `--deep` para assinar. Assinar de dentro para fora:
   dylibs → frameworks → app, com `codesign --force --sign -`.
4. Quando houver Developer ID, hardened runtime e notarização entram juntos:
   `codesign --force --options runtime --entitlements ... --sign "Developer ID Application: ..."`,
   assinando app e dylibs com a mesma identidade. Revalidar então o carregamento
   das dylibs e o WKWebView; só adicionar `allow-jit` se o JavaScript for
   bloqueado e for comprovadamente necessário.

Verificação (ad-hoc): `codesign --verify --deep --strict --verbose=2`, sem
`disable-library-validation` nos entitlements e sem hardened runtime. O app abre,
carrega as dylibs do bundle, carrega o SF2 do usuário e toca.

### 4. Notarização (adiada)

Não executar agora: depende de Developer ID e credenciais do `notarytool`.
Passos mantidos para quando a identidade existir:

1. `ditto -c -k --keepParent app/build/StagEasy.app StagEasy.zip`
2. `xcrun notarytool submit StagEasy.zip --keychain-profile stageasy --wait`
3. `xcrun stapler staple app/build/StagEasy.app`
4. `xcrun stapler validate app/build/StagEasy.app`
5. `spctl -a -t exec -vv app/build/StagEasy.app` deve dizer `accepted`.

Verificação (depois): app aceito pelo Gatekeeper numa conta nova, sem `xattr -d`.

### 5. Montar o DMG

1. Usar `create-dmg` ou `hdiutil` como alternativa.
2. Conteúdo: `StagEasy.app`, atalho para `/Applications` e `LICENSES/` com
   licença MIT do app, avisos das dependências (FluidSynth LGPL-2.1+, json-c MIT
   e demais libs), instrução de troca da dylib e `LICENSES/source/` com o
   código-fonte correspondente da versão exata de todo componente LGPL/GPL do
   bundle (FluidSynth e dependências copyleft, como readline GPL-3.0, libsndfile
   LGPL-2.1+, libmpg123 LGPL-2.1, libmp3lame LGPL, conforme a auditoria). Incluir
   também como foi compilado (flags/patches do Homebrew) e onde trocar a dylib:
   substituir `Contents/Frameworks/libfluidsynth.*.dylib` por versão compatível
   e reassinar ad-hoc com `codesign --force --sign -` (trocar quebra a assinatura
   até reassinar).
3. Ícone do volume: criar o DMG gravável (`UDRW`), montar, copiar
   `app/resources/StagEasy.icns` para `.VolumeIcon.icns`, marcar
   `SetFile -a C` no volume, desmontar e converter para `UDZO`. `SetFile` vem do
   Command Line Tools (`xcode-select --install`).
4. Nome: `StagEasy-0.1.0-arm64.dmg`.
5. Assinar o DMG ad-hoc.
6. Escrever no `README.md` e no próprio DMG como abrir com quarentena:
   clique direito > Abrir, ou Ajustes > Privacidade e Segurança > Abrir mesmo assim.
   Sem `xattr -d`.

Verificação: DMG monta e mostra app, atalho e `LICENSES/`.

### 6. Teste de instalação limpa

1. Montar o DMG em outro Mac sem Homebrew (ou copiar o DMG com quarentena).
2. Arrastar para `/Applications`.
3. Abrir pelo Finder, sem `xattr -d`: clique direito > Abrir na primeira vez.
4. Conferir: Rack na raiz, AU INSERT visível (nenhum AU carregado por padrão),
   nenhum timbre de fábrica e o estado vazio explicando como carregar um SF2 ou WAV.
5. Carregar um SF2 do usuário: drumpad e pads tocam, teclado MIDI responde,
   preset salvo em `~/Library/Application Support/StagEasy/`.
6. Desmontar e apagar o app. Repetir uma vez.

Verificação: abre sem crash e sem depender de `/opt/homebrew`, adiciona um AU de
efeito quando existe um instalado, e toca som depois que o usuário carrega o SF2.

### 7. Automação e release

1. Script `scripts/package-dmg.sh` com as etapas 0–3 (ad-hoc, sem hardened
   runtime) e 5: build, checagem de que nenhum timbre nem plugin AU foi copiado,
   cópia das dylibs com `install_name_tool` e `@rpath`, assinatura ad-hoc de dentro
   para fora, DMG e `LICENSES/` com `LICENSES/source/`.
2. Criar repo público no GitHub na conta `llldc21`, adicionar `origin` e enviar
   o histórico inicial.
3. Tag `v0.1.0` e DMG (com `LICENSES/` e `LICENSES/source/`) anexado na release.
4. Quando houver Developer ID, acrescentar ao script assinatura Developer ID,
   hardened runtime e notarização, e revalidar as dylibs.
5. Automação no GitHub Actions: `.github/workflows/dmg.yml` roda este script
   em push para `main`, push de tag `v*` e `workflow_dispatch`, num runner
   macOS arm64.

Verificação: o script refaz o DMG do zero; o teste da etapa 6 passa; repositório
público tem tag `v0.1.0` e release com o DMG.

### Automação no GitHub Actions

O workflow `.github/workflows/dmg.yml` não duplica a lógica do script: instala
as dependências (`fluid-synth`, `json-c`, `pkg-config`), roda `npm ci` na UI e
chama `scripts/package-dmg.sh`.

- **Gatilhos**: push em `main`, push de tags `v*` e `workflow_dispatch`.
- **Runner**: `macos-15` arm64, com Homebrew em `/opt/homebrew` (o workflow
  confere `uname -m` e o prefixo do Homebrew).
- **Artefato**: `stag-easy-dmg`, com `build/StagEasy-*-arm64.dmg`, retenção de
  30 dias.
- **Por merge**: push em `main` publica uma pre-release própria `dmg-<sha7>`,
  com o DMG nomeado pelo commit e `CFBundleVersion` igual ao número da execução.
  Rerun do mesmo commit atualiza a mesma release, sem duplicar. `dmg-latest` não
  é mais atualizada; o histórico fica em Releases.
- **Tag**: push de tag `v*` anexa o DMG à release daquela tag, criando a release
  se ela não existir.
- **Permissões**: `contents: write`, usando o `GITHUB_TOKEN` automático. Sem
  secrets extras.
- **Concorrência**: um grupo por ref, com `cancel-in-progress: false`, para um
  push novo não derrubar um build que ainda vai publicar o DMG.

A assinatura continua ad-hoc, sem Developer ID nem notarização: o macOS avisa
na primeira abertura do DMG baixado. Abra com clique direito > Abrir, ou em
Ajustes > Privacidade e Segurança > Abrir mesmo assim.

## Riscos e bloqueios

- **Assinatura ad-hoc**: o macOS mostra aviso de segurança na primeira abertura
  de DMG baixado. Instrução de clique direito > Abrir cobre. Não é bloqueio desta
  entrega; melhora quando houver Developer ID.
- **Libs do Homebrew**: dependência transitiva esquecida quebra em outro Mac.
  Fechar o grafo com `otool -L` recursivo e testar em outro Mac.
- **Hardened runtime com ad-hoc**: quebra o carregamento das dylibs do bundle
  (`different Team IDs`). Não usar hardened runtime no ad-hoc; juntar com
  Developer ID e notarização. Nunca usar `disable-library-validation`.
- **FluidSynth é LGPL**: dylib separada, licença em `LICENSES/`, fonte em
  `LICENSES/source/` e forma de trocar a biblioteca. Trocar a dylib quebra a
  assinatura até reassinar ad-hoc.
- **Dependência copyleft transitiva**: readline é GPL-3.0 e entra via FluidSynth;
  LGPL/GPL de terceiros exigem fonte correspondente. A auditoria (P9a) lista todos
  os componentes copyleft e cada um leva fonte da versão exata em `LICENSES/source/`.
  O código do app continua MIT; o bundle combina libs GPL/LGPL, e distribuir o
  binário segue essas licenças, com textos e fonte correspondente em `LICENSES/`.
- **Sem timbre de fábrica**: o app abre mudo de propósito. O primeiro uso precisa
  do estado vazio indicando onde carregar o SF2/WAV do usuário.
- **AU de terceiros**: plugins vêm do sistema ou do usuário e não são bundled.
  Preset com AU ausente não pode quebrar a abertura. Um AU com defeito pode
  derrubar o app; por isso ele só carrega por ação do usuário.
- **Notarização rejeita** código aninhado não assinado. Só relevante quando a
  identidade existir; corrigir a etapa 3 antes da 4.
- **Intel** fica de fora no V1 arm64.
- **Servidor HTTP local**: confirmar que o Firewall do macOS não pede permissão a
  cada abertura.

## Critérios de aceite

- P1: build de release arm64 abre e mostra a Rack.
- P2: app empacotado tem AU INSERT e hospeda AUs de efeito instalados. Nenhum AU
  é copiado para o bundle. Preset com AU ausente abre e reporta o erro.
- P3: entrega ad-hoc sem hardened runtime e sem `disable-library-validation`.
  Entitlements sem sandbox. `allow-jit` só se comprovadamente necessário, e só
  quando o hardened runtime voltar com Developer ID.
- P4: `otool -L` recursivo do bundle sem `/opt/homebrew` e sem caminho absoluto
  da máquina de build.
- P5: DMG com quarentena abre em outro Mac sem Homebrew via Finder > Abrir.
- P6: bundle com zero arquivos de timbre (`.sf2`, `.wav`).
- P7: primeiro uso mostra o estado vazio explicando como carregar SF2/WAV.
- P8: após o usuário carregar um SF2, drumpad e pads tocam, MIDI responde e o
  preset persiste em `~/Library/Application Support/StagEasy/`.
- P9: `LICENSES/` no DMG traz licença do app (MIT), avisos de todas as
  dependências, instrução de troca da dylib com reassinatura ad-hoc e
  `LICENSES/source/` com o código-fonte correspondente da versão exata de cada
  componente LGPL/GPL do bundle. FluidSynth continua como dylib separada.
- P9a: auditoria de licenças do bundle e dos pacotes npm: todas open-source,
  nenhuma proprietária, todas listadas em `LICENSES/`; todo componente LGPL/GPL
  tem fonte correspondente em `LICENSES/source/`.
- P9b: ao abrir, o app carrega apenas as libs open-source do bundle; nenhuma
  dylib de terceiro é copiada para ele. AUs de efeito instalados entram só por
  ação do usuário, assim como os sons (SF2/WAV).
- P10: `scripts/package-dmg.sh` refaz o DMG do zero pelas etapas 0–3 (ad-hoc)
  e 5, incluindo a cópia das dylibs e `LICENSES/source/`.
- P11: repo público `llldc21/stag-easy` com commit inicial, tag `v0.1.0` e
  release com o DMG.
- P12 (adiado): DMG com Developer ID assinado, hardened runtime, notarizado e
  grampeado, aceito por `spctl`, com as dylibs carregando.

## Definição de pronto

- DMG arm64 gerado por script, assinado ad-hoc (sem hardened runtime), com `LICENSES/`.
- Nenhuma referência a `/opt/homebrew` no bundle.
- App abre por outro Mac com quarentena, com AU INSERT e sem timbre de fábrica.
- Usuário carrega o SF2 dele e o som e o MIDI funcionam.
- Repo público criado, tag `v0.1.0` e DMG na release.
- Developer ID, notarização e grampo ficam para depois, quando houver identidade.
