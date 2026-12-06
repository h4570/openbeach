# Smoke test of an unpacked Windows release (docs/build/releases.md): starts game\OpenBeach.exe hidden on a copy of its
# L0 game directory with the dummy audio driver, the way Demo.cmd does, waits until the main loop presents frames, then
# stops the host. The default game directory is checked too: without --game-dir the program must pick game\userdata.
#   ./tools/ci/windows_smoke.ps1 <unpacked release directory> [-Arch x64|arm64]
# -Arch states which architecture the archive must contain (default x64); the PE header of game\OpenBeach.exe is checked
# before it runs, so a mislabelled archive fails at once.
param(
    [Parameter(Mandatory)][string]$Release,
    [ValidateSet('x64', 'arm64')][string]$Arch = 'x64'
)
$ErrorActionPreference = 'Stop'
$game = Join-Path (Resolve-Path $Release) 'game'
$exe = Join-Path $game 'OpenBeach.exe'
$stream = [IO.File]::OpenRead($exe)
try {
    $reader = [IO.BinaryReader]::new($stream)
    $stream.Position = 0x3c
    $stream.Position = $reader.ReadInt32() + 4
    $machine = $reader.ReadUInt16()
} finally {
    $stream.Dispose()
}
$expected = if ($Arch -eq 'arm64') { 0xAA64 } else { 0x8664 } # IMAGE_FILE_MACHINE_ARM64 / AMD64
if ($machine -ne $expected) { throw "game\OpenBeach.exe has PE machine 0x$('{0:X4}' -f $machine), not $Arch" }
$work = Join-Path ([IO.Path]::GetTempPath()) "obl-smoke-$PID"
Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
# The game writes its ini, log and saves into the game directory: a copy keeps the unpacked release untouched.
Copy-Item -LiteralPath (Join-Path $game 'l0') -Destination $work -Recurse
$log = Join-Path $work 'openbeach.log'

function Stop-Host([string]$dir) {
    $full = [IO.Path]::GetFullPath($dir).TrimEnd('\')
    Get-CimInstance Win32_Process -Filter "Name = 'OpenBeach.exe'" | Where-Object {
        $_.ExecutablePath -eq $exe -and $_.CommandLine -match '--standalone-host\s+--game-dir "([^"]+)"' -and
        [IO.Path]::GetFullPath($Matches[1]).TrimEnd('\') -eq $full
    } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
}

$env:OBL_PACK = 'l0'
$env:SDL_AUDIO_DRIVER = 'dummy'
$launcher = Start-Process -FilePath $exe -ArgumentList '--hidden', '--game-dir', "`"$work`"" -PassThru -WindowStyle Hidden `
    -RedirectStandardOutput (Join-Path $work 'stdout.log') -RedirectStandardError (Join-Path $work 'stderr.log')
try {
    # The intro movie, then the first frame of the menu: the presenter's texture is made by the first presented frame.
    $ready = $false
    for ($i = 0; $i -lt 600 -and -not $ready; $i++) {
        Start-Sleep -Milliseconds 100
        if ($launcher.HasExited) { break }
        if (Test-Path -LiteralPath $log) {
            $text = Get-Content -LiteralPath $log -Raw -ErrorAction SilentlyContinue
            $ready = $text -match 'RendererConstruct' -and $text -match 'sdl presenter: texture'
        }
    }
    if (-not $ready) {
        Get-Content -LiteralPath (Join-Path $work 'stdout.log'), (Join-Path $work 'stderr.log'), $log -ErrorAction SilentlyContinue
        throw 'the game did not reach its main loop'
    }
    Start-Sleep -Seconds 3 # a few seconds of frames in the menu
    if ($launcher.HasExited) { throw "the game stopped in the menu (exit code $($launcher.ExitCode))" }
    Select-String -LiteralPath $log -Pattern 'sdl window|sdl presenter|init done' | ForEach-Object { $_.Line }
    if (Select-String -LiteralPath $log -Pattern 'OpenBeach icon was not set' -Quiet) { throw 'the window has no OpenBeach icon' }
} finally {
    Stop-Host $work
    if (-not $launcher.HasExited) { Stop-Process -InputObject $launcher -Force -ErrorAction SilentlyContinue }
    Remove-Item Env:OBL_PACK, Env:SDL_AUDIO_DRIVER -ErrorAction SilentlyContinue
}

# The catalog signer works: the public key of the RFC 8032 test seed (a throwaway key, never a real catalog's).
$signer = Join-Path $game 'obl_catalog_sign.exe'
if (-not (Test-Path -LiteralPath $signer)) { throw 'the release has no obl_catalog_sign.exe' }
if (-not (Test-Path -LiteralPath (Join-Path $game 'build_catalog.py'))) { throw 'the release has no build_catalog.py' }
$keyFile = Join-Path ([IO.Path]::GetTempPath()) "obl-smoke-$PID.key"
Set-Content -LiteralPath $keyFile -Value '9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60'
$pub = (& $signer pubkey --key-file $keyFile | Out-String).Trim()
Remove-Item -LiteralPath $keyFile -Force
if ($pub -ne 'd75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a') { throw "obl_catalog_sign gave an unexpected key: $pub" }

# Without --game-dir the program picks game\userdata\ (empty until an import) and says the pack is missing.
$usage = & $exe --help 2>&1 | Out-String
if ($usage -notmatch 'userdata') { throw "the usage does not name the userdata default: $usage" }
Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
Write-Host 'smoke test passed: window, frames in the menu, catalog signer'
exit 0 # --help leaves its own exit code 1 behind
