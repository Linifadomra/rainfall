#!/bin/sh
out="$1"
dir="$2"
files=$(cd "$dir" && find . -name '*.c' | sed 's|^\./||' | sort)
sym() { echo "$1" | sed 's|\.c$||; s|/|_|g'; }
{
    echo '#include <gxt/gxt.h>'
    for f in $files; do echo "extern const GxtTest gxt_test_$(sym "$f");"; done
    echo 'const GxtTest* const gxt_all[] = {'
    for f in $files; do echo "    &gxt_test_$(sym "$f"),"; done
    echo '};'
    echo 'const int gxt_all_count = sizeof(gxt_all) / sizeof(gxt_all[0]);'
} > "$out"
