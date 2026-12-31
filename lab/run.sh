#!/bin/bash
# Builds, then runs the tests of the runtime. lab/args: arguments for them, or "npm" for the kit's own tests.
cd "$(dirname "$0")/.."
./build.sh > $OUT/build.txt 2>&1 || { echo "BUILD FAILED"; grep -nE "error:|Undefined symbols|ld: |Error " -A6 $OUT/build.txt | head -80; exit 1; }
[ -f build/screen ] || { clang++ -std=c++20 -fobjc-arc lab/screen.mm -o build/screen -framework Cocoa; build/screen 1920 1080; }
PATH=$(ls -d ~/hostedtoolcache/node/*/*/bin 2>/dev/null | tail -1):$PATH
args=$(cat lab/args 2>/dev/null); since=$(node -p "Date.now()")
if [ "$args" = npm ]; then
  (cd kit && node --test --test-reporter=spec "test/*.test.mjs" > $OUT/kit.txt 2>&1)
  grep -E "^ℹ (pass|fail)|^✖" $OUT/kit.txt; grep -A200 "failing tests" $OUT/kit.txt | head -200
else
  node tests/runtime/run.mjs $args > $OUT/runtime.txt 2>&1
  if [ -n "$args" ]; then cat $OUT/runtime.txt | head -${SHOW:-200}; else grep -aE "FAIL|tests," $OUT/runtime.txt | head -150; fi
fi
node lab/ips.mjs $since
