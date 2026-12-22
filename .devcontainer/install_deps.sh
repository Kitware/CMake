#!/bin/sh

# Install dependencies, required by the project and optional for developer
# experience.  See `Help/dev/devcontainer.rst`.

set -e

export DEBIAN_FRONTEND=noninteractive

# Unlike our CI images, keep the documentation that packages carry: the base
# image excludes man pages and the like, which is not what one wants in a
# development environment.  Packages already installed in the base image
# remain without their documentation; `unminimize` restores that.
rm -f /etc/dpkg/dpkg.cfg.d/excludes

apt-get update
apt-get install -y $(grep -h '^[^#]\+$' /root/deps_packages.lst /root/dev_packages.lst)

# Use LLVM's versioned suite for clang-tidy and the module's development files.
. /etc/os-release
readonly llvm_suite="llvm-toolchain-${VERSION_CODENAME}-23"
readonly llvm_keyring=/usr/share/keyrings/llvm-archive-keyring.asc
curl -fsSL -o "$llvm_keyring" https://apt.llvm.org/llvm-snapshot.gpg.key
cat > /etc/apt/sources.list.d/llvm.sources <<EOF
Types: deb
URIs: https://apt.llvm.org/${VERSION_CODENAME}/
Suites: ${llvm_suite}
Components: main
Signed-By: ${llvm_keyring} 6084F3CF814B57C1CF12EFD515CF4D18AF4F7421
EOF
apt-get update
apt-get install -y -t "$llvm_suite" \
    "clang-tidy-23/$llvm_suite" \
    "libclang-23-dev/$llvm_suite" \
    "llvm-23-dev/$llvm_suite"

# Add locales, the way our CI images do, for the tests that need them.
sed -i -E '/^# en_US[ .](ISO-8859-1|UTF-8)( |$)/ s/^# //' /etc/locale.gen
dpkg-reconfigure --frontend=noninteractive locales

# Expose the selected versions to callers that use unversioned names,
# including `CMakeLists.txt` when it looks up `clang-tidy`.
ln -s "$(command -v clang-format-18)" /usr/local/bin/clang-format
ln -s "$(command -v clang-tidy-23)" /usr/local/bin/clang-tidy
