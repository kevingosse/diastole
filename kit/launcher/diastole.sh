#!/bin/sh
# Starts the kit with the Node.js next to it. Links to this file work, too.
here=$(dirname "$(readlink -f "$0")")
exec "$here/node" "$here/src/cli.mjs" "$@"
