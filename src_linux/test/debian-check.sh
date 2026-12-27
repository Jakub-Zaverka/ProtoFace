#!/bin/bash
# Isolated glibc/systemd-unit checks on a Windows WSL host. No host Wi-Fi/GPIO.
# Full package setup needs Linux/WSL2: WSL1 lacks modern sysusers OFD locks.
# --quick reuses an existing toolchain without configuring packages.
set -euo pipefail
repo=$(cd "$(dirname "$0")/../.." && pwd)
root=${1:-}
if [ -n "$root" ]; then
    root=$(readlink -e "$root")
    case "$root" in /tmp/protoface-debian.*) ;; *) echo 'Invalid isolated root' >&2; exit 1 ;; esac
else
    root=$(mktemp -d /tmp/protoface-debian.XXXXXXXX)
fi
echo "Isolated Debian root: $root"
if [ ! -f "$root/etc/debian_version" ]; then
    python3 "$repo/src_linux/test/fetch_debian.py" "$root/rootfs.tar.gz"
    tar -xzf "$root/rootfs.tar.gz" -C "$root"
fi
cp /etc/resolv.conf "$root/etc/resolv.conf"
mkdir -p "$root/work" "$root/dev" "$root/proc"
mount --bind "$repo" "$root/work"
mount --bind /dev "$root/dev"
mount -t proc proc "$root/proc"
trap 'umount "$root/proc"; umount "$root/dev"; umount "$root/work"' EXIT
# Never let package postinst scripts start daemons in a host-side chroot.
printf '#!/bin/sh\nexit 101\n' > "$root/usr/sbin/policy-rc.d"
chmod 755 "$root/usr/sbin/policy-rc.d"
if [ "${2:-}" = --network-only ]; then
    chroot "$root" /usr/bin/python3 /work/src_linux/test/network_test.py
    chroot "$root" /bin/sh -n /work/src_linux/install.sh
    exit
fi
if [ "${2:-}" != --quick ]; then
    chroot "$root" /usr/bin/dpkg --configure -a
    chroot "$root" /bin/sh -ec '
      apt-get update
      DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends build-essential cmake ninja-build pkg-config libgpiod-dev libmicrohttpd-dev git ca-certificates python3 systemd network-manager wpasupplicant dnsmasq-base nftables hostname python3-gi gir1.2-nm-1.0 dbus
    '
fi
if [ "${2:-}" = --setup ]; then exit; fi
chroot "$root" /bin/sh -ec '
  cd /work
  deps=""
  if [ -d src_linux/build-fresh/_deps/matrix-src ]; then
    deps="-DFETCHCONTENT_BASE_DIR=/work/src_linux/build-fresh/_deps -DFETCHCONTENT_FULLY_DISCONNECTED=ON"
  fi
  cmake -S src_linux -B src_linux/build-debian -G Ninja -DCMAKE_BUILD_TYPE=Release -DPROTO_MATRIX=ON $deps
  cmake --build src_linux/build-debian -j2
  ctest --test-dir src_linux/build-debian --output-on-failure
  python3 src_linux/test/integration.py src_linux/build-debian/protoface
  sh -n src_linux/install.sh
  ln -sf /work/src_linux/build-debian/protoface /usr/bin/protoface
  mkdir -p /tmp/protoface-unit-check
  install -m 644 src_linux/packaging/protoface.service /tmp/protoface-unit-check/protoface.service
  systemd-analyze verify /tmp/protoface-unit-check/protoface.service
'
