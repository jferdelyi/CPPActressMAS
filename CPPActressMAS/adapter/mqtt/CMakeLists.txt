# MQTT adapter of CPPActressMAS, behind CAM_ADAPTER_MQTT: a library of its own, CPPActressMAS_mqtt_adapter
# (docs/ADAPTERS.md). It uses the libmosquitto of the MQTT transport (transport/mqtt/CMakeLists.txt), which the option
# needs: one copy of it, public for the programs that drive a broker themselves (its headers: CAM_MQTT_INCLUDES).

add_library(CPPActressMAS_mqtt_adapter STATIC ${CMAKE_CURRENT_LIST_DIR}/MqttAdapter.cpp ${CMAKE_CURRENT_LIST_DIR}/MqttAdapter.h)
target_link_libraries(CPPActressMAS_mqtt_adapter PUBLIC CPPActressMAS_mqtt libmosquitto_static)
target_include_directories(CPPActressMAS_mqtt_adapter SYSTEM PRIVATE ${CAM_MQTT_INCLUDES})
target_compile_options(CPPActressMAS_mqtt_adapter PRIVATE ${CAM_WARNING_OPTIONS})
target_compile_definitions(CPPActressMAS_mqtt_adapter PUBLIC CAM_ADAPTER_MQTT=1)
