# One Ubuntu image supplies KeebCode's build and the agent's runtime tools.
FROM ubuntu:26.04@sha256:a8417def3fc37c2d8cf513fe69ef871d415a45a27847779fae461c5047710edd AS base
ARG DEBIAN_FRONTEND=noninteractive
ENV LANG=C.UTF-8
RUN apt-get update && apt-get install -y --no-install-recommends \
    bash build-essential binutils ca-certificates cmake coreutils curl diffutils file \
    findutils gawk gdb git grep jq libcurl4-openssl-dev linux-libc-dev \
    meson g++-mingw-w64-x86-64-posix ninja-build openssl pkg-config python3 python3-pytest \
    python-is-python3 ripgrep sed strace tar unzip xz-utils zip zlib1g-dev \
 && rm -rf /var/lib/apt/lists/*

# Preserve the existing Rizin and rz-ghidra tools with verified source releases.
FROM base AS analysis
WORKDIR /opt/analysis
RUN curl -fsSL --retry 3 -o rizin.tar.xz https://github.com/rizinorg/rizin/releases/download/v0.9.1/rizin-src-v0.9.1.tar.xz \
 && echo '7ac1cd7daca7afdda742e15478b1f747fc1f813e496fee71839d1e109e543dca  rizin.tar.xz' | sha256sum -c - \
 && mkdir rizin && tar -xf rizin.tar.xz -C rizin --strip-components=1 \
 && curl -fsSL --retry 3 -o ghidra.tar.gz https://github.com/rizinorg/rz-ghidra/releases/download/v0.9.0/rz-ghidra-src-v0.9.0.tar.gz \
 && echo '6e1027bb4901d866280881592b03f070f61aead77e9fd9a9661be3082fdf80f3  ghidra.tar.gz' | sha256sum -c - \
 && mkdir ghidra && tar -xf ghidra.tar.gz -C ghidra --strip-components=1
RUN --network=none meson setup rizin-build rizin --prefix=/usr/local --libdir=lib --wrap-mode=nodownload \
    --buildtype=minsize -Dstrip=true -Denable_tests=false -Denable_rz_test=false \
 && meson compile -C rizin-build -j 4 \
 && meson install -C rizin-build \
 && cmake -S ghidra -B ghidra-build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_INSTALL_PREFIX=/usr/local \
 && cmake --build ghidra-build --parallel 4 \
 && cmake --install ghidra-build --strip

FROM analysis AS build
WORKDIR /source
COPY CMakeLists.txt ./
COPY src/ src/
COPY tests/ tests/
COPY scripts/build-linux.sh scripts/build-linux.sh
RUN --network=none --mount=type=cache,id=keebcode-ubuntu-build,target=/build,sharing=locked \
    bash scripts/build-linux.sh /build \
 && /source/bin/keebcode --version

# Package the pinned Zword CLI and MCP server without a Rust toolchain.
FROM base AS zword
ARG TARGETARCH
WORKDIR /opt/zword-download
RUN set -eu; \
    case "$TARGETARCH" in \
      amd64) target=x86_64; digest=fc0be176b38b44ad92f2dbb2c28f6dd021b75d61ebed87bec10da95458811e1c ;; \
      arm64) target=aarch64; digest=73d9cfb1f8e43dd7cb5b670102c50aa26209a4f20406b695c98caf1044e86610 ;; \
      *) echo "Unsupported Zword architecture: $TARGETARCH" >&2; exit 1 ;; \
    esac; \
    package="zword-v0.2.4-${target}-unknown-linux-gnu"; \
    curl -fsSL --retry 3 -o zword.tar.gz "https://github.com/sai2fast/zword/releases/download/v0.2.4/${package}.tar.gz"; \
    printf '%s  %s\n' "$digest" zword.tar.gz | sha256sum -c -; \
    mkdir -p /opt/zword; \
    tar -xzf zword.tar.gz -C /opt/zword --strip-components=1 \
      "$package/zword" "$package/zword-mcp" "$package/LICENSE" "$package/THIRD-PARTY-NOTICES.txt"

FROM base AS runtime
RUN apt-get update && apt-get install -y --no-install-recommends python3-pwntools \
 && rm -rf /var/lib/apt/lists/*
COPY --from=analysis /usr/local/ /usr/local/
COPY --from=build /source/bin/keebcode /opt/keebcode/bin/keebcode
COPY --from=zword /opt/zword/ /opt/zword/
ENV HOME=/root TERM=xterm-256color PYTHONDONTWRITEBYTECODE=1 PATH=/opt/zword:${PATH}
RUN --network=none ldconfig \
 && mkdir -p /root/.keebcode/config /projects/runtime \
 && printf '%s\n' 'set disable-randomization off' > /root/.gdbinit
WORKDIR /projects/runtime
RUN --network=none --mount=type=bind,source=tests,target=/checks \
    --mount=type=tmpfs,target=/root/.keebcode \
    --mount=type=tmpfs,target=/projects/runtime \
    python3 /checks/runtime.py /opt/keebcode/bin/keebcode \
 && python3 /checks/mcp_runtime.py /opt/keebcode/bin/keebcode
WORKDIR /
ENTRYPOINT ["/opt/keebcode/bin/keebcode"]
