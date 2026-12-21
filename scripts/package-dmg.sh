#!/usr/bin/env bash
# Empacota o StagEasy num DMG arm64: build, dylibs portáveis, assinatura
# ad-hoc de dentro para fora, LICENSES/ com fonte e DMG. O ícone do volume usa
# SetFile, do Command Line Tools.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
APP="$ROOT/app/build/StagEasy.app"
BINARY="$APP/Contents/MacOS/StagEasy"
FRAMEWORKS="$APP/Contents/Frameworks"
ENTITLEMENTS="$ROOT/app/StagEasy.entitlements"

die() { printf 'erro: %s\n' "$*" >&2; exit 1; }

command -v otool >/dev/null || die "otool não encontrado"
command -v install_name_tool >/dev/null || die "install_name_tool não encontrado"
command -v codesign >/dev/null || die "codesign não encontrado"
command -v hdiutil >/dev/null || die "hdiutil não encontrado"
command -v SetFile >/dev/null || die "SetFile não encontrado; instale o Command Line Tools (xcode-select --install)"

printf '== build da UI e do app\n'
(cd "$ROOT/ui" && npm run build)
make -C "$ROOT/app" ui
# Uma execução anterior deste script reescreve o binário in place. Relinka para
# voltar às dependências originais antes de medir ou testar.
if otool -L "$ROOT/app/build/StagEasy.app/Contents/MacOS/StagEasy" 2>/dev/null | grep -q '@rpath/'; then
  rm -f "$ROOT/app/build/StagEasy.app/Contents/MacOS/StagEasy"
fi
make -C "$ROOT/app" app
make -C "$ROOT" test
make -C "$ROOT/app" test

# CI passes BUILD_NUMBER and DMG_SUFFIX; local builds keep the plain name.
if [[ -n ${BUILD_NUMBER:-} ]]; then
  /usr/libexec/PlistBuddy -c "Set :CFBundleVersion $BUILD_NUMBER" \
    "$APP/Contents/Info.plist"
fi

VERSION=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' \
  "$APP/Contents/Info.plist")
DMG="$ROOT/build/StagEasy-$VERSION${DMG_SUFFIX:+-$DMG_SUFFIX}-arm64.dmg"

printf '== etapa 0: bundle sem arquivos de timbre\n'
# Inserts AU usam plugins instalados no sistema/usuário; nada de AU é copiado
# para o bundle. Só os timbres (.sf2/.wav) não pertencem ao pacote.
if find "$APP" -type f \( -iname '*.sf2' -o -iname '*.wav' \) | grep -q .; then
  die "o bundle contém arquivo de timbre (.sf2/.wav)"
fi

printf '== etapa 2: dylibs portáveis\n'
rm -rf "$FRAMEWORKS"
mkdir -p "$FRAMEWORKS"

# Fecha o grafo de dependências e copia cada dylib do Homebrew para Frameworks.
LIBS=()
LIB_NAMES=()
while IFS= read -r line; do
  LIBS+=("${line#*$'\t'}")
  LIB_NAMES+=("${line%%$'\t'*}")
