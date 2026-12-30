#!/bin/sh
# Prueba en la PC la parte de la grabación que no necesita Android. Necesita g++ y ffmpeg.
set -e
cd "$(dirname "$0")"
T=$(mktemp -d)
g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined grabar.cpp -o "$T/grabar"
F="ffmpeg -hide_banner -loglevel error -y"
$F -f lavfi -i testsrc2=s=360x640:r=30:d=3 -c:v libx264 -preset veryfast -bf 0 -b:v 800k -x264-params slices=1:sliced-threads=0:keyint=300 -bsf:v h264_mp4toannexb -f h264 "$T/a.h264"
"$T/grabar" "$T/a.h264" "$T/b.h264"
for X in a b; do $F -i "$T/$X.h264" -f framemd5 "$T/$X.md5"; done
cmp "$T/a.md5" "$T/b.md5" && echo "El video sale igual, cuadro por cuadro"
