# Tests of the transports and the adapters: one folder per type, with the labels of the tests of the core.
#
#   unit/         unit         the ActressMAS transport without a connection; enable_all()
#   integration/  integration  the REST adapter on 127.0.0.1 (plus rest)
#   network/      network      the network transports and the MQTT adapter (plus mqtt, zenoh or actressmas)

# Every program of the tests is built with the warnings of the project (CAM_WARNING_OPTIONS, root CMakeLists.txt)
add_compile_options(${CAM_WARNING_OPTIONS})

add_subdirectory(unit)
add_subdirectory(integration)
add_subdirectory(network)
