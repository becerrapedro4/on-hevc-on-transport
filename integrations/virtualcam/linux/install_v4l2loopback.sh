#!/usr/bin/env bash
set -euo pipefail

# Install v4l2loopback and create a virtual camera device.
# Run as root (sudo).

if command -v apt-get >/dev/null 2>&1; then
    apt-get update
    apt-get install -y v4l2loopback-dkms v4l2loopback-utils
elif command -v dnf >/dev/null 2>&1; then
    dnf install -y v4l2loopback
elif command -v pacman >/dev/null 2>&1; then
    pacman -S --noconfirm v4l2loopback-dkms
else
    echo "Unsupported package manager; install v4l2loopback manually." >&2
    exit 1
fi

# Load module with one output device named "ON Virtual Camera".
modprobe -r v4l2loopback 2>/dev/null || true
modprobe v4l2loopback devices=1 video_nr=10 card_label="ON Virtual Camera" exclusive_caps=1

echo "Created /dev/video10 (ON Virtual Camera)."
echo "Run: on_virtualcam --v4l2-device /dev/video10 --port 5000"