# Launch STM32CubeMX from the ax25-fw-dev image; the window appears via WSLg of Docker Desktop.
# The repository is mounted at /workspace, CubeMX firmware packages persist in the ax25-stm32cube-repo volume.
# Usage:  powershell -File tools\docker\cubemx.ps1 [path inside the container, e.g. /workspace/firmware/digmo_tnc.ioc]
param([string]$Ioc = "")
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$cmd = @("STM32CubeMX")
if ($Ioc) { $cmd += $Ioc }
docker run --rm `
    -v "${repo}:/workspace" `
    -v ax25-stm32cube-repo:/home/ubuntu/STM32Cube `
    -v /run/desktop/mnt/host/wslg/.X11-unix:/tmp/.X11-unix `
    -v /run/desktop/mnt/host/wslg:/mnt/wslg `
    -e DISPLAY=:0 -e WAYLAND_DISPLAY=wayland-0 -e XDG_RUNTIME_DIR=/mnt/wslg/runtime-dir `
    ax25-fw-dev @cmd
