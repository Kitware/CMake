include(RunCMake)

run_cmake(IncorrectArguments)
run_cmake(KnownComponents)
run_cmake(UnknownComponent)

if(CMAKE_HOST_WIN32)
  run_cmake_script(ProgramWindows)
else()
  run_cmake_script(ProgramUnix)
endif()
