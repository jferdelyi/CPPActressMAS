# The network transports of this build in one library, CPPActressMAS_transports: cam::transports::enable_all()
# registers every one of them (all/Transports.h). Always built: without any network transport it registers nothing.

add_library(CPPActressMAS_transports STATIC ${CMAKE_CURRENT_LIST_DIR}/Transports.cpp ${CMAKE_CURRENT_LIST_DIR}/Transports.h)
# Over the core: one registry of the schemes for the program, its transports and its tests
target_link_libraries(CPPActressMAS_transports PUBLIC CPPActressMAS::CPPActressMAS)
target_include_directories(CPPActressMAS_transports PUBLIC ${CAM_TRANSPORTS_INCLUDE_DIR})
target_compile_options(CPPActressMAS_transports PRIVATE ${CAM_WARNING_OPTIONS})
foreach (l_transport IN ITEMS actressmas mqtt zenoh)
	if (TARGET CPPActressMAS_${l_transport})
		target_link_libraries(CPPActressMAS_transports PUBLIC CPPActressMAS_${l_transport})
	endif()
endforeach()
