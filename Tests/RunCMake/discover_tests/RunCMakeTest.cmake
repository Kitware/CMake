include(RunCMake)

# Isolate our ctest runs from external environment.
unset(ENV{CTEST_PARALLEL_LEVEL})
unset(ENV{CTEST_OUTPUT_ON_FAILURE})

if(NOT RunCMake_GENERATOR_IS_MULTI_CONFIG)
  set(RunCMake_TEST_OPTIONS -DCMAKE_BUILD_TYPE=Debug)
endif()

block()
  set(RunCMake_TEST_BINARY_DIR "${RunCMake_BINARY_DIR}/basic-build")
  run_cmake(basic)
  set(RunCMake_TEST_NO_CLEAN 1)
  run_cmake_command(basic-build ${CMAKE_COMMAND} --build . --config Debug)

  run_cmake_command(PROPERTY ${CMAKE_CTEST_COMMAND} -C Debug -N -L LBL1)

  set(ENV{TEST_LABEL} "FOO")
  run_cmake_command(ENVIRONMENT ${CMAKE_CTEST_COMMAND} -C Debug -R "Env.")

  run_cmake_command(COMMAND_EXPAND_LISTS
    ${CMAKE_CTEST_COMMAND} -C Debug -N -R "ExpandLists.")
endblock()

block()
  run_cmake(bad-discovery-properties-cmake)
  run_cmake(bad-test-properties-cmake)
endblock()

block()
  set(RunCMake_TEST_BINARY_DIR "${RunCMake_BINARY_DIR}/crlf-build")
  run_cmake(crlf)
  set(RunCMake_TEST_NO_CLEAN 1)
  run_cmake_command(crlf-build ${CMAKE_COMMAND} --build . --config Debug)
  run_cmake_command(crlf-test ${CMAKE_CTEST_COMMAND} -C Debug -N)
endblock()

block()
  # Policy CMP0224 has to reach the tests that discovery creates.
  set(RunCMake_TEST_BINARY_DIR "${RunCMake_BINARY_DIR}/fixture-repeat-mode-build")
  run_cmake(fixture-repeat-mode)
  set(RunCMake_TEST_NO_CLEAN 1)
  run_cmake_command(fixture-repeat-mode-build
    ${CMAKE_COMMAND} --build . --config Debug)
  run_cmake_command(fixture-repeat-mode-test
    ${CMAKE_CTEST_COMMAND} -C Debug --repeat until-fail:2)
endblock()

function(run_case CASE)
  set(RunCMake_TEST_BINARY_DIR ${RunCMake_BINARY_DIR}/${CASE}-build)
  run_cmake(${CASE})
  set(RunCMake_TEST_NO_CLEAN 1)
  run_cmake_command(${CASE}-build ${CMAKE_COMMAND} --build .  --config Debug)
  run_cmake_command(${CASE}-test ${CMAKE_CTEST_COMMAND} -C Debug)
endfunction()

run_case(bad-discovery-properties-ctest)
run_case(bad-test-properties-ctest)

run_case(bad-command)
run_case(bad-regex)
run_case(discovery-failure)
run_case(discovery-timeout)

function(check_discovery step expected_count expected_name)
  execute_process(
    COMMAND "${CMAKE_CTEST_COMMAND}" -C Debug --show-only=json-v1
    WORKING_DIRECTORY "${RunCMake_TEST_BINARY_DIR}"
    OUTPUT_VARIABLE listing COMMAND_ERROR_IS_FATAL ANY)
  string(JSON name GET "${listing}" tests 0 name)
  file(READ "${RunCMake_TEST_BINARY_DIR}/discovery.log" log)
  string(LENGTH "${log}" count)
  if(NOT count EQUAL expected_count OR NOT name STREQUAL expected_name)
    message(FATAL_ERROR
      "${step}: expected ${expected_count} discoveries and test '${expected_name}', got ${count} discoveries and test '${name}'")
  endif()
endfunction()

block()
  set(bin "${RunCMake_BINARY_DIR}/cache-build")
  set(RunCMake_TEST_BINARY_DIR "${bin}")
  run_cmake(cache)
  set(RunCMake_TEST_NO_CLEAN 1)
  check_discovery(uncached-first 1 original.one)
  check_discovery(uncached-second 2 original.one)

  run_cmake_with_options(cache -DCACHE_DISCOVERY=ON)
  check_discovery(populate-cache 3 original.one)
  check_discovery(reuse-cache 3 original.one)

  run_cmake_with_options(cache -DCACHE_TEST_PREFIX=updated)
  check_discovery(changed-template 3 updated.one)

  # Backdate the cache entry so the dependency is newer without waiting for
  # the file system clock to tick.
  file(GLOB entry RELATIVE "${bin}" "${bin}/CMakeFiles/DiscoverTests/*.out")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf aged.tar
    --mtime=2000-01-01UTC -- "${entry}"
    WORKING_DIRECTORY "${bin}" COMMAND_ERROR_IS_FATAL ANY)
  file(REMOVE "${bin}/${entry}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E tar xf aged.tar
    WORKING_DIRECTORY "${bin}" COMMAND_ERROR_IS_FATAL ANY)
  file(APPEND "${bin}/input.dep" " changed")
  check_discovery(newer-dependency 4 updated.one)

  run_cmake_with_options(cache -DCACHE_LISTING=two)
  check_discovery(changed-discovery-args 5 updated.two)
endblock()
