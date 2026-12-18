#!/bin/sh

# Add the Kitware APT repository, which carries CMake releases newer than the
# ones the distribution provides.  See `Help/dev/devcontainer.rst`.

set -e

readonly key_sha256="$1"

if test -z "$key_sha256"; then
    echo "usage: $0 <sha256-of-kitware-archive-key>" >&2
    exit 1
fi

export DEBIAN_FRONTEND=noninteractive

. /etc/os-release

readonly sources=/etc/apt/sources.list.d/kitware.sources
readonly keyring=/usr/share/keyrings/kitware-archive-keyring
readonly key_url=https://apt.kitware.com/keys/kitware-archive-latest.asc

# Describe the repository, verified with the keyring named as the argument.
write_sources() {
    cat > "$sources" <<EOF
Types: deb
URIs: https://apt.kitware.com/ubuntu/
Suites: ${VERSION_CODENAME}
Components: main
Signed-By: $1
EOF
}

apt-get update
apt-get install -y ca-certificates curl

# Bootstrap trust with the pinned `.asc` key, then use the package-managed
# `.gpg` keyring so that APT follows Kitware's key rotations.
curl -fsSL -o "$keyring.asc" "$key_url"
echo "$key_sha256  $keyring.asc" | sha256sum --check
write_sources "$keyring.asc"
apt-get update
apt-get install -y kitware-archive-keyring
write_sources "$keyring.gpg"
rm "$keyring.asc"
