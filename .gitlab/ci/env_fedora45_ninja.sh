source .gitlab/ci/env_fedora45_ninja_common.sh

if test "$CMAKE_CI_NIGHTLY" = "true"; then
  source .gitlab/ci/acpp-env.sh
  source .gitlab/ci/appimagetool-env.sh
  source .gitlab/ci/ispc-env.sh
fi

# This job builds CMake as C++17.  Prevent C++20 headers from being used.
if test "$CMAKE_CONFIGURATION" = "fedora45_ninja" -a "$CI_JOB_STAGE" = "build"; then
  for i in ranges; do
    sed -i -e '$a#error "Use <cm/'"$i"'> instead"' "/usr/include/c++/16/$i"
  done
fi
