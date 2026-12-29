#!/bin/zsh
# check_same.sh OLD_ichor_render NEW_ichor_render [PRESETS]   Renders every factory preset with two builds and compares the files bit by bit.
# Builds up to 1.1.2 do not know `sound = 2`: to compare with those, give a copy of the presets without that line.
old=$1 new=$2; presets=${3:-${0:A:h}/../Presets/Factory}; tmp=$(mktemp -d); differ=0; n=0
one() { "$1" --render "$3" "$2" --seq 36@0:0.6,48@0.3:0.5:0.5,55@0.7:0.5,60@0.9:0.4:1 --tail 1.2 --bpm 133 --wheel 0.4 > /dev/null }
for f in $presets/*/*.ichor; do
    one $old $tmp/a.wav $f; one $new $tmp/b.wav $f; n=$((n+1))
    cmp -s $tmp/a.wav $tmp/b.wav || { differ=$((differ+1)); echo "differs: ${f:t}" }
done
echo "$n presets, $differ differ"; [ $differ = 0 ]
