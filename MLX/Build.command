#!/bin/bash
# Source build. No Python, network or speech model is needed to build the app.
set -euo pipefail
umask 077
ulimit -c 0
unset CDPATH
cd "$(dirname "$0")"
if (( $# > 1 )); then exit 2; fi
mode=${1:-build-mlx}
case "$mode" in
  build-mlx|test-mlx|previews-mlx) ;;
  *) echo 'See bash voice help' >&2; exit 2 ;;
esac
if [[ $(uname -s) != Darwin ]]; then echo 'macOS 14.4+ required.' >&2; exit 1; fi
IFS=. read -r major minor _ < <(/usr/bin/sw_vers -productVersion)
if (( major < 14 || (major == 14 && minor < 4) )); then
    echo 'macOS 14.4+ required.' >&2; exit 1
fi
if ! /usr/bin/xcode-select -p >/dev/null 2>&1 || ! /usr/bin/xcrun --find clang++ >/dev/null 2>&1; then
    echo 'Configure Apple Command Line Tools or Xcode first.' >&2; exit 1
fi
mlx=${SKYDIVE_MLX_HOME:-"$HOME/Library/Application Support/Skydive Voice/MLX"}
python="$mlx/.venv/bin/python"
if [[ "$mode" == previews-mlx ]]; then
    exec /usr/bin/python3 -I -B Checks/sample.py --previews
fi
name='Skydive Voice MLX.app'
if [[ "$mode" == build-mlx && ( -e "$name" || -L "$name" ) ]]; then
    echo "Переместите предыдущую сборку $name из папки MLX и повторите запуск." >&2
    exit 1
fi
out=$(mktemp -d "$PWD/.build.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
app="$out/$name"
flags=(-O2 -std=c++17 -fobjc-arc -mmacosx-version-min=14.4 -Wall -Wextra -Werror
       -framework AppKit -framework AVFoundation -framework Vision -framework CoreGraphics -framework ScreenCaptureKit)
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
export TMPDIR="$out"
export CLANG_MODULE_CACHE_PATH="$out/modules"
/usr/bin/xcrun clang++ "${flags[@]}" Source/Reader.mm -o "$app/Contents/MacOS/SkydiveVoice"
/usr/bin/plutil -lint Resources/Info.plist
cp Resources/Info.plist "$app/Contents/"
cp Resources/worker.py Resources/number_words.py Resources/offline.sb "$app/Contents/Resources/"
/usr/bin/codesign --force --sign - "$app"
/usr/bin/codesign --verify --strict --deep --verbose=2 "$app"
if [[ "$mode" == test-mlx ]]; then
    /usr/bin/xcrun clang++ -O2 -std=c++17 -Wall -Wextra -Werror Checks/StreamBuffer.cpp -o "$out/StreamBuffer"
    "$out/StreamBuffer"
    for test in Packets OutputRules; do
        /usr/bin/xcrun clang++ "${flags[@]}" "Checks/$test.mm" -o "$out/$test"
        "$out/$test"
    done
    /usr/bin/python3 -I -B Checks/test_numbers.py -v
    if [[ "$mlx" != /* || ! -x "$python" ]]; then
        echo 'Worker tests require an MLX environment. See MLX/README.md.' >&2
        exit 1
    fi
    "$python" -I -B Checks/test_worker.py -v
else
    mv "$app" "$name"
    printf 'Готово. Откройте в Finder %s/%s\n' "$PWD" "$name"
fi
