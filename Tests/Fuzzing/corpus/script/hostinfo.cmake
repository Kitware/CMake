cmake_host_system_information(RESULT host QUERY HOSTNAME FQDN TOTAL_PHYSICAL_MEMORY IS_64BIT OS_PLATFORM)
cmake_host_system_information(RESULT cpu QUERY NUMBER_OF_LOGICAL_CORES NUMBER_OF_PHYSICAL_CORES ProcessorDescription)
message(STATUS "host=${host} cpu=${cpu}")
