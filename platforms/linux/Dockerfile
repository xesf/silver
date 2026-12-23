# The Linux (x86_64, Steam Deck) build environment: Debian 12's gcc, X11,
# XShm and ALSA headers, and Xvfb with xdotool and x11-apps for tests.
# Built and used by `make linux` (platforms/linux/build.sh). The image
# holds no game data: tests mount data/ read-only.
FROM --platform=linux/amd64 debian:bookworm
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
        gcc make libc6-dev libx11-dev libxext-dev libasound2-dev \
        xvfb xdotool x11-apps netpbm \
 && rm -rf /var/lib/apt/lists/*
