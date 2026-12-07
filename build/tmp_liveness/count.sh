#!/bin/bash
BIN=./build/msvc-dev/bin/nirqoba.exe
for f in tests/integration/positive/gc_managed_graph/main.nrqba \
         tests/integration/positive/owned_array_gc_roots/main.nrqba \
         tests/integration/positive/gc_aggregate_return/main.nrqba \
         build/tmp_liveness/loop_alloc.nrqba \
         build/tmp_liveness/cross_alloc.nrqba; do
  out=$($BIN build "$f" --emit=mlir 2>&1)
  reg=$(echo "$out" | grep -c "call @nrq_gc_root_register_typed")
  arr=$(echo "$out" | grep -c "call @nrq_gc_root_register_array")
  store=$(echo "$out" | grep -c "call @nrq_gc_root_store")
  copy=$(echo "$out" | grep -c "call @nrq_gc_root_copy")
  frame=$(echo "$out" | grep -c "call @nrq_gc_root_frame_begin")
  printf "%-58s register=%-3s array=%-3s store=%-3s copy=%-3s frame=%s\n" "$(basename $(dirname $f))/$(basename $f)" "$reg" "$arr" "$store" "$copy" "$frame"
done
