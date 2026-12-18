#!/bin/bash
# Build a local Finder app, run the Output CLI or run an explicit check.
set -euo pipefail
umask 077
ulimit -c 0
unset CDPATH
cd "$(dirname "$0")"
mode=${1:-build-output}
if (( $# > 1 )); then exit 2; fi
case "$mode" in
  build-output|output|test-output|test-windows|previews) ;;
  *) echo 'See bash voice help' >&2; exit 2 ;;
esac

if [[ $(uname -s) != Darwin ]]; then
  echo 'Output requires macOS 14.4 or later.' >&2
  exit 1
fi
IFS=. read -r major minor _ < <(/usr/bin/sw_vers -productVersion)
if (( major < 14 || (major == 14 && minor < 4) )); then
  echo 'Output requires macOS 14.4 or later.' >&2
  exit 1
fi

if [[ $mode == previews ]]; then
  root=${SKYDIVE_QWEN_HOME:-"$HOME/Library/Application Support/Skydive Voice/Qwen"}
  if [[ $root != /* || ! -x "$root/.venv/bin/python" || ! -d "$root/model" ]]; then
    echo 'Provide an absolute Qwen directory with .venv and model. See Output/README.md.' >&2
    exit 1
  fi
  /usr/bin/sandbox-exec -f "$PWD/Resources/offline.sb" "$root/.venv/bin/python" \
    -I -B -u "$PWD/Resources/worker.py" "$root" --previews
  echo 'Created four local examples in Previews.'
  exit 0
fi

if ! /usr/bin/xcode-select -p >/dev/null 2>&1 || ! /usr/bin/xcrun --find clang++ >/dev/null 2>&1; then
  echo 'Configure Apple Command Line Tools or Xcode first.' >&2
  exit 1
fi

build=$(mktemp -d ./.build.XXXXXXXX)
trap 'rm -rf -- "$build"' EXIT
compile() {
  /usr/bin/xcrun clang++ -O2 -std=c++17 -fobjc-arc -mmacosx-version-min=14.4 \
    -Wall -Wextra -Werror -framework AppKit -framework AVFoundation -framework Vision \
    -framework CoreGraphics -framework ScreenCaptureKit "$1" -o "$2"
}

case "$mode" in
  test-output)
    compile Checks/OutputRules.mm "$build/rules"
    "$build/rules"
    if command -v python3 >/dev/null; then
      python3 -I -B Checks/test_worker.py
    else
      echo 'Python 3 unavailable. Skipped worker tests.' >&2
    fi
    exit 0 ;;
  test-windows)
    for check in Controls SimilarWindows SmallText; do
      compile "Checks/$check.mm" "$build/$check"
      "$build/$check"
    done
    exit 0 ;;
esac

app='Skydive Voice Output.app'
if [[ $mode == build-output && ( -e "$app" || -L "$app" ) ]]; then
  echo 'Move the previous Output app out of this folder before rebuilding.' >&2
  exit 1
fi
contents="$build/$app/Contents"
mkdir -p "$contents/MacOS" "$contents/Resources"
/usr/bin/plutil -lint Info.plist
cp Info.plist "$contents/"
cp Resources/worker.py Resources/offline.sb "$contents/Resources/"
cp ../LICENSE ../THIRD_PARTY.md "$contents/Resources/"
compile Source/Reader.mm "$contents/MacOS/SkydiveVoice"
/usr/bin/codesign --sign - --timestamp=none "$build/$app"
/usr/bin/codesign --verify --strict "$build/$app"
if [[ $mode == output ]]; then
  "$contents/MacOS/SkydiveVoice" --cli
else
  mv -n "$build/$app" .
  [[ ! -e "$build/$app" ]] || exit 1
  echo "Open $PWD/$app in Finder."
fi
