# switch 2 toolchain: devkitPro, libounce, libkaihen and drako3d
#
#   docker build -t nx2-imgui .
#   docker run --rm -v "${PWD}:/work" nx2-imgui make -j
#
# with the shader compiler, only for make shaders:
#
#   docker build -t nx2-imgui-shaders --target shaders .
#   docker run --rm -v "${PWD}:/work" nx2-imgui-shaders make shaders

FROM docker.io/devkitpro/devkita64:20260219 AS base
RUN apt-get update && \
    apt-get install -y --no-install-recommends ca-certificates curl git python3 && \
    rm -rf /var/lib/apt/lists/*

# drako3d is built with these
FROM base AS drakotools
ARG DRAKOTOOLS_COMMIT=6569f54518b6cea88ef59c1b9486b3d163d31313
RUN apt-get update && \
    apt-get install -y --no-install-recommends bison build-essential flex meson && \
    rm -rf /var/lib/apt/lists/*
RUN git clone https://github.com/ouncebrew/drakotools /src/drakotools && \
    cd /src/drakotools && \
    git checkout ${DRAKOTOOLS_COMMIT} && \
    meson setup build --prefix=/opt/ounce-tools && \
    ninja -C build install

FROM base AS devkit
ARG DEVKITA64_VERSION=r30-1
ARG GCC_VERSION=16.1.0-1
ARG BINUTILS_VERSION=2.46.0-1
ARG LIBOUNCE_VERSION=20261127-1
ARG OUNCEVK_VERSION=20261123.1-1
ARG OUNCE_FINGERPRINT=DFEAE7FA965D1E6C0D41D4D75DB9FDBFA4A4DE29
COPY --from=drakotools /opt/ounce-tools /opt/ounce-tools
ENV PATH=/opt/ounce-tools/bin:$PATH

# the base image has gcc 15, libounce is built with gcc 16
RUN packages=https://pkg.devkitpro.org/packages && arch=$(uname -m) && \
    dkp-pacman -U --noconfirm \
        ${packages}/linux/${arch}/devkita64-binutils-${BINUTILS_VERSION}-${arch}.pkg.tar.zst \
        ${packages}/linux/${arch}/devkita64-gcc-${GCC_VERSION}-${arch}.pkg.tar.zst \
        ${packages}/devkitA64-${DEVKITA64_VERSION}-any.pkg.tar.zst

# ounce-devkit's install.sh also gets devkitPro's package lists, which their server often refuses on GitHub
RUN packages=https://pkg.ouncebrew.org && \
    curl -fsSLo /tmp/ounce.gpg ${packages}/ounce.gpg && \
    dkp-pacman-key --add /tmp/ounce.gpg && \
    dkp-pacman-key --lsign-key ${OUNCE_FINGERPRINT} && \
    rm /tmp/ounce.gpg && \
    dkp-pacman -U --noconfirm \
        ${packages}/libounce-${LIBOUNCE_VERSION}-any.pkg.tar.zst \
        ${packages}/ouncevk-${OUNCEVK_VERSION}-any.pkg.tar.zst

# the versions from here on aren't at the top, or a new one would build the toolchain above again
# kaihen 1.0.0 has no package of libkaihen
ARG KAIHEN_VERSION=1.0.0
RUN git clone --depth 1 -b ${KAIHEN_VERSION} https://github.com/ouncebrew/kaihen /src/kaihen && \
    make -C /src/kaihen/libkaihen install && \
    rm -rf /src/kaihen

ARG DRAKO3D_COMMIT=7ee3311e7ae37d00ce0a40429d74455b90400a3a
RUN git clone https://github.com/ouncebrew/drako3d /src/drako3d && \
    cd /src/drako3d && \
    git checkout ${DRAKO3D_COMMIT} && \
    make && \
    make install && \
    rm -rf /src/drako3d

ARG IMGUI_VERSION=v1.93.1
RUN git clone --depth 1 -b ${IMGUI_VERSION} https://github.com/ocornut/imgui /opt/imgui
ENV IMGUI_DIR=/opt/imgui

# only for the image and download examples
ARG STB_COMMIT=21866938dc8288aec83f31bb02e655a0d3847cd7
RUN mkdir /opt/stb && \
    curl -fsSLo /opt/stb/stb_image.h https://raw.githubusercontent.com/nothings/stb/${STB_COMMIT}/stb_image.h
ENV STB_DIR=/opt/stb

WORKDIR /work

FROM base AS uam2
ARG UAM2_COMMIT=57adc81037550ed5c03bf31610fcfe2cc5db74f6
# uam2 builds mesa, which needs newer rust and bindgen than debian 12 has
ARG RUST_VERSION=1.90.0
ARG BINDGEN_VERSION=0.72.1
ARG CBINDGEN_VERSION=0.29.0

RUN apt-get update && \
    apt-get install -y --no-install-recommends bison build-essential flex glslang-tools libclang-dev libdrm-dev \
        libexpat1-dev libzstd-dev pkg-config python3-venv spirv-tools zlib1g-dev && \
    rm -rf /var/lib/apt/lists/*
RUN python3 -m venv /opt/meson && \
    /opt/meson/bin/pip install --no-cache-dir meson==1.9.1 ninja mako pyyaml packaging
RUN curl -fsSL https://sh.rustup.rs | sh -s -- -y --profile minimal --default-toolchain ${RUST_VERSION}
ENV PATH=/opt/meson/bin:/root/.cargo/bin:$PATH
RUN cargo install --locked bindgen-cli@${BINDGEN_VERSION} cbindgen@${CBINDGEN_VERSION}

RUN git clone https://github.com/ouncebrew/uam2 /src/uam2 && \
    cd /src/uam2 && \
    git checkout ${UAM2_COMMIT} && \
    meson setup build --prefix=/opt/ounce-tools && \
    ninja -C build install

FROM devkit AS shaders
RUN apt-get update && \
    apt-get install -y --no-install-recommends libdrm2 libexpat1 libzstd1 zlib1g && \
    rm -rf /var/lib/apt/lists/*
COPY --from=uam2 /opt/ounce-tools /opt/ounce-tools
RUN uam2 --version

# the default, without the shader compiler
FROM devkit
