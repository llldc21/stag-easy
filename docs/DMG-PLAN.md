# Plano: empacotar o StagEasy em DMG

Status: planejado, não executado. Nada aqui foi rodado ainda.

## Estado atual

- `app/Makefile` gera `app/build/StagEasy.app` e assina ad-hoc (`codesign --sign -`).
- `Info.plist`: `com.stageasy.app`, versão `0.1.0` (build `1`), mínimo macOS 13.
- O binário é arm64, compilado neste Mac. As bibliotecas vêm do Homebrew
  (`/opt/homebrew`: `fluidsynth`, `json-c`).
- Sem certificado Developer ID, sem hardened runtime, sem notarização.
- Sem git até esta tarefa; o histórico começa no commit inicial.

## Decisões a travar antes de executar

| Decisão | Opções | Recomendação |
|---|---|---|
| Arquitetura | arm64 só, ou universal | arm64 no V1. Universal exige libs x86_64 e dobra o trabalho de empacotamento. |
| Identidade | Developer ID Application, ou ad-hoc | Developer ID. Sem ela o macOS bloqueia a abertura com aviso do Gatekeeper. |
| Conta Apple | Apple ID + senha de app, ou chave de API | Chave de API do App Store Connect no `notarytool` é mais estável que senha de app. |
| Timbres no pacote | incluir SF2, ou não | Não incluir. São grandes e de licença própria. O app abre sem timbre e carrega da biblioteca do usuário. |
| Sandbox | com ou sem | Sem sandbox no V1. O app já usa o disco inteiro e um servidor HTTP local. |

## Etapas

Cada etapa termina num estado verificável.

### 1. Build de release e conteúdo do bundle

1. `cd ui && npm run build`
2. `cd app && make ui && make app`
3. Conferir `file app/build/StagEasy.app/Contents/MacOS/StagEasy`: `arm64`.
4. Conferir que a UI copiada é a versão da Rack: raiz `''` aponta para `Rack`.

Verificação: `app/build/StagEasy.app` abre com `open` e mostra a Rack.

### 2. Tornar o app portátil (dependências)

Hoje o executável aponta para `/opt/homebrew/...`, que não existe em outro Mac.
Isso quebra antes de qualquer DMG.

1. Criar `Contents/Frameworks`.
2. Copiar `libfluidsynth`, `libjson-c` e as dependências delas.
3. Corrigir com `install_name_tool -change` e `-add_rpath @executable_path/../Frameworks`.
4. Conferir `otool -L` sem caminho absoluto do Homebrew.

Verificação: `otool -L` limpo e o app abre com o Homebrew temporariamente fora do
`PATH` (as libs vêm do bundle).

### 3. Entitlements e hardened runtime

1. Criar `app/StagEasy.entitlements`. Começar vazio: sem sandbox, sem JIT extra.
2. Testar WKWebView com `--options runtime`. Se o JavaScript for bloqueado, avaliar
   `com.apple.security.cs.allow-jit` (só o necessário).
3. Não usar `--deep` para assinar. Assinar de dentro para fora:
   dylibs → frameworks → app.
4. Assinar com `codesign --force --options runtime --entitlements ... --sign "Developer ID Application: ..."`.

Verificação: `codesign --verify --deep --strict --verbose=2` e `codesign -dv --entitlements -`.
O app abre e toca som com o hardened runtime.

### 4. Notarizar o app

1. `ditto -c -k --keepParent app/build/StagEasy.app StagEasy.zip`
2. `xcrun notarytool submit StagEasy.zip --keychain-profile stageasy --wait`
3. `xcrun stapler staple app/build/StagEasy.app`
4. `xcrun stapler validate app/build/StagEasy.app`
5. `spctl -a -t exec -vv app/build/StagEasy.app` deve dizer `accepted`.

Verificação: app aceito pelo Gatekeeper em uma conta nova, sem `xattr -d`.

### 5. Montar o DMG

1. Instalar `create-dmg` (`brew install create-dmg`).
2. Conteúdo: `StagEasy.app`, atalho para `/Applications` e `LICENSES/`.
3. Nome: `StagEasy-0.1.0-arm64.dmg`.
4. Assinar o DMG com a mesma identidade.
5. Notarizar e grampear o DMG: `xcrun notarytool submit ... --wait`, `xcrun stapler staple ...`, `xcrun stapler validate ...`.

Verificação: `spctl -a -t open --context context:primary-signature -vv StagEasy-0.1.0-arm64.dmg`.

### 6. Teste de instalação limpa

1. Montar o DMG.
2. Arrastar para `/Applications`.
3. Abrir pelo Finder, sem clique direito.
4. Conferir: Rack na raiz, som no drumpad, MIDI do teclado, preset salvo em
   `~/Library/Application Support/StagEasy/`.
5. Desmontar e apagar o app. Repetir uma vez.

Verificação: abre sem aviso e toca som numa conta de usuário sem ferramentas de dev.

### 7. Automação e release

1. Script `scripts/package-dmg.sh` com as etapas 1–5.
2. Certificado e perfil do `notarytool` no keychain da máquina que empacota.
3. Tag no git (`v0.1.0`) e o DMG anexado na release.
4. No futuro, rodar o script num CI com macOS.

Verificação: o script refaz o DMG do zero e o teste da etapa 6 passa.

## Riscos e bloqueios

- **Sem certificado Developer ID**, só sai DMG ad-hoc. O macOS mostra aviso e o
  usuário precisa liberar em Ajustes ou clicar direito > Abrir. Isso é um produto
  pior, mas não impede um DMG de teste.
- **Libs do Homebrew** presas ao caminho local quebram em outro Mac. A etapa 2 é
  obrigatória, não opcional.
- **FluidSynth é LGPL.** Distribuir o app exige aviso de licença e forma de trocar
  a biblioteca. Empacotar como dylib separada atende melhor que estático.
- **Sem timbre de fábrica**, o app abre mudo numa instalação nova. Decidir se o
  primeiro uso mostra uma mensagem para carregar SF2.
- **Notarização rejeita** código aninhado não assinado. Corrigir a etapa 3 antes da 4.
- **Intel** fica de fora se o V1 for arm64.
- **Servidor HTTP local**: confirmar que o Firewall do macOS não pede permissão a
  cada abertura.

## Definição de pronto

- DMG assinado, notarizado e grampeado.
- App abre pelo Finder numa conta sem ferramentas de dev, sem aviso.
- Rack na raiz, som e MIDI funcionando.
- Licenças dentro do DMG.
- Script reproduzível e tag no git.
