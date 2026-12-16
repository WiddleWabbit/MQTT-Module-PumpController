FROM debian:bookworm-slim

ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8 \
    LC_ALL=C.UTF-8

# System packages needed for PlatformIO, Git, and general development
RUN apt-get update && apt-get install -y --no-install-recommends \
        git \
        curl \
        ca-certificates \
        python3 \
        python3-pip \
        python3-venv \
        build-essential \
        pkg-config \
        libffi-dev \
        libusb-1.0-0-dev \
        udev \
    && rm -rf /var/lib/apt/lists/*

# Non-root user (UID 1000 matches most hosts)
RUN useradd -m -s /bin/bash -u 1000 dev \
    && mkdir -p /home/dev/.platformio /home/dev/.grok \
    && chown -R dev:dev /home/dev

USER dev
WORKDIR /workspace

# PlatformIO Core
RUN python3 -m pip install --user --no-cache-dir platformio

# Grok Build CLI
RUN curl -fsSL https://x.ai/cli/install.sh | bash

# Ensure both tools are on PATH
ENV PATH="/home/dev/.local/bin:/home/dev/.grok/bin:${PATH}"

# Persist caches and credentials across rebuilds
VOLUME ["/home/dev"]