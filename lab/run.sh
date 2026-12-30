#!/bin/bash
# Builds everything on Windows, then runs the tests of the runtime. ARGS come from lab/args.
cd "$(dirname "$0")/.."
began=$(date +%s)
cmd //c build.cmd > $OUT/build.txt 2>&1 || { echo "BUILD FAILED"; grep -nE "error|FAILED|not found" -A4 $OUT/build.txt | head -80; tail -40 $OUT/build.txt; exit 1; }
echo "built in $(($(date +%s) - began)) s"
args=$(cat lab/args 2>/dev/null)
node tests/runtime/run.mjs $args 2>&1 | tee $OUT/runtime.txt | tail -230
