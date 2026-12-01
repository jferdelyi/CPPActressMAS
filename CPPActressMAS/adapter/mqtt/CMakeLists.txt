# MQTT adapter of CPPActressMAS, behind CAM_ADAPTER_MQTT (sources joined to the core library, docs/ADAPTERS.md). It uses
# the libmosquitto of the MQTT transport (transport/mqtt/CMakeLists.txt), which the option needs: its headers here, the
# library already linked by the transport (one copy of it).

set(CAM_ADAPTER_MQTT_SOURCES ${CMAKE_CURRENT_LIST_DIR}/MqttAdapter.cpp ${CMAKE_CURRENT_LIST_DIR}/MqttAdapter.h PARENT_SCOPE)
set(CAM_ADAPTER_MQTT_INCLUDES ${CAM_MQTT_INCLUDES} PARENT_SCOPE)
