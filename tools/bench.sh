#!/usr/bin/env bash
# See docs/testing/performance.md for examples and script commands.
exec python3 "$(dirname "${BASH_SOURCE[0]}")/bench.py" "$@"
