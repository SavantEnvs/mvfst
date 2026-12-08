# syntax=docker/dockerfile:1.7
#
# Commit-image Dockerfile (SMALL form, PREFERRED) — builds ON TOP of the org C/C++ base
# image (ghcr.io/savantenvs/base). The base already provides debian + clang/llvm +
# libFuzzer/afl++ + the identities + the build-contract ENV, so this only adds the
# per-commit build (built on top of the prebuilt base, rather than building the toolchain in-image).
#
# Build (from the repo root):
#   DOCKER_BUILDKIT=1 docker build -f mayhem/Dockerfile \
#       --build-arg COMMIT=$(git rev-parse HEAD) \
#       [--build-arg SOURCE_DATE_EPOCH=$(date +%s)] \
#       -t mytag .

# The org base, pinned to a fixed DATE-tagged base (YYYYMMDD; shared by all integrations
# minted against it). Use the current dated tag; pin by digest in production: ...base@sha256:<digest>.
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
# SOURCE_DATE_EPOCH stays an ARG (available to build.sh); do NOT bake it as an ENV — an
# empty value breaks clang ("must be a non-negative decimal integer") both here and for
# any in-image rebuild. build.sh unsets it when empty.
ARG SOURCE_DATE_EPOCH

# Sanitizer override: the base exports SANITIZER_FLAGS (ASan+UBSan, halting) as the default.
# To change it for a build (e.g. ASan-only, or add MSan): --build-arg SANITIZER_FLAGS="...".
# Declare it WITHOUT a default (no '='): an undefaulted ARG lets the base ENV flow through to
# build.sh when not passed, and an explicit --build-arg overrides it. (An empty default — `=` —
# would instead shadow the base ENV and silently wipe the sanitizers.)
ARG SANITIZER_FLAGS
# Coverage (optional, off by default): instrument the TEST build to measure how much of the project
# the suite exercises — --build-arg COVERAGE_FLAGS="-fprofile-instr-generate -fcoverage-mapping".
# Empty by default (no effect on the normal oracle build); build.sh appends it to the test build only.
ARG COVERAGE_FLAGS=
# Build parallelism (optional). build.sh falls back to nproc when unset: --build-arg MAYHEM_JOBS=8
ARG MAYHEM_JOBS=

# If mayhem/build.sh needs EXTRA apt packages, install them as root before the build
# (re-pin to SOURCE_DATE_EPOCH first for reproducibility — repro-sources-list.sh ships
# in the base):
#   USER root
#   RUN [ -n "$SOURCE_DATE_EPOCH" ] && repro-sources-list.sh || true ; \
#       apt-get update && apt-get install -yq --no-install-recommends <pkgs> \
#    && rm -rf /var/lib/apt/lists/*
#   USER mayhem

# Anything the upstream build would download, or a library apt lacks or ships at the wrong version, is
# built once from pinned source into a static prefix under /opt/toolchains/deps/<name>-<version>/
# (root-owned, world-readable, no .so); build.sh just points at it, e.g. via PKG_CONFIG_PATH
# (SPEC §6.2 item 19). The source stays in $d/src and the build runs out of tree with -gdwarf-3, so
# backtraces show /opt/toolchains/deps/... paths and the harness binary stays DWARF <= 3. Example:
#   USER root
#   ARG JANSSON_VER=2.14.1
#   ARG JANSSON_SHA256=<sha256 of the tarball>
#   RUN d=/opt/toolchains/deps/jansson-${JANSSON_VER} && mkdir -p "$d/src" /tmp/dep-build \
#    && curl -fsSL -o /tmp/dep.tgz \
#         https://github.com/akheron/jansson/releases/download/v${JANSSON_VER}/jansson-${JANSSON_VER}.tar.gz \
#    && echo "${JANSSON_SHA256}  /tmp/dep.tgz" | sha256sum -c - \
#    && tar -xzf /tmp/dep.tgz --strip-components=1 -C "$d/src" && cd /tmp/dep-build \
#    && "$d/src/configure" --prefix="$d" --disable-shared --enable-static CFLAGS="-O2 -g -gdwarf-3" \
#    && make -j"$(nproc)" install \
#    && cd / && rm -rf /tmp/dep-build /tmp/dep.tgz && chmod -R a+rX "$d"
#   USER mayhem

