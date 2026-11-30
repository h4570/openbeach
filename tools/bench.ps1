# See docs/testing/performance.md for examples and script commands.
& python (Join-Path $PSScriptRoot 'bench.py') @args
exit $LASTEXITCODE
