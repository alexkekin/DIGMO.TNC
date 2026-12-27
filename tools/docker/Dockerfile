# syntax=docker/dockerfile:1
# Build environment for the AX.25 modem firmware: STM32CubeCLT (arm-none-eabi GCC, CMake, Ninja),
# STM32CubeMX (GUI via WSLg) and host GCC for PC unit tests. Flashing/debugging is done elsewhere.
#
# ST installers are not committed; put them into tools/docker/vendor/ (see vendor/README.md).
# Build from tools/docker:  docker build -t ax25-fw-dev .
FROM ubuntu:24.04

ARG CUBECLT_ZIP=stm32cubeclt_1.23.0-Lin-Deb-x86_64.sh.zip
ARG CUBEMX_ZIP=SetupSTM32CubeMX-6.19.0-Lin-x86_64.zip

ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8

# Host toolchain for PC tests + runtime libraries for the CubeMX JavaFX GUI
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential gdb git ca-certificates unzip xz-utils file less \
        python3 \
        libgtk-3-0t64 libxtst6 libxrender1 libxi6 libxrandr2 libxxf86vm1 \
        libgl1 libglib2.0-0t64 libasound2t64 fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/*

# STM32CubeCLT: unpack the makeself bundle and install its .deb packages. ST-LINK server and
# udev rules are hard dependencies of the toolset package; unused here (no USB access).
# LICENSE_ALREADY_ACCEPTED=1 accepts the ST license (SLA0048) non-interactively.
RUN --mount=type=bind,source=vendor,target=/vendor \
    mkdir /tmp/clt && cd /tmp/clt \
    && unzip -q "/vendor/${CUBECLT_ZIP}" \
    && sh ./stm32cubeclt_*.sh --noexec --quiet --target /tmp/clt/x \
    && apt-get update \
    && LICENSE_ALREADY_ACCEPTED=1 apt-get install -y --no-install-recommends \
        /tmp/clt/x/st-stlink-server-*.deb /tmp/clt/x/st-stlink-udev-rules-*.deb /tmp/clt/x/stm32cubeclt-*.deb \
    && rm -rf /tmp/clt /var/lib/apt/lists/* \
    && ln -s /opt/st/stm32cubeclt_* /opt/st/stm32cubeclt

# STM32CubeMX: unattended IzPack install into /opt/st/STM32CubeMX
COPY cubemx-auto-install.xml /tmp/cubemx-auto-install.xml
RUN --mount=type=bind,source=vendor,target=/vendor \
    mkdir /tmp/mx && cd /tmp/mx \
    && unzip -q "/vendor/${CUBEMX_ZIP}" \
    && chmod +x SetupSTM32CubeMX-* \
    && ./SetupSTM32CubeMX-* /tmp/cubemx-auto-install.xml \
    && rm -rf /tmp/mx /tmp/cubemx-auto-install.xml \
    && printf '#!/bin/sh\n# CubeMX launcher looks for its jar relative to the current directory\ncd /opt/st/STM32CubeMX && exec ./STM32CubeMX "$@"\n' \
        > /usr/local/bin/STM32CubeMX \
    && chmod +x /usr/local/bin/STM32CubeMX

# Language server for VS Code (clangd extension)
RUN apt-get update && apt-get install -y --no-install-recommends clangd \
    && rm -rf /var/lib/apt/lists/*

# Windows cross-compiler for the digmo console utility (x86_64-w64-mingw32-gcc)
RUN apt-get update && apt-get install -y --no-install-recommends gcc-mingw-w64-x86-64 \
    && rm -rf /var/lib/apt/lists/*

ENV CUBECLT=/opt/st/stm32cubeclt \
    PATH=/opt/st/stm32cubeclt/GNU-tools-for-STM32/bin:/opt/st/stm32cubeclt/CMake/bin:/opt/st/stm32cubeclt/Ninja/bin:${PATH}

# Non-root user (uid 1000 'ubuntu' comes with the base image); CubeMX keeps its
# firmware packages in ~/STM32Cube/Repository, mount a volume there to keep them.
# Pre-create it so a fresh named volume inherits the ubuntu ownership.
RUN install -d -o ubuntu -g ubuntu /home/ubuntu/STM32Cube /workspace
USER ubuntu
WORKDIR /workspace
