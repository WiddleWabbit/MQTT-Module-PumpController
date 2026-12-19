FROM debian:bookworm-slim

ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8 \
    LC_ALL=C.UTF-8

# System packages
RUN apt-get update && apt-get install -y --no-install-recommends \
        git \
        gh \
        curl \
        ca-certificates \
        python3 \
        python3-pip \
        python3-venv \
        python3-full \
        pipx \
        build-essential \
        pkg-config \
        libffi-dev \
        libusb-1.0-0-dev \
        udev \
    && rm -rf /var/lib/apt/lists/*

# Non-root user
RUN useradd -m -s /bin/bash -u 1000 dev \
    && mkdir -p /home/dev/.platformio /home/dev/.local/bin \
    && chown -R dev:dev /home/dev

# Entrypoint that fixes volume ownership then switches to dev
RUN printf '%s\n' \
    '#!/bin/bash' \
    'set -e' \
    'mkdir -p /home/dev/.config/gh /home/dev/.config/git /home/dev/.grok' \
    'chown -R dev:dev /home/dev/.config/gh /home/dev/.config/git /home/dev/.grok 2>/dev/null || true' \
    'exec su - dev -c "$*"' \

USER dev
WORKDIR /workspace

# Ensure pipx binaries are on PATH
ENV PATH="/home/dev/.local/bin:${PATH}"

# Install PlatformIO via pipx (isolated venv, no system conflicts)
RUN pipx install platformio \
    && pipx ensurepath

# Grok Build CLI
RUN curl -fsSL https://x.ai/cli/install.sh | bash

# Final PATH (Grok + pipx tools)
ENV PATH="/home/dev/.local/bin:/home/dev/.grok/bin:${PATH}"

VOLUME ["/home/dev"]