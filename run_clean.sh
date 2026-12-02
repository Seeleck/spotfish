#!/bin/bash
# Rebuild-and-run helper: stops any running instance, then starts the freshly
# built binary from build/ with whatever arguments are given.
cd "$(dirname "$0")" || exit 1
pkill -f spotfish 2>/dev/null
pkill -f cutefish-spotlight 2>/dev/null
sleep 0.5
exec ./build/spotfish "$@"
