#!/bin/bash
# On the Mac: runs lab/run.sh of every commit that arrives on lab/$MACHINE and puts its output on lab/$MACHINE-out.
url="https://x-access-token:$TOKEN@github.com/$GITHUB_REPOSITORY"
export GIT_TERMINAL_PROMPT=0
git config --global user.name lab; git config --global user.email lab@localhost
root=$PWD; out=$root/out
git init -q --object-format=sha256 work
unset TOKEN  # nothing that we run needs it
began=$(date +%s); idle=$began; last=
while :; do
  now=$(date +%s)
  if [ $((now - idle)) -gt 2400 ] || [ $((now - began)) -gt 20000 ]; then echo "nothing to do any more"; exit 0; fi
  id=$(git ls-remote "$url" "refs/heads/lab/$MACHINE" 2>/dev/null | cut -f1)
  if [ -z "$id" ] || [ "$id" = "$last" ]; then sleep 2; continue; fi
  last=$id
  cd "$root/work"
  git fetch -q --depth 1 "$url" "$id" && git checkout -q -f FETCH_HEAD || { cd "$root"; continue; }
  rm -rf "$out"; mkdir "$out"
  limit=$(cat lab/limit 2>/dev/null || echo 600)
  start=$(date +%s)
  echo "== $id"
  # In a process group of its own, so that nothing of it is left behind.
  OUT=$out perl -e 'setpgrp(0,0); exec @ARGV' bash lab/run.sh > "$out/run.log" 2>&1 &
  job=$!
  while kill -0 $job 2>/dev/null; do
    if [ $(($(date +%s) - start)) -gt "$limit" ]; then echo "STOPPED after $limit s" >> "$out/run.log"; kill -9 -- -$job; break; fi
    sleep 0.3
  done
  wait $job; status=$?
  kill -9 -- -$job 2>/dev/null
  tail -5 "$out/run.log"
  cd "$out"
  rm -rf .git; git init -q --object-format=sha256 -b out
  git add -A
  git commit -q -m "$id exit $status after $(($(date +%s) - start)) s"
  git push -q -f "$url" "out:refs/heads/lab/$MACHINE-out"
  cd "$root"; idle=$(date +%s)
done
