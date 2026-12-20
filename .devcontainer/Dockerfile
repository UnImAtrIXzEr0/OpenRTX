# Pinned by digest: the "Build and test" workflow rebuilds this Dockerfile on
# every run using ghcr.io/openrtx/openrtx-devcontainer as a layer cache, and a
# floating tag invalidates that cache (and forces a ~30 min toolchain rebuild
# from flaky GNU mirrors) every time the base image is republished. Bump the
# digest deliberately; expect one full rebuild when you do.
# Pulled through mirror.gcr.io (Google's Docker Hub cache, same digest): on
# 2026-12-16 Docker Hub answered the shared GitHub runner IPs with 429.
FROM mirror.gcr.io/library/ubuntu:24.04@sha256:fe81560990fae86dc4743202b2cb4d3df98d0bcf949173cecef15ce1127ef852

LABEL org.opencontainers.image.source=https://github.com/OpenRTX/OpenRTX

COPY --from=ghcr.io/astral-sh/uv:0.11.7 /uv /uvx /bin/

# Install dependencies
RUN apt-get update -y && apt-get install -y --no-install-recommends \
  git \
  wget \
  sudo \
  build-essential \
  libncurses5-dev \
  byacc \
  flex \
  texinfo \
  patch \
  tar \
  unzip \
  lzip \
  libelf-dev \
  perl \
  libexpat1-dev \
  ca-certificates \
  pkg-config \
  meson \
  cmake \
  libstdc++6 \
  libusb-1.0-0 \
  libusb-1.0-0-dev \
  dfu-util \
  libsdl2-dev \
  libcodec2-dev \
  libreadline-dev \
  gcc \
  g++ \
  python3 \
  && rm -rf /var/lib/apt/lists/*

# compile miosix compiler
# Pinned to Miosix v3.01: upstream layout changes have broken this build
# before (see issue #469), bump the SHA deliberately.
ARG MIOSIX_KERNEL_SHA=361e8c35b09ad73c15ded5332dff21ce8c9a711d
# ftpmirror.gnu.org redirects to a random mirror; on 2026-12-16 it sent the
# build to a mirror with a broken TLS certificate, and on 2026-12-17
# ftp.gnu.org itself timed out. Try a fixed list of mirrors in turn.
ARG GNU_MIRRORS="https://ftp.gnu.org/gnu https://mirrors.kernel.org/gnu https://ftp.fau.de/gnu https://mirror.netcologne.de/gnu"
COPY .devcontainer/gnu-fetch.sh /usr/local/bin/gnu-fetch.sh
RUN git init miosix-kernel \
  && cd miosix-kernel \
  && git remote add origin https://github.com/fedetft/miosix-kernel.git \
  && git fetch --depth 1 origin ${MIOSIX_KERNEL_SHA} \
  && git checkout FETCH_HEAD \
  && cd tools/compiler/gcc-9.2.0-mp3.2 \
  && sed -i "s#^\$WGET https://ftpmirror.gnu.org/#GNU_MIRRORS=\"${GNU_MIRRORS}\" sh /usr/local/bin/gnu-fetch.sh #" download.sh \
  && grep -q gnu-fetch download.sh \
  && sh download.sh \
  && bash install-script.sh -j`nproc`

# Build radio_tool from source (since the deb package doesnt support all architectures)
RUN git clone https://github.com/v0l/radio_tool \
    && cd radio_tool \
    && git checkout tags/v0.3.0 \
    && mkdir build && cd build \
    && cmake .. \
    && make -j4 \
    && make install
ENV PATH="$PATH:/usr/local/bin"

# Install opengd77 sources and put the firmware loader and tools in PATH
RUN git clone https://github.com/open-ham/OpenGD77.git /tmp/OpenGD77
ENV PATH="$PATH:/tmp/OpenGD77/tools/Python/FirmwareLoader:/tmp/OpenGD77/firmware/tools"

# Create and activate a virtual environment, using uv both to supply the
# interpreter (replacing the deadsnakes PPA) and to install into it.
ENV VIRTUAL_ENV=/opt/venv
ENV PATH="$VIRTUAL_ENV/bin:$PATH"

# Copy requirements.txt and install dependencies
WORKDIR /app
COPY requirements.txt .
RUN uv venv --python 3.11 $VIRTUAL_ENV \
    && uv pip install --no-cache -r requirements.txt
