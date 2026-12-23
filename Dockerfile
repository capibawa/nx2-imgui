# switch 2 toolchain: devkitPro, libounce, drako3d and uam2
#
#   docker build -t nx2-imgui .
#   docker run --rm -v "${PWD}:/work" nx2-imgui make -j

FROM docker.io/devkitpro/devkita64:20260219 AS base
RUN apt-get update && \
    apt-get install -y --no-install-recommends ca-certificates curl git python3 && \
    rm -rf /var/lib/apt/lists/*

FROM base AS tools
ARG DRAKOTOOLS_COMMIT=6569f54518b6cea88ef59c1b9486b3d163d31313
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

RUN git clone https://github.com/ouncebrew/drakotools /src/drakotools && \
    cd /src/drakotools && \
    git checkout ${DRAKOTOOLS_COMMIT} && \
    meson setup build --prefix=/opt/ounce-tools && \
    ninja -C build install
RUN git clone https://github.com/ouncebrew/uam2 /src/uam2 && \
    cd /src/uam2 && \
    git checkout ${UAM2_COMMIT} && \
    meson setup build --prefix=/opt/ounce-tools && \
    ninja -C build install

FROM base
ARG OUNCE_DEVKIT_COMMIT=707bcc9f2ce4042bd34eff03b6d3f7eb2670aa2b
ARG DRAKO3D_COMMIT=7ee3311e7ae37d00ce0a40429d74455b90400a3a
ARG IMGUI_VERSION=v1.93.1

# libraries uam2 links to
RUN apt-get update && \
    apt-get install -y --no-install-recommends libdrm2 libexpat1 libzstd1 zlib1g && \
    rm -rf /var/lib/apt/lists/*
COPY --from=tools /opt/ounce-tools /opt/ounce-tools
ENV PATH=/opt/ounce-tools/bin:$PATH
RUN uam2 --version

# the base image has gcc 15, libounce is built with gcc 16
RUN dkp-pacman -Sy --noconfirm devkitA64 && \
    curl -fsSLo /tmp/install.sh https://raw.githubusercontent.com/ouncebrew/ounce-devkit/${OUNCE_DEVKIT_COMMIT}/install.sh && \
    sh /tmp/install.sh && \
    rm /tmp/install.sh

RUN git clone https://github.com/ouncebrew/drako3d /src/drako3d && \
    cd /src/drako3d && \
    git checkout ${DRAKO3D_COMMIT} && \
    make && \
    make install && \
    rm -rf /src/drako3d

RUN git clone --depth 1 -b ${IMGUI_VERSION} https://github.com/ocornut/imgui /opt/imgui
ENV IMGUI_DIR=/opt/imgui

WORKDIR /work
