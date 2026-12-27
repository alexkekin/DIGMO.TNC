#!/bin/sh
# Run STM32CubeMX headless with a command script inside the ax25-fw-dev image.
# Usage (Git Bash on Windows):  tools/docker/cubemx-cli.sh <script inside /workspace>
# Example script:  config load /workspace/firmware/digmo_tnc.ioc / project generate / exit
set -e
export MSYS_NO_PATHCONV=1
repo=$(cd "$(dirname "$0")/../.." && pwd -W 2>/dev/null || pwd)
docker run --rm \
    -v "$repo:/workspace" \
    -v ax25-stm32cube-repo:/home/ubuntu/STM32Cube \
    -v /run/desktop/mnt/host/wslg/.X11-unix:/tmp/.X11-unix \
    -v /run/desktop/mnt/host/wslg:/mnt/wslg \
    -e DISPLAY=:0 \
    ax25-fw-dev sh -c "timeout 900 STM32CubeMX -q '$1'"
