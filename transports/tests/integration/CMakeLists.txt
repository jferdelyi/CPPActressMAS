# Integration tests of the adapters (label integration).
set(CAM_TEST_TYPE integration)

# The REST adapter on 127.0.0.1, a client of cpp-httplib playing the bus (label rest).
if (CAM_ADAPTER_REST)
	cam_add_doctest(rest_adapter cam_rest_adapter_tests rest_adapter.cpp)
	target_link_libraries(cam_rest_adapter_tests CPPActressMAS_rest_adapter)
	set_tests_properties(integration.rest_adapter PROPERTIES LABELS "integration;rest")

	# Its HTTPS, or its refusal in a build without it; the certificates are those of the test "network.certificates"
	cam_add_doctest(rest_tls cam_rest_tls_tests rest_tls.cpp)
	target_link_libraries(cam_rest_tls_tests CPPActressMAS_rest_adapter)
	set_tests_properties(integration.rest_tls PROPERTIES LABELS "integration;rest" FIXTURES_REQUIRED certificates)
	set_property(TEST integration.rest_tls APPEND PROPERTY ENVIRONMENT "CAM_TEST_CERTIFICATES=${CAM_TEST_CERTIFICATES}")
endif()

# Each test of this folder gets its own rendezvous folder of the machine bus (CamTests.cmake)
cam_isolate_machine_bus()
