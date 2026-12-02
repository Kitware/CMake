# OPTIONAL should suppress any not-found messages.
message(STATUS "BEGIN TEST")
find_package(DoesNotExistAny OPTIONAL)
find_package(DoesNotExistConfig OPTIONAL CONFIG)
message(STATUS "END TEST")