# mvfst builds on folly + fizz at the exact revisions upstream pins in
# build/deps/github_hashes/ (they only build together at matching revisions), plus fmt and
# fast_float at the versions in build/fbcode_builder/manifests/. apt lacks these versions, so each
# is built once, uninstrumented, from a pinned tarball (sha256) into /opt/toolchains/deps/<name>-<ver>
# as static libraries with -gdwarf-3 (SPEC §6.2 item 19). Everything else comes from apt.
USER root
RUN [ -n "$SOURCE_DATE_EPOCH" ] && repro-sources-list.sh || true ; \
    apt-get update && apt-get install -yq --no-install-recommends \
      cmake ninja-build pkg-config curl ca-certificates \
      libboost-dev libboost-context-dev libboost-filesystem-dev libboost-program-options-dev \
      libboost-regex-dev libboost-system-dev libboost-thread-dev \
      libdouble-conversion-dev libgoogle-glog-dev libgflags-dev libevent-dev libssl-dev \
      libsodium-dev zlib1g-dev libzstd-dev liblz4-dev liblzma-dev libsnappy-dev libbz2-dev \
      libiberty-dev binutils-dev libgtest-dev libgmock-dev \
 && rm -rf /var/lib/apt/lists/*
ARG DEP_CFLAGS="-O2 -g -gdwarf-3 -fPIC"
ARG FMT_VER=12.1.0
ARG FMT_SHA256=ea7de4299689e12b6dddd392f9896f08fb0777ac7168897a244a6d6085043fea
RUN d=/opt/toolchains/deps/fmt-${FMT_VER} && mkdir -p "$d/src" /tmp/b && cd /tmp/b \
 && curl -fsSL -o dep.tgz https://github.com/fmtlib/fmt/archive/refs/tags/${FMT_VER}.tar.gz \
 && echo "${FMT_SHA256}  dep.tgz" | sha256sum -c - && tar -xzf dep.tgz --strip-components=1 -C "$d/src" \
 && cmake -G Ninja -S "$d/src" -B /tmp/b/o -DCMAKE_INSTALL_PREFIX="$d" -DCMAKE_BUILD_TYPE=None \
      -DCMAKE_CXX_FLAGS="$DEP_CFLAGS" -DBUILD_SHARED_LIBS=OFF -DFMT_TEST=OFF -DFMT_DOC=OFF \
 && cmake --build /tmp/b/o && cmake --install /tmp/b/o && cd / && rm -rf /tmp/b && chmod -R a+rX "$d"
ARG FASTFLOAT_VER=8.0.0
ARG FASTFLOAT_SHA256=f312f2dc34c61e665f4b132c0307d6f70ad9420185fa831911bc24408acf625d
RUN d=/opt/toolchains/deps/fast_float-${FASTFLOAT_VER} && mkdir -p "$d/src" /tmp/b && cd /tmp/b \
 && curl -fsSL -o dep.tgz https://github.com/fastfloat/fast_float/archive/refs/tags/v${FASTFLOAT_VER}.tar.gz \
 && echo "${FASTFLOAT_SHA256}  dep.tgz" | sha256sum -c - && tar -xzf dep.tgz --strip-components=1 -C "$d/src" \
 && cmake -G Ninja -S "$d/src" -B /tmp/b/o -DCMAKE_INSTALL_PREFIX="$d" \
 && cmake --build /tmp/b/o && cmake --install /tmp/b/o && cd / && rm -rf /tmp/b && chmod -R a+rX "$d"
# folly: build/deps/github_hashes/facebook/folly-rev.txt
ARG FOLLY_REV=7c132b09b239091d88cbf64ccc0f8103313760cd
ARG FOLLY_SHA256=272b356cf59e8aa4fbddf5ca530c2584cb817d21f333f09bf0e284a9777cd893
RUN d=/opt/toolchains/deps/folly-${FOLLY_REV} && mkdir -p "$d/src" /tmp/b && cd /tmp/b \
 && curl -fsSL -o dep.tgz https://github.com/facebook/folly/archive/${FOLLY_REV}.tar.gz \
 && echo "${FOLLY_SHA256}  dep.tgz" | sha256sum -c - && tar -xzf dep.tgz --strip-components=1 -C "$d/src" \
 && cmake -G Ninja -S "$d/src" -B /tmp/b/o -DCMAKE_INSTALL_PREFIX="$d" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
      -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="$DEP_CFLAGS -DNDEBUG" -DCMAKE_C_FLAGS_RELWITHDEBINFO="$DEP_CFLAGS -DNDEBUG" \
      -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTS=OFF -DCMAKE_DISABLE_FIND_PACKAGE_LibUnwind=ON \
      -DCMAKE_PREFIX_PATH="/opt/toolchains/deps/fmt-${FMT_VER};/opt/toolchains/deps/fast_float-${FASTFLOAT_VER}" \
 && cmake --build /tmp/b/o -j"$(nproc)" && cmake --install /tmp/b/o && cd / && rm -rf /tmp/b && chmod -R a+rX "$d"
# fizz: build/deps/github_hashes/facebookincubator/fizz-rev.txt
ARG FIZZ_REV=547612813e8ab19c82c0c0c38ba36151af86d428
ARG FIZZ_SHA256=5c4d13f0486821dd84939edbcfd40aa09836e9f277eea456be1d1e1703308643
RUN d=/opt/toolchains/deps/fizz-${FIZZ_REV} && mkdir -p "$d/src" /tmp/b && cd /tmp/b \
 && curl -fsSL -o dep.tgz https://github.com/facebookincubator/fizz/archive/${FIZZ_REV}.tar.gz \
 && echo "${FIZZ_SHA256}  dep.tgz" | sha256sum -c - && tar -xzf dep.tgz --strip-components=1 -C "$d/src" \
 && cmake -G Ninja -S "$d/src/fizz" -B /tmp/b/o -DCMAKE_INSTALL_PREFIX="$d" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
      -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="$DEP_CFLAGS -DNDEBUG" -DCMAKE_C_FLAGS_RELWITHDEBINFO="$DEP_CFLAGS -DNDEBUG" \
      -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DCMAKE_DISABLE_FIND_PACKAGE_liboqs=ON \
      -DCMAKE_PREFIX_PATH="/opt/toolchains/deps/folly-${FOLLY_REV};/opt/toolchains/deps/fmt-${FMT_VER};/opt/toolchains/deps/fast_float-${FASTFLOAT_VER}" \
 && cmake --build /tmp/b/o -j"$(nproc)" && cmake --install /tmp/b/o && cd / && rm -rf /tmp/b && chmod -R a+rX "$d"
ENV MVFST_DEPS_PREFIX="/opt/toolchains/deps/fizz-547612813e8ab19c82c0c0c38ba36151af86d428;/opt/toolchains/deps/folly-7c132b09b239091d88cbf64ccc0f8103313760cd;/opt/toolchains/deps/fmt-12.1.0;/opt/toolchains/deps/fast_float-8.0.0"
USER mayhem

# Source enters from the build CONTEXT (the CI checkout): the FULL repo (incl. .git
# history) is copied to /mayhem as `mayhem`; build.sh builds in place.
USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

# Anything a Dockerfile step materializes into the tree (downloaded fixtures, generated headers,
# vendored deps) MUST be committed or (re)created by build.sh: rlenv's patch grader runs
# `git clean -ffdX` before every graded build, so a gitignored, untracked file is gone by then and
# every honest patch scores zero (SPEC §6.2 item 16; verify-repo.sh checks it).
#
# OPTIONAL compile-cache pre-fill (SPEC §6.2 item 18). Bases minted with /opt/mayhem/ccache/prefill
# run the build under rlenv's pinned ccache, so the patch grader's first (otherwise cold) rebuild is
# warm — this is what keeps large C/C++ targets inside the build time limit. Older bases fall back to
# the plain build; a missing or stale pre-fill only costs a cold cache. Never enable ccache in
# build.sh or via ENV/PATH, and keep the compiler resolving by name (CC=clang) or nothing is cached.
RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

# Run the project's functional tests at build time IF the repo ships them (mayhem/test.sh is
# optional — omit it only when the repo has no tests meaningful for RL). A failing suite fails the
# image build, so the commit image is guaranteed to build AND pass its own tests.
RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh — repo ships no functional tests"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem
