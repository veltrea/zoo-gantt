#!/usr/bin/env bash
#
# build-mac.sh — ZooGantt.fmplugin (macOS) をビルドして ad-hoc 署名する。
#
#   ./build-mac.sh              ビルド + 署名(ホスト arch のみ)
#   UNIVERSAL=1 ./build-mac.sh  arm64 + x86_64 のユニバーサル
#   INSTALL=1 ./build-mac.sh    ビルド後 Extensions/ に配置
#
# ランタイム依存なし(gantt.html は dhtmlxgantt.js/css inline 済みの自己完結 HTML)。
# src/gantt_mac.mm が存在するときだけ WebView モーダル/オフスクリーン Export を含める
# (フェーズ 0/2 では zgt_Version のみ動く空プラグイン)。
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SDK="${SDK:-$HERE/../PlugInSDK}"
HDRS="$HERE/Headers"

PLUGIN_NAME="ZooGantt"
OUT="$HERE/build"
APP="$OUT/$PLUGIN_NAME.fmplugin"
MACOS="$APP/Contents/MacOS"

MM="$HERE/src/gantt_mac.mm"

# --- 健全性チェック ---------------------------------------------------------
[[ -d "$HDRS/FMWrapper" ]] || { echo "ERROR: FMWrapper ヘッダーが無い: $HDRS/FMWrapper" >&2; exit 1; }
[[ -d "$SDK/Libraries/Mac/FMWrapper.framework" ]] || { echo "ERROR: FMWrapper.framework が無い: $SDK/Libraries/Mac" >&2; exit 1; }
if [[ -f "$MM" ]]; then
    [[ -f "$HERE/src/gantt_bundle.h" ]] || { echo "ERROR: src/gantt_bundle.h が無い。tools/embed_gantt.py を実行" >&2; exit 1; }
fi

compile_glue () {  # $1 = arch, $2 = out
    local arch="$1" out="$2"
    local objs=()
    if [[ -f "$MM" ]]; then
        # Objective-C++(WKWebView モーダル/オフスクリーン)は ARC で個別コンパイル。
        local mmobj="$OUT/gantt_mac-$arch.o"
        clang++ -c -std=c++17 -arch "$arch" -mmacosx-version-min=11.0 -O2 -fobjc-arc -fPIC \
            -I"$HERE/src" "$MM" -o "$mmobj"
        objs+=("$mmobj")
    fi
    clang++ -std=c++17 -arch "$arch" -mmacosx-version-min=11.0 -O2 -fexceptions -fPIC \
        -I"$HDRS" -I"$HERE/src" \
        $( [[ -f "$MM" ]] && echo "-DZGT_HAVE_MAC_MODAL=1" ) \
        -bundle -F"$SDK/Libraries/Mac" -framework FMWrapper -framework WebKit -framework Cocoa \
        -Wl,-exported_symbol,_FMExternCallProc \
        -o "$out" \
        "$HERE/src/ZooGantt.cpp" ${objs[@]+"${objs[@]}"}
}

# --- バンドル構築 -----------------------------------------------------------
rm -rf "$APP"; mkdir -p "$MACOS"
cp "$HERE/Info.plist" "$APP/Contents/Info.plist"
printf 'FMXTZgnt' > "$APP/Contents/PkgInfo"

ARCHES=()
if [[ "${UNIVERSAL:-0}" == "1" ]]; then ARCHES=(arm64 x86_64); else ARCHES=("$(uname -m)"); fi

PARTS=()
for a in "${ARCHES[@]}"; do
    echo "==> building $a"
    compile_glue "$a" "$MACOS/${PLUGIN_NAME}.$a"
    PARTS+=("$MACOS/${PLUGIN_NAME}.$a")
done

if [[ ${#PARTS[@]} -gt 1 ]]; then
    lipo -create "${PARTS[@]}" -output "$MACOS/$PLUGIN_NAME"
    rm -f "${PARTS[@]}"
else
    mv "${PARTS[0]}" "$MACOS/$PLUGIN_NAME"
fi

# --- ad-hoc 署名(同梱物配置後に deep)--------------------------------------
echo "==> ad-hoc deep sign"
codesign --remove-signature "$APP" 2>/dev/null || true
codesign --sign - --deep --force --timestamp=none "$APP"

echo "==> verify"
codesign --verify --verbose "$APP"
echo "    arch: $(lipo -archs "$MACOS/$PLUGIN_NAME")"
echo "    size: $(du -h "$MACOS/$PLUGIN_NAME" | cut -f1)"
nm -gU "$MACOS/$PLUGIN_NAME" | grep -i FMExternCallProc || true
echo "==> built: $APP"

if [[ "${INSTALL:-0}" == "1" ]]; then
    DEST="$HOME/Library/Application Support/FileMaker/Extensions"
    mkdir -p "$DEST"; rm -rf "$DEST/$PLUGIN_NAME.fmplugin"; cp -R "$APP" "$DEST/"
    echo "==> installed: $DEST/$PLUGIN_NAME.fmplugin  (FileMaker Pro を再起動)"
fi
