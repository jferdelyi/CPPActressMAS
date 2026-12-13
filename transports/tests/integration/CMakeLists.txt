# Integration tests of the adapters (label integration).
set(CAM_TEST_TYPE integration)

# The REST adapter on 127.0.0.1, a client of cpp-httplib playing the bus (label rest).
if (CAM_ADAPTER_REST)
	cam_add_doctest(rest_adapter cam_rest_adapter_tests rest_adapter.cpp)
	target_link_libraries(cam_rest_adapter_tests CPPActressMAS_rest_adapter)
	set_tests_properties(integration.rest_adapter PROPERTIES LABELS "integration;rest")
endif()

# Each test of this folder gets its own rendezvous folder of the machine bus (CamTests.cmake)
cam_isolate_machine_bus()
