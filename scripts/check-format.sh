#!/usr/bin/env bash
# Lightweight style checks that need no external formatter:
#   - no tabs in source files
#   - no trailing whitespace
#   - files end with a newline
#   - no CRLF line endings
# Usage: scripts/check-format.sh [path ...]   (default: tracked source dirs)
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

if [ "$#" -gt 0 ]; then
    files=$(find "$@" -type f \( -name '*.c' -o -name '*.h' -o -name '*.S' \
        -o -name '*.py' -o -name '*.md' -o -name '*.sh' -o -name 'Makefile' \
        -o -name '*.ld' -o -name '*.yml' \) 2>/dev/null || true)
else
    files=$(find src include tests tools benchmarks simulator scripts docs \
        .github Makefile README.md CONTRIBUTING.md SECURITY.md 2>/dev/null \
        -type f \( -name '*.c' -o -name '*.h' -o -name '*.S' -o -name '*.py' \
        -o -name '*.md' -o -name '*.sh' -o -name 'Makefile' -o -name '*.ld' \
        -o -name '*.yml' \) || true)
fi

fail=0
for f in $files; do
    [ -f "$f" ] || continue
    case "$f" in
        Makefile|*/Makefile) ;; # make requires tabs
        *)
            if grep -qP '\t' "$f" 2>/dev/null; then
                echo "TAB: $f"
                fail=1
            fi
            ;;
    esac
    if grep -qP '[ \t]+$' "$f" 2>/dev/null; then
        echo "TRAILING WHITESPACE: $f"
        fail=1
    fi
    if [ -s "$f" ] && [ -n "$(tail -c 1 "$f")" ]; then
        echo "NO FINAL NEWLINE: $f"
        fail=1
    fi
    if grep -q $'\r' "$f" 2>/dev/null; then
        echo "CRLF: $f"
        fail=1
    fi
done

if [ "$fail" -ne 0 ]; then
    echo "format check FAILED"
    exit 1
fi
echo "format check passed"
