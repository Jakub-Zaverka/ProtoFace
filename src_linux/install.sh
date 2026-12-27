#!/bin/sh
# Run on Raspberry Pi OS Lite after reviewing README.md and wiring.md.
set -eu
[ "$(id -u)" = 0 ] || { echo 'Run with sudo sh src_linux/install.sh' >&2; exit 1; }
[ -f /etc/debian_version ] && [ -d /run/systemd/system ] || { echo 'Raspberry Pi OS / Debian with systemd required' >&2; exit 1; }
case "${1:-}" in ''|--headless) ;; *) echo 'Usage: sudo sh src_linux/install.sh [--headless]' >&2; exit 1 ;; esac
[ "$#" -le 1 ] || { echo 'Too many arguments' >&2; exit 1; }
[ ! -L /opt/protoface/current ] || { echo 'Use deploy_pi.ps1 for this managed installation' >&2; exit 1; }
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
apt-get update
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build pkg-config git ca-certificates libgpiod-dev libmicrohttpd-dev python3 python3-gi gir1.2-nm-1.0 \
    iproute2 network-manager wpasupplicant dnsmasq-base nftables hostname avahi-daemon tzdata
cmake -S "$base" -B "$base/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$base/build" -j1
ctest --test-dir "$base/build" --output-on-failure
cmake --install "$base/build"
install -d -m 700 /etc/protoface /var/lib/protoface
if [ ! -e /etc/protoface/settings.toml ]; then
    install -m 600 "$base/settings.example.toml" /etc/protoface/settings.toml
fi
install -m 644 "$base/packaging/protoface.service" /etc/systemd/system/protoface.service
if [ ! -e /etc/default/protoface ]; then
    install -m 600 "$base/packaging/protoface.default" /etc/default/protoface
    if [ "${1:-}" = --headless ]; then
        printf '%s\n' 'PROTOFACE_ARGS="--headless"' > /etc/default/protoface
    fi
elif [ "${1:-}" = --headless ]; then
    echo 'Existing /etc/default/protoface preserved; set --headless there yourself.'
fi
systemctl daemon-reload
systemctl enable protoface.service
echo 'Installed, not started. See README.md; existing NetworkManager connections were preserved.'
