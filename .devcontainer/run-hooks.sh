#!/bin/sh

# Run the optional hook for the phase named by the argument.
# See `Help/dev/devcontainer.rst`.

set -eu

readonly phase="$1"
readonly devcontainer_dir="$(cd -- "$(dirname -- "$0")" && pwd)"
readonly hooks_dir="$devcontainer_dir/hooks"
readonly hook="$hooks_dir/$phase.sh"

test -f "$hook" || exit 0

# Tell the hook where its own directory is.
CMAKE_DEVCONTAINER_HOOKS_DIR="$hooks_dir"
export CMAKE_DEVCONTAINER_HOOKS_DIR

# Fail the build if its hook cannot apply the customizations.  Report failures
# in other phases so the developer can still open the container and fix them.
if test "$phase" = build; then
    # The build's read-only bind mount cannot persist hook state.
    exec sh -e "$hook"
fi

# Keep generated state beside the hooks in the mounted source tree so it
# survives container rebuilds.  `.dockerignore` keeps potentially root-owned
# state out of the build context.
CMAKE_DEVCONTAINER_STATE_DIR="$devcontainer_dir/state"
export CMAKE_DEVCONTAINER_STATE_DIR
mkdir -p "$CMAKE_DEVCONTAINER_STATE_DIR"

sh -e "$hook" || echo "run-hooks.sh: $phase hook failed; continuing" >&2
