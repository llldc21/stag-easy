# Dependências do StagEasy

Auditoria do bundle macOS e dos pacotes npm usados na build da UI. Todas as
entradas são open-source. Nenhum plugin de áudio (AU) ou dylib de terceiro é
copiado para o bundle. AUs de efeito instalados no sistema ou no usuário podem
ser carregados em execução, por ação do usuário.

## Bibliotecas no bundle

| Dylib | Componente | Versão | Licença |
|---|---|---|---|
| libfluidsynth.3.dylib | FluidSynth | 2.6.4 | LGPL-2.1-or-later |
| libjson-c.5.dylib | json-c | 0.19 | MIT |
| libsndfile.1.dylib | libsndfile | 1.2.2 | LGPL-2.1-or-later |
| libportaudio.2.dylib | PortAudio | 19.7.0 | MIT |
| libreadline.8.dylib | GNU Readline | 8.3.6 | GPL-3.0-or-later |
| libogg.0.dylib | libogg | 1.3.6 | BSD-3-Clause |
| libvorbis.0.dylib | libvorbis | 1.3.7 | BSD-3-Clause |
| libvorbisenc.2.dylib | libvorbis | 1.3.7 | BSD-3-Clause |
| libFLAC.14.dylib | FLAC (libFLAC) | 1.5.0 | BSD-3-Clause (Xiph) |
| libopus.0.dylib | Opus | 1.6.1 | BSD-3-Clause |
| libmpg123.0.dylib | mpg123 | 1.34.1 | LGPL-2.1-only |
| libmp3lame.0.dylib | LAME | 4.1 | LGPL-2.0-or-later |

FluidSynth, libsndfile, Readline, mpg123 e LAME são copyleft. O código-fonte da
versão exata está em `source/`.

## Pacotes npm da UI

A UI usa React, Vite, Tailwind CSS e as dependências transitivas travadas em
`ui/package-lock.json`. A auditoria do lockfile encontrou apenas licenças
open-source: MIT, ISC, BSD-3-Clause, Apache-2.0, MPL-2.0, 0BSD e
BlueOak-1.0.0. Nenhuma proprietária.

O bundle da UI compila para JavaScript e CSS estáticos. Nenhum servidor npm
roda dentro do app.

## Frameworks da Apple

Cocoa, WebKit, AudioToolbox, CoreAudio, CoreMIDI e UniformTypeIdentifiers vêm
do macOS e seguem os termos da Apple, fora deste pacote.
