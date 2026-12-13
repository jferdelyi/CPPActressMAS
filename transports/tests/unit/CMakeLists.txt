# Unit tests of the transports (label unit), one doctest program each.
set(CAM_TEST_TYPE unit)

# The ActressMAS transport without a connection: identifiers derived from the names, "name@container", the content as
# the C# reads it. Built with the transport only.
if (CAM_TRANSPORT_ACTRESSMAS)
	cam_add_doctest(actressmas_transport cam_actressmas_transport_tests actressmas_transport.cpp)
	target_link_libraries(cam_actressmas_transport_tests CPPActressMAS_actressmas)
endif()

# The network transports of this build in one call (CPPActressMAS_transports, enable_all()).
cam_add_doctest(transports cam_transports_tests transports.cpp)
target_link_libraries(cam_transports_tests CPPActressMAS_transports)

# Each test of this folder gets its own rendezvous folder of the machine bus (CamTests.cmake)
cam_isolate_machine_bus()
