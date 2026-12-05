# Run any command inside the emulator's development container with this
# repository mounted at /workspace. The image is built or refreshed first.
# Requires Docker Desktop on the Windows host.
#
# Examples:
#   tools/dev.ps1 bash tools/dev-smoke.sh   # toolchain smoke test plus pytest
#   tools/dev.ps1 ruff check .              # lint outside a shell
#   tools/dev.ps1 bash                      # interactive shell

$ErrorActionPreference = "Stop"

$Image = "split-flap-emulator-dev"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path

docker build -f (Join-Path $Root "Dockerfile.dev") -t $Image $Root
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if ($args.Count -eq 0) { $args = @("bash") }

# --tty only when the output is a terminal; a redirected console (scripted or
# piped runs) fails the attach otherwise.
$runArgs = @('run', '--rm', '--interactive')
if (-not [Console]::IsOutputRedirected) { $runArgs += '--tty' }

docker @runArgs `
    --volume "${Root}:/workspace" `
    --workdir /workspace `
    --env GIT_CONFIG_COUNT=1 `
    --env GIT_CONFIG_KEY_0=safe.directory `
    --env GIT_CONFIG_VALUE_0=/workspace `
    $Image @args

exit $LASTEXITCODE
