#!/bin/bash
# Dump the function/declaration attribute lines for every integration program.
out="$1"
mkdir -p "$out"
for d in tests/integration/positive/* tests/integration/mlir/*; do
  name=$(echo "$d" | sed 's#tests/integration/##; s#/#__#g')
  ./build/msvc-dev/bin/nirqoba.exe build "$d/main.nrqba" --emit=llvm -O0 2>/dev/null \
    | grep -E "^(define|declare|attributes)" > "$out/$name.txt"
done
ls "$out" | wc -l
