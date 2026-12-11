cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(envmon_node)

target_sources(app PRIVATE src/main.c src/reading.c)

# /env/air only on a node with a sensor (an overlay from sensors/) or simulated readings
dt_alias(temp_sensor PROPERTY "temp-sensor")
if(DEFINED temp_sensor OR CONFIG_ENVMON_SIMULATED)
  target_sources(app PRIVATE src/env_air.c)
endif()

# /act/fan only on the node with the fan LED (actuators/fan_led.overlay)
dt_alias(fan_led PROPERTY "fan-led")
if(DEFINED fan_led)
  target_sources(app PRIVATE src/fan.c)
endif()

# Collect the CoAP resources of the "envmon" service into one list
zephyr_linker_sources(DATA_SECTIONS sections-ram.ld)
zephyr_iterable_section(NAME coap_resource_envmon GROUP DATA_REGION ${XIP_ALIGN_WITH_INPUT})
