#!/bin/bash
# symbols.sh BINARY EXPORTS...   fails if a plugin shows anything but the listed entry points, in any of its architectures. macOS merges weak symbols of the same
# name between a host and all its plugins; two copies of JUCE then work with each other's objects and crash (29 December 2026, Styx and Vessel).
binary="$1"; shift; want="$(printf '%s\n' "$@" | sort)"; bad=0
for arch in $(lipo -archs "$binary"); do
    have="$(nm -gU -arch "$arch" "$binary" | awk 'NF { print $NF }' | sort)"; n=$(printf '%s\n' "$have" | grep -c .)
    if [ "$have" = "$want" ]; then echo "$arch: $n exported, as listed"; else bad=1; echo "$arch: $n exported, not what is listed. For example:"; diff <(echo "$want") <(echo "$have") | grep '^[<>]' | head -5; fi
done
exit $bad
