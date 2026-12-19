#!/bin/sh
# Prueba la transmisión en la PC, con ffmpeg como servidor. Necesita g++, ffmpeg y ffprobe.
set -e
cd "$(dirname "$0")"
T=$(mktemp -d)
g++ -std=c++17 -Wall -Wextra -pthread publicar.cpp -o "$T/publicar"
"$T/publicar"
F="ffmpeg -hide_banner -loglevel error -y"
$F -f lavfi -i testsrc2=s=360x640:r=30:d=5 -c:v libx264 -preset veryfast -bf 0 -g 60 -b:v 800k -x264-params slices=1:sliced-threads=0 -bsf:v h264_mp4toannexb -f h264 "$T/v.h264"
$F -f lavfi -i sine=440:r=44100:d=5 -ac 2 -c:a aac -b:a 128k -f adts "$T/a.aac"
# La segunda vez, con el reloj pasado de 4,6 horas (cambia la forma de mandar el tiempo)
for DESDE in 0 16777000; do
    $F -listen 1 -i rtmp://127.0.0.1:19350/live/clave?x=1 -c copy -copyts "$T/r.flv" &
    sleep 1
    "$T/publicar" rtmp://127.0.0.1:19350/live "clave?x=1" "$T/v.h264" "$T/a.aac" $DESDE
    wait $!
    ffprobe -v error -count_packets -show_entries stream=codec_name,width,height,profile,sample_rate,nb_read_packets -of csv=p=0 "$T/r.flv"
    ffmpeg -hide_banner -v error -i "$T/r.flv" -f null - && echo "Se recibió y se decodifica sin errores"
done