done < <(python3 - "$BINARY" <<'PY'
import os, subprocess, sys

root = sys.argv[1]
seen = set()
order = []
links = {}
queue = [root]
while queue:
    current = queue.pop()
    out = subprocess.run(["otool", "-L", current], capture_output=True,
                         text=True, check=True).stdout.splitlines()[1:]
    for line in out:
        dep = line.strip().split(" (")[0]
        if not dep.startswith("/opt/homebrew/"):
            continue
        real = os.path.realpath(dep)
        link = os.path.basename(dep)
        if link in links and links[link] != real:
            raise SystemExit(f"conflito de nome de dylib: {link}")
        links[link] = real
        if real not in seen:
            seen.add(real)
            order.append(real)
            queue.append(dep)
for link in sorted(links):
    print(f"{link}\t{links[link]}")
PY
)
[[ ${#LIBS[@]} -gt 0 ]] || die "nenhuma dylib do Homebrew encontrada"

for i in "${!LIBS[@]}"; do
  cp -f "${LIBS[$i]}" "$FRAMEWORKS/${LIB_NAMES[$i]}"
  chmod u+w "$FRAMEWORKS/${LIB_NAMES[$i]}"
done

# Reescreve id e dependências para @rpath, no executável e em cada dylib.
rewrite() {
  local file=$1
  local id=$2
  if [[ -n $id ]]; then
    install_name_tool -id "@rpath/$id" "$file"
  fi
  local dep
  while IFS= read -r dep; do
    case "$dep" in
      /opt/homebrew/*)
        install_name_tool -change "$dep" "@rpath/$(basename "$dep")" "$file"
        ;;
    esac
  done < <(otool -L "$file" | tail -n +2 | awk '{print $1}')
}

for base in "${LIB_NAMES[@]}"; do
  rewrite "$FRAMEWORKS/$base" "$base"
done
rewrite "$BINARY" ""

install_name_tool -delete_rpath "@executable_path/../Frameworks" "$BINARY" 2>/dev/null || true
install_name_tool -add_rpath "@executable_path/../Frameworks" "$BINARY"

# Nenhum caminho do Homebrew ou da máquina de build pode sobrar.
check_binary() {
  local file=$1
  if otool -L "$file" | tail -n +2 | awk '{print $1}' | grep -qv \
    -e '^/System/' -e '^/usr/lib/' -e '^@rpath/' -e '^@executable_path/' -e '^@loader_path/'; then
    die "dependência não portátil em $file: $(otool -L "$file" | grep -v '^/System/' | grep -v '^/usr/lib/')"
  fi
}
check_binary "$BINARY"
for lib in "$FRAMEWORKS"/*.dylib; do
  check_binary "$lib"
done
if otool -L "$BINARY" "$FRAMEWORKS"/*.dylib | grep -q '/opt/homebrew'; then
  die "sobrou caminho /opt/homebrew"
fi

printf '== etapa 3: assinatura ad-hoc de dentro para fora\n'
for lib in "$FRAMEWORKS"/*.dylib; do
  codesign --force --sign - "$lib"
done
codesign --force --sign - --entitlements "$ENTITLEMENTS" "$APP"
codesign --verify --deep --strict --verbose=2 "$APP"
if codesign -dvv "$APP" 2>&1 | grep -q 'flags=.*runtime'; then
  die "hardened runtime não pode ser usado com assinatura ad-hoc"
fi

printf '== etapa 5: LICENSES e DMG\n'
LIC_DIR="$ROOT/build/licenses"
DOWNLOADS="$ROOT/build/downloads"
rm -rf "$LIC_DIR"
mkdir -p "$LIC_DIR/source" "$DOWNLOADS"
cp "$ROOT/LICENSE" "$LIC_DIR/StagEasy-MIT.txt"
cp "$ROOT/packaging/licenses/README.md" "$ROOT/packaging/licenses/THIRD-PARTY.md" "$LIC_DIR/"

formula_version() {
  local want=$1 lib
  for lib in "${LIBS[@]}"; do
    case "$lib" in
      "/opt/homebrew/Cellar/$want/"*)
        printf '%s\n' "$lib" | sed -E 's#^/opt/homebrew/Cellar/[^/]+/([^/]+)/.*#\1#'
        return 0
        ;;
    esac
  done
  return 1
}

FORMULAS=$(for lib in "${LIBS[@]}"; do
  printf '%s\n' "$lib" | sed -E 's#^/opt/homebrew/(Cellar|opt)/([^/]+)/.*#\2#'
done | sort -u)

for formula in $FORMULAS; do
  prefix=$(brew --prefix "$formula")
  mkdir -p "$LIC_DIR/$formula"
  find "$prefix" -maxdepth 1 -type f \
    \( -iname 'COPYING*' -o -iname 'LICENSE*' -o -iname 'NOTICE*' \) \
    -exec cp {} "$LIC_DIR/$formula/" \;
done

# Componentes copyleft do bundle: fonte da versão exata.
COPYLEFT=(fluid-synth libsndfile readline mpg123 lame)
{
  printf '# Informações de build\n\n'
  printf 'Dylibs dos bottles oficiais do Homebrew para macOS arm64, sem patches locais.\n'
  printf 'A fórmula e as flags ficam em https://github.com/Homebrew/homebrew-core.\n\n'
} > "$LIC_DIR/BUILD-INFO.md"
for formula in "${COPYLEFT[@]}"; do
  meta=$(brew info --json=v2 --formula "$formula")
  url=$(printf '%s' "$meta" | python3 -c \
    'import json,sys; f=json.load(sys.stdin)["formulae"][0]; print(f["urls"]["stable"]["url"])')
  sha=$(printf '%s' "$meta" | python3 -c \
    'import json,sys; f=json.load(sys.stdin)["formulae"][0]; print(f["urls"]["stable"].get("checksum",""))')
  version=$(formula_version "$formula")
  file=$(basename "${url%%\?*}")
  cache="$DOWNLOADS/$file"
  if [[ ! -f $cache ]]; then
    if ! curl -fL --retry 3 -o "$cache" "$url"; then
      # SourceForge recusa este host; o release oficial no GitHub tem a mesma versão.
      case "$formula" in
        lame)
          tag="RELEASE__$(printf '%s' "$version" | tr . _)"
          url="https://github.com/enzo1982/lame/archive/refs/tags/$tag.tar.gz"
          sha=""
          curl -fL --retry 3 -o "$cache" "$url"
          ;;
        *) die "não baixou a fonte de $formula: $url" ;;
      esac
    fi
    printf '%s\n' "$url" > "$cache.url"
  fi
  used_url=$(cat "$cache.url" 2>/dev/null || printf '%s' "$url")
  if [[ -n $sha && $used_url == "$url" ]]; then
    printf '%s  %s\n' "$sha" "$cache" | shasum -a 256 -c -
  fi
  cp "$cache" "$LIC_DIR/source/$formula-$version-$file"
  formula_path=$(printf '%s' "$meta" | python3 -c \
    'import json,sys; f=json.load(sys.stdin)["formulae"][0]; print(f.get("ruby_source_path",""))')
  if [[ -n $formula_path ]]; then
    curl -fsSL "https://raw.githubusercontent.com/Homebrew/homebrew-core/HEAD/$formula_path" \
      -o "$LIC_DIR/source/$formula-$version-formula.rb" || true
  fi
  printf -- '- %s %s: %s\n' "$formula" "$version" "$url" >> "$LIC_DIR/BUILD-INFO.md"
done
{
  printf '\nA fórmula Ruby de cada componente fica em `source/`. Ela lista as\n'
  printf 'dependências, flags e patches usados pelo bottle do Homebrew.\n'
} >> "$LIC_DIR/BUILD-INFO.md"

STAGE="$ROOT/build/dmg"
RW_DMG="$ROOT/build/StagEasy-$VERSION-rw.dmg"
ICON="$ROOT/app/resources/StagEasy.icns"
[[ -f "$ICON" ]] || die "ícone do app não encontrado: $ICON"
rm -rf "$STAGE" "$DMG" "$RW_DMG"
mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
cp -R "$LIC_DIR" "$STAGE/LICENSES"

MOUNT=$(mktemp -d "${TMPDIR:-/tmp}/stageasy-dmg.XXXXXX")
cleanup() {
  hdiutil detach -quiet "$MOUNT" 2>/dev/null || true
  rmdir "$MOUNT" 2>/dev/null || true
  rm -f "$RW_DMG"
}
trap cleanup EXIT

# O bit de ícone do volume só vale no volume montado, então cria gravável,
# marca o ícone e converte para comprimido.
hdiutil create -quiet -volname "StagEasy $VERSION" -srcfolder "$STAGE" \
  -ov -format UDRW "$RW_DMG"
hdiutil attach -quiet -nobrowse -noautoopen -mountpoint "$MOUNT" "$RW_DMG"
cp "$ICON" "$MOUNT/.VolumeIcon.icns"
SetFile -a C "$MOUNT"
hdiutil detach -quiet "$MOUNT"
hdiutil convert -quiet "$RW_DMG" -format UDZO -o "$DMG"
rm -f "$RW_DMG"

codesign --force --sign - "$DMG"
hdiutil verify "$DMG" >/dev/null

hdiutil attach -quiet -nobrowse -readonly -mountpoint "$MOUNT" "$DMG"
[[ -d "$MOUNT/StagEasy.app" ]] || die "DMG sem StagEasy.app"
[[ -L "$MOUNT/Applications" ]] || die "DMG sem atalho de Applications"
[[ -d "$MOUNT/LICENSES/source" ]] || die "DMG sem LICENSES/source"
[[ -f "$MOUNT/.VolumeIcon.icns" ]] || die "DMG sem ícone do volume"
cmp -s "$ICON" "$MOUNT/.VolumeIcon.icns" || die "ícone do volume difere do app"
GetFileInfo -a "$MOUNT" | grep -q C || die "volume sem o bit de ícone (SetFile -a C)"
hdiutil detach -quiet "$MOUNT"
rmdir "$MOUNT"
trap - EXIT

printf 'DMG: %s\n' "$DMG"
