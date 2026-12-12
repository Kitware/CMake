if test "$CMAKE_CI_NIGHTLY" = "true"; then
  source .gitlab/ci/acpp-env.sh
  source .gitlab/ci/android-ndk-env.sh
  source .gitlab/ci/android-sdk-env.sh
  source .gitlab/ci/ispc-env.sh
fi

# Test in a Latin-1 locale.
export LANG=en_US.ISO-8859-1

#FIXME(#28215): The Fedora HDF5 cmake package files have bad paths.
sed -i -e '/\/\/usr\/lib64\/gfortran\/modules/ s|//usr||' \
          /usr/lib64/cmake/hdf5/hdf5-targets.cmake \
          /usr/lib64/mpich/lib/cmake/hdf5/hdf5-targets.cmake \
          /usr/lib64/openmpi/lib/cmake/hdf5/hdf5-targets.cmake

#FIXME(#28215): The HDF5 compiler wrappers drop a leading argument for each -c.
sed -i -e '/# shifted off the command-line/ a\      break' \
          /usr/bin/h5cc-64 \
          /usr/bin/h5c++-64 \
          /usr/bin/h5fc-64 \
          /usr/lib64/mpich/bin/h5pcc \
          /usr/lib64/mpich/bin/h5pfc \
          /usr/lib64/openmpi/bin/h5pcc \
          /usr/lib64/openmpi/bin/h5pfc
