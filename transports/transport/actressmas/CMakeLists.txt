# ActressMAS transport of CPPActressMAS, behind CAM_TRANSPORT_ACTRESSMAS: a library of its own over the core, which
# registers the scheme actressmas:// when its user calls cam::transport::actressmas::enable().
#
# A client of the ContainerServer of ActressMAS v3.1 (C#): no dependency but the sockets of the system (Winsock on
# Windows). The codec of its frames, ActressMasCodec, is part of the core whatever the option.

add_library(CPPActressMAS_actressmas STATIC
	${CMAKE_CURRENT_LIST_DIR}/ActressMasTransport.cpp ${CMAKE_CURRENT_LIST_DIR}/ActressMasTransport.h
	${CMAKE_CURRENT_LIST_DIR}/Socket.cpp ${CMAKE_CURRENT_LIST_DIR}/Socket.h)
# Over the core: one registry of the schemes for the program, its transports and its tests
target_link_libraries(CPPActressMAS_actressmas PUBLIC CPPActressMAS::CPPActressMAS)
target_include_directories(CPPActressMAS_actressmas PUBLIC ${CAM_TRANSPORTS_INCLUDE_DIR})
target_compile_options(CPPActressMAS_actressmas PRIVATE ${CAM_WARNING_OPTIONS})
# Its users know it is there
target_compile_definitions(CPPActressMAS_actressmas PUBLIC CAM_TRANSPORT_ACTRESSMAS=1)
if (WIN32)
	target_link_libraries(CPPActressMAS_actressmas PRIVATE ws2_32)
endif()
