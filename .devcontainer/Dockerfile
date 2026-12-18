# syntax=docker/dockerfile:1

# Base image for the CMake development container.

# Ubuntu provides the required `clang-format` version and supports Kitware's
# APT repository for newer CMake releases than what the distribution provides.
ARG BASE_IMAGE=ubuntu:26.04

FROM ${BASE_IMAGE}

ARG USERNAME=cmake-dev
ARG USER_UID=1000
ARG USER_GID=${USER_UID}

# The SHA-256 of the signing key `apt.kitware.com` publishes.  Kitware rotates
# that key every few years; updating this hash both approves the new key and
# forces the step below to fetch it again rather than reuse a cached layer.
# Read the current value with:
# curl -fsSL https://apt.kitware.com/keys/kitware-archive-latest.asc | sha256sum
ARG KITWARE_PUBLIC_KEY_SHA256=801bc629e356c3c96f184351272914222ce427777400fa7d1baed3ab180b3e3b

RUN --mount=type=bind,source=install_kitware_archive.sh,target=/root/install_kitware_archive.sh \
    --mount=type=bind,source=docker-clean,target=/etc/apt/apt.conf.d/docker-clean \
    --mount=type=cache,target=/var/lib/apt/lists,sharing=locked \
    --mount=type=cache,target=/var/cache/apt,sharing=locked \
    sh /root/install_kitware_archive.sh ${KITWARE_PUBLIC_KEY_SHA256}

# Mask the base image's `docker-clean` configuration so that downloaded APT
# packages are cached for subsequent builds.
RUN --mount=type=bind,source=install_deps.sh,target=/root/install_deps.sh \
    --mount=type=bind,source=deps_packages.lst,target=/root/deps_packages.lst \
    --mount=type=bind,source=dev_packages.lst,target=/root/dev_packages.lst \
    --mount=type=bind,source=docker-clean,target=/etc/apt/apt.conf.d/docker-clean \
    --mount=type=cache,target=/var/lib/apt/lists,sharing=locked \
    --mount=type=cache,target=/var/cache/apt,sharing=locked \
    sh /root/install_deps.sh

RUN --mount=type=bind,source=install_glab.sh,target=/root/install_glab.sh \
    --mount=type=cache,target=/root/.npm,sharing=locked \
    --mount=type=tmpfs,target=/tmp \
    sh /root/install_glab.sh

RUN --mount=type=bind,source=install_ast_grep.sh,target=/root/install_ast_grep.sh \
    --mount=type=tmpfs,target=/tmp \
    sh /root/install_ast_grep.sh

# Create an unprivileged user matching the typical host account so that files
# created in the mounted source tree are not owned by `root`.
RUN --mount=type=bind,source=create_user.sh,target=/root/create_user.sh \
    sh /root/create_user.sh ${USERNAME} ${USER_UID} ${USER_GID}

# The optional build hook can use `sudo`.  Mount `hooks` beside the dispatcher
# so it can find them the same way during build and container startup.
# Set the working directory and `HOME` explicitly for the hook.
USER ${USERNAME}
WORKDIR /home/${USERNAME}
RUN --mount=type=bind,source=run-hooks.sh,target=/opt/cmake-dev/run-hooks.sh \
    --mount=type=bind,source=hooks,target=/opt/cmake-dev/hooks \
    HOME=/home/${USERNAME} sh /opt/cmake-dev/run-hooks.sh build
