FROM debian:bookworm-slim

ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8 \
    LC_ALL=C.UTF-8

# System packages
RUN apt-get update && apt-get install -y --no-install-recommends \
        git \
        gh \
        nano \
        curl \
        bubblewrap \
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
        jq \
        unzip \
        zip \
        file \
        less \
        procps \
        tree \
        ripgrep \
        fd-find \
        wl-clipboard \
    && rm -rf /var/lib/apt/lists/*

# Non-root user + workspace ownership
RUN useradd -m -s /bin/bash -u 1000 dev \
    && mkdir -p /home/dev/.platformio \
                /home/dev/.local/bin \
                /home/dev/.grok \
                /home/dev/.config/gh \
                /home/dev/.config/git \
                /workspaces \
                /workspace \
                /workspaces/MQTT-Module-PumpController \
    && chown -R dev:dev /home/dev /workspaces /workspace

USER dev
WORKDIR /workspaces

# Final PATH (Grok + pipx tools)
ENV PATH="/home/dev/.local/bin:/home/dev/.grok/bin:${PATH}"

# Install PlatformIO via pipx
RUN pipx install platformio \
    && pipx ensurepath

# Install Grok CLI into /home/dev/.grok (owned by dev)
RUN curl -fsSL https://x.ai/cli/install.sh | bash \
    && grok --version
