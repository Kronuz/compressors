#!/bin/sh
# One interleaved A/B round of compressors_bench_codecs: runs the OLD and NEW builds on the same
# corpus, in the order ORDER gives (old-first or new-first), each output line tagged with its side.
#   test/bench_codecs_ab.sh OLD_BIN NEW_BIN CORPUS MIB ORDER
# test/bench_codecs_summary.py turns the logs of several rounds into medians and spreads per row.
set -eu
old=$1 new=$2 corpus=$3 mib=$4 order=$5
run() { "$2" "$corpus" "$mib" | sed "s/^/$1	/"; }
case $order in
  old-first) run old "$old"; run new "$new" ;;
  new-first) run new "$new"; run old "$old" ;;
  *) echo "ORDER is old-first or new-first" >&2; exit 2 ;;
esac
