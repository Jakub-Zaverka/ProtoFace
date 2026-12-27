FROM debian:trixie-slim
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends build-essential cmake ninja-build pkg-config libgpiod-dev libmicrohttpd-dev git ca-certificates python3 python3-gi gir1.2-nm-1.0 systemd network-manager wpasupplicant dnsmasq-base nftables hostname && rm -rf /var/lib/apt/lists/*
WORKDIR /work
# Source is mounted by the documented docker command; dependency cache remains
# in the build directory. This container never accesses GPIO or changes Wi-Fi.
CMD ["sh", "-c", "cmake -S src_linux -B src_linux/build-debian -G Ninja -DCMAKE_BUILD_TYPE=Release -DPROTO_MATRIX=ON && cmake --build src_linux/build-debian -j2 && ctest --test-dir src_linux/build-debian --output-on-failure && python3 src_linux/test/integration.py src_linux/build-debian/protoface"]
