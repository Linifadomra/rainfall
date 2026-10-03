FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN dpkg --add-architecture i386 \
    && apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    clang \
    lld \
    clang-19 \
    lld-19 \
    llvm-19 \
    make \
    cmake \
    ninja-build \
    pkg-config \
    gcc-multilib \
    g++-multilib \
    libgl-dev \
    libglu1-mesa-dev \
    libgles-dev \
    libegl1-mesa-dev \
    libx11-dev \
    libxext-dev \
    libxrandr-dev \
    libxcursor-dev \
    libxi-dev \
    libxss-dev \
    libxtst-dev \
    libxfixes-dev \
    libxinerama-dev \
    libxxf86vm-dev \
    libwayland-dev \
    libxkbcommon-dev \
    libxkbcommon-x11-dev \
    wayland-protocols \
    libdecor-0-dev \
    libasound2-dev \
    libpulse-dev \
    libpipewire-0.3-dev \
    libdbus-1-dev \
    libudev-dev \
    libdrm-dev \
    libgbm-dev \
    libibus-1.0-dev \
    mesa-vulkan-drivers \
    xvfb \
    git \
    curl \
    xz-utils \
    unzip \
    zip \
    file \
    patch \
    python3 \
    ccache \
    ca-certificates \
    libgl-dev:i386 \
    libglu1-mesa-dev:i386 \
    libgles-dev:i386 \
    libegl1-mesa-dev:i386 \
    libx11-dev:i386 \
    libxext-dev:i386 \
    libxrandr-dev:i386 \
    libxcursor-dev:i386 \
    libxi-dev:i386 \
    libxss-dev:i386 \
    libxtst-dev:i386 \
    libxfixes-dev:i386 \
    libxinerama-dev:i386 \
    libxxf86vm-dev:i386 \
    libwayland-dev:i386 \
    libxkbcommon-dev:i386 \
    libxkbcommon-x11-dev:i386 \
    libdecor-0-dev:i386 \
    libasound2-dev:i386 \
    libpulse-dev:i386 \
    libpipewire-0.3-dev:i386 \
    libdbus-1-dev:i386 \
    libudev-dev:i386 \
    libdrm-dev:i386 \
    libgbm-dev:i386 \
    libibus-1.0-dev:i386

RUN ARCH=$(uname -m) \
    && case "$ARCH" in \
        x86_64)  PKG=llvm-mingw-20260407-ucrt-ubuntu-22.04-x86_64 ;; \
        aarch64) PKG=llvm-mingw-20260407-ucrt-ubuntu-22.04-aarch64 ;; \
        *) echo "Unsupported host arch: $ARCH" >&2 && exit 1 ;; \
    esac \
    && curl -L -o /tmp/llvm-mingw.tar.xz \
        "https://github.com/mstorsjo/llvm-mingw/releases/download/20260407/${PKG}.tar.xz" \
    && tar xJf /tmp/llvm-mingw.tar.xz -C /opt \
    && ln -s "/opt/${PKG}" /opt/llvm-mingw
ENV PATH="/opt/llvm-mingw/bin:${PATH}"

COPY docker/toolchains /opt/toolchains

ARG SDL3_TAG=release-3.4.12
RUN git clone --depth 1 --branch "${SDL3_TAG}" https://github.com/libsdl-org/SDL.git /opt/SDL-src \
    && cmake -S /opt/SDL-src -B /opt/SDL-src/b-linux-x64 -G Ninja \
         -DCMAKE_BUILD_TYPE=Release \
         -DCMAKE_INSTALL_PREFIX=/opt/sdl3/linux-x64 \
    && cmake --build /opt/SDL-src/b-linux-x64 --parallel \
    && cmake --install /opt/SDL-src/b-linux-x64 \
    && cmake -S /opt/SDL-src -B /opt/SDL-src/b-linux-x86 -G Ninja \
         -DCMAKE_TOOLCHAIN_FILE=/opt/toolchains/i686-linux-gnu.cmake \
         -DCMAKE_BUILD_TYPE=Release \
         -DCMAKE_INSTALL_PREFIX=/opt/sdl3/linux-x86 \
    && cmake --build /opt/SDL-src/b-linux-x86 --parallel \
    && cmake --install /opt/SDL-src/b-linux-x86 \
    && cmake -S /opt/SDL-src -B /opt/SDL-src/b-windows-x86 -G Ninja \
         -DCMAKE_TOOLCHAIN_FILE=/opt/toolchains/i686-w64-mingw32.cmake \
         -DCMAKE_BUILD_TYPE=Release \
         -DCMAKE_INSTALL_PREFIX=/opt/sdl3/windows-x86 \
    && cmake --build /opt/SDL-src/b-windows-x86 --parallel \
    && cmake --install /opt/SDL-src/b-windows-x86 \
    && cmake -S /opt/SDL-src -B /opt/SDL-src/b-windows-x64 -G Ninja \
         -DCMAKE_TOOLCHAIN_FILE=/opt/toolchains/x86_64-w64-mingw32.cmake \
         -DCMAKE_BUILD_TYPE=Release \
         -DCMAKE_INSTALL_PREFIX=/opt/sdl3/windows-x64 \
    && cmake --build /opt/SDL-src/b-windows-x64 --parallel \
    && cmake --install /opt/SDL-src/b-windows-x64

ENV CCACHE_DIR=/ccache
WORKDIR /src
