# StagEasy: licenças e notas de distribuição

Este DMG traz o app StagEasy (arm64) e as bibliotecas de terceiros que ele
carrega. O código do app é MIT. As bibliotecas mantêm as licenças delas.

## Como abrir na primeira vez (DMG baixado)

O macOS marca o arquivo com quarentena porque o app é assinado ad-hoc, sem
Developer ID. Abra sem remover a quarentena:

1. Monte o DMG e arraste o StagEasy para `/Applications`.
2. No Finder, clique com o botão direito no app e escolha **Abrir**.
3. Confirme **Abrir** no aviso.

Se o aviso não aparecer, use **Ajustes do Sistema > Privacidade e Segurança >
Abrir mesmo assim**. Não precisa de `xattr -d`.

Não há sandbox, hardened runtime, notarização nem conta Apple no V1. Isso muda
quando houver um Developer ID.

## Timbre

O app abre sem timbre de fábrica. Carregue um SF2 ou WAV seu no diálogo de
timbre. Nenhum `.sf2` ou `.wav` vai no pacote.

## Trocar a biblioteca FluidSynth

A FluidSynth fica como dylib separada, em
`StagEasy.app/Contents/Frameworks/libfluidsynth.3.dylib`, por causa da LGPL.
Para trocar por uma versão compatível:

1. Substitua o arquivo em `Contents/Frameworks/`.
2. Reassine ad-hoc dentro para fora:

```sh
codesign --force --sign - StagEasy.app/Contents/Frameworks/libfluidsynth.3.dylib
codesign --force --sign - StagEasy.app
```

Trocar a dylib quebra a assinatura até reassinar. A versão de ABI compatível é a
`libfluidsynth.3` para arm64.

## Como foi compilado

As dylibs vêm dos bottles oficiais do Homebrew para macOS arm64. As versões
exatas, as licenças e os endereços das fontes estão em `THIRD-PARTY.md`. As
flags e os patches são os da fórmula pública em
<https://github.com/Homebrew/homebrew-core>. Nenhum patch local foi aplicado.

O texto completo de cada licença fica em `LICENSES/<formula>/`. O código-fonte
correspondente das bibliotecas LGPL/GPL fica em `LICENSES/source/`.

Sem garantia. Veja cada licença para os termos.
