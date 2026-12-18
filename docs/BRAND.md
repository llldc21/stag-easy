# Marca do StagEasy

Fonte da verdade: `Shared/marca-stag-easy/brand-final.md` (2026-12-18).
Este guia é a versão curta usada pelo repositório.

## Logo

Direção **Arpejo**: cinco teclas em alturas diferentes, a do meio soa.

| Versão | Arquivo | Uso |
|---|---|---|
| Escura (principal) | `assets/brand/stageasy-icon.svg` | ícone do app, favicon, fundo escuro |
| Clara | `assets/brand/stageasy-icon-light.svg` | documentos e fundo claro |
| Mono | `assets/brand/stageasy-icon-mono.svg` | um tom, carimbo e peça impressa |
| PNG 1024 | `assets/brand/stageasy-icon-1024.png` | origem do `.icns` e dos favicons |

- Respiro mínimo: a altura de uma tecla em todos os lados.
- Tamanho mínimo seguro: 48 px. Em 16 px os entalhes somem.
- Não estique, gire, incline, sombreie, use degradê ou recolorir fora da paleta.
- Nunca use o logo inteiro em Holofote.

## Paleta

| Token | Nome | Hex | Uso |
|---|---|---|---|
| `ink` | Tinta | `#121417` | fundo escuro, texto, logo |
| `paper` | Papel | `#F5F1E8` | fundo claro, texto sobre Tinta |
| `spot` | Holofote | `#FFB43A` | ação, destaque, nota ativa |
| `signal` | Sinal | `#3DD6C3` | medidor, estado bom, detalhe técnico |
| `coral` | Coral | `#FF6B5A` | erro e alerta, nunca decoração |

Superfícies derivadas da Tinta: `surface-deep`, `surface`, `line`, `line-strong`
(definidas em `ui/src/index.css`).

Contraste: Tinta sobre Papel 16,37:1; Tinta sobre Holofote 10,40:1; Tinta sobre
Sinal 10,20:1; Tinta sobre Coral 6,59:1. Papel sobre Holofote 1,57:1, não use.

Branco e preto com opacidade são neutros permitidos na UI. Qualquer outra cor
precisa ser um token de `ui/src/index.css`.

## Tipografia

| Papel | Fonte | Peso |
|---|---|---|
| Títulos e nome | Sora | SemiBold (600) |
| Interface e texto | Inter | Regular (400), Medium (500) |
| Números, BPM, oitava | JetBrains Mono | Medium (500) |

Escala: 12, 14, 16, 20, 28, 40. Entrelinha 1.4 no texto e 1.1 em título grande.

As três são Google Fonts, licença OFL. Os arquivos WOFF2 e as licenças ficam em
`ui/src/assets/fonts/`. O app roda offline: nunca carregue fonte por CDN.

## Arquivos e geração

```sh
# ícone do app (.icns) a partir do PNG 1024
scripts/make-icons.sh

# favicons: 16 px usa a versão simplificada, sem entalhes
rsvg-convert -w 16 -h 16 assets/brand/stageasy-icon-16.svg -o ui/public/favicon-16.png
rsvg-convert -w 32 -h 32 assets/brand/stageasy-icon.svg -o ui/public/favicon-32.png
rsvg-convert -w 180 -h 180 assets/brand/stageasy-icon.svg -o ui/public/apple-touch-icon.png
```

`rsvg-convert` vem do `librsvg` (`brew install librsvg`).

O `app/Info.plist` aponta `CFBundleIconFile` para `StagEasy` e o `app/Makefile`
copia o `.icns` para `Contents/Resources/`.

## UI

- Tokens em `ui/src/index.css` com o `@theme` do Tailwind v4.
- `npm run check:tokens` falha se um componente usar hex ou uma cor nomeada do
  Tailwind fora dos tokens.
- O `prebuild` roda essa checagem antes do `vite build`.

## O que a marca nunca promete

Latência zero, "nunca trava", "infalível", "o melhor", depoimento ou número que
não existe, preço sem confirmação do dono, compatibilidade não testada.
