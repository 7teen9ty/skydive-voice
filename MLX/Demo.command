#!/bin/bash
set -eu
umask 077
ulimit -c 0
unset CDPATH
cd "$(dirname "$0")"
if [[ ! -x "./Skydive Voice MLX.app/Contents/MacOS/SkydiveVoice" ]]; then
    echo 'Сначала запустите MLX/Build.command.' >&2
    exit 1
fi
exec "./Skydive Voice MLX.app/Contents/MacOS/SkydiveVoice" --demo-mlx
