#!/bin/sh
# Compila y ejecuta los tests de host. Compilador: $CXX, o el primero que
# encuentre entre g++, clang++ y "python -m ziglang c++".
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT="$HERE/../.."
OUT="${TMPDIR:-/tmp}/ld2450_host_tests"
if [ -z "$CXX" ]; then
  for c in g++ clang++; do command -v $c >/dev/null 2>&1 && CXX=$c && break; done
fi
[ -z "$CXX" ] && CXX="python -m ziglang c++"
SRCS="$HERE/test_main.cpp $ROOT/src/radar/Ld2450Protocol.cpp $ROOT/src/radar/RadarTracker.cpp $ROOT/src/radar/Motion.cpp \
      $ROOT/src/storage/SettingsData.cpp $ROOT/src/display/RadarGeometry.cpp $ROOT/src/display/TouchCalib.cpp"
# shellcheck disable=SC2086
$CXX -std=c++17 -O1 -Wall -Wextra -Werror -D_USE_MATH_DEFINES -fsanitize=undefined \
     -fno-sanitize-recover=all -o "$OUT" $SRCS -lm
"$OUT"
