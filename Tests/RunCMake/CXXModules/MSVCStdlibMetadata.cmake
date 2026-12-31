cmake_minimum_required(VERSION 3.23)

include(Compiler/MSVC-CXX-CXXImportStd)

# Isolate the search from the host's installed toolsets and search paths.
set(CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH FALSE)
set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH FALSE)
set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH FALSE)
set(CMAKE_FIND_USE_PACKAGE_ROOT_PATH FALSE)
unset(ENV{INCLUDE})
unset(ENV{VCToolsInstallDir})
unset(CMAKE_CXX_STDLIB_MODULES_JSON)
unset(CMAKE_CXX_STANDARD_LIBRARY_INCLUDE_DIRECTORY)
unset(CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES)
file(REMOVE_RECURSE "${metadata_root}")

# Model two independent installations with conforming, nonempty metadata and
# distinct module source paths. No compiler process is needed for this test.
foreach (installation IN ITEMS selected environment)
  set(root "${metadata_root}/${installation}")
  file(MAKE_DIRECTORY "${root}/include" "${root}/bin/Hostx64/x64"
    "${root}/bin/x64" "${root}/modules")
  file(WRITE "${root}/bin/Hostx64/x64/cl.exe" "")
  file(WRITE "${root}/bin/x64/cl.exe" "")
  file(WRITE "${root}/modules/std.ixx" "export module std;\n")
  file(WRITE "${root}/modules/modules.json" "{
  \"version\": 1,
  \"revision\": 1,
  \"modules\": [{
    \"logical-name\": \"std\",
    \"source-path\": \"${root}/modules/std.ixx\",
    \"is-std-library\": true
  }]
}\n")
endforeach ()
set(selected "${metadata_root}/selected")
set(environment "${metadata_root}/environment")
set(CMAKE_CXX_COMPILER "${metadata_root}/missing/bin/Hostx64/x64/cl.exe")
set(ENV{VCToolsInstallDir} "${environment}")
set(ENV{INCLUDE} "${environment}/include")
set(expected "${selected}/modules/modules.json")

if (metadata_case STREQUAL "Compiler" OR metadata_case STREQUAL "PrefixPath")
  set(CMAKE_CXX_COMPILER "${selected}/bin/Hostx64/x64/cl.exe")
  if (metadata_case STREQUAL "PrefixPath")
    # An explicit CMake prefix retains its normal priority over the hints.
    set(CMAKE_PREFIX_PATH "${environment}/modules")
    set(expected "${environment}/modules/modules.json")
  endif ()
elseif (metadata_case STREQUAL "CompilerWine")
  set(CMAKE_CXX_COMPILER "${selected}/bin/x64/cl.exe")
elseif (metadata_case STREQUAL "Explicit")
  set(CMAKE_CXX_COMPILER "${environment}/bin/Hostx64/x64/cl.exe")
  set(CMAKE_CXX_STANDARD_LIBRARY_INCLUDE_DIRECTORY "${environment}/include")
  set(CMAKE_CXX_STDLIB_MODULES_JSON "${expected}")
elseif (metadata_case STREQUAL "SelectedInclude")
  set(CMAKE_CXX_COMPILER "${environment}/bin/Hostx64/x64/cl.exe")
  set(CMAKE_CXX_STANDARD_LIBRARY_INCLUDE_DIRECTORY "${selected}/include")
elseif (metadata_case STREQUAL "StandardIncludes")
  set(CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES "${selected}/include")
elseif (metadata_case STREQUAL "StandardIncludesOrder")
  set(CMAKE_CXX_COMPILER "${environment}/bin/Hostx64/x64/cl.exe")
  set(CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES
    "${selected}/include" "${environment}/include")
elseif (metadata_case STREQUAL "Environment")
  set(expected "${environment}/modules/modules.json")
elseif (metadata_case STREQUAL "IncludeEnvironment")
  unset(ENV{VCToolsInstallDir})
  set(expected "${environment}/modules/modules.json")
elseif (metadata_case STREQUAL "NotFound")
  unset(ENV{VCToolsInstallDir})
  unset(ENV{INCLUDE})
else ()
  message(FATAL_ERROR "Unknown metadata case: ${metadata_case}")
endif ()

_cmake_cxx_find_modules_json()
if (metadata_case STREQUAL "NotFound")
  if (DEFINED CMAKE_CXX_STDLIB_MODULES_JSON OR
      NOT CMAKE_CXX_COMPILER_IMPORT_STD_ERROR_MESSAGE STREQUAL
        "Could not find `modules.json` resource")
    message(FATAL_ERROR "Expected missing metadata diagnostic, got '${CMAKE_CXX_COMPILER_IMPORT_STD_ERROR_MESSAGE}'")
  endif ()
else ()
  cmake_path(NORMAL_PATH CMAKE_CXX_STDLIB_MODULES_JSON OUTPUT_VARIABLE actual)
  if (NOT actual STREQUAL expected)
    message(FATAL_ERROR "Selected '${CMAKE_CXX_STDLIB_MODULES_JSON}', expected '${expected}'")
  endif ()
  file(READ "${CMAKE_CXX_STDLIB_MODULES_JSON}" metadata)
  string(JSON source GET "${metadata}" modules 0 source-path)
  cmake_path(GET expected PARENT_PATH expected_dir)
  if (NOT source STREQUAL "${expected_dir}/std.ixx" OR NOT EXISTS "${source}")
    message(FATAL_ERROR "Incorrect module source '${source}'")
  endif ()
endif ()
if (DEFINED CACHE{_msvc_modules_json_file})
  message(FATAL_ERROR "Metadata search must not leave a cached result")
endif ()
