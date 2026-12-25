cmake_minimum_required(VERSION 3.13)

if(NOT DEFINED PICO_BOARD OR NOT (PICO_BOARD STREQUAL "pico2" OR PICO_BOARD STREQUAL "pico2_w"))
    message(FATAL_ERROR "Explicitly set PICO_BOARD to pico2 or pico2_w")
endif()

if(NOT DEFINED MEO_GENERATED_C OR NOT EXISTS "${MEO_GENERATED_C}")
    message(FATAL_ERROR "Set MEO_GENERATED_C to the emitted LED self-check C file")
endif()
file(TO_CMAKE_PATH "${MEO_GENERATED_C}" MEO_GENERATED_C)

if(DEFINED MEO_INTEROP_GENERATED_C AND NOT EXISTS "${MEO_INTEROP_GENERATED_C}")
    message(FATAL_ERROR "MEO_INTEROP_GENERATED_C must name an emitted C file")
endif()
if(DEFINED MEO_INTEROP_GENERATED_C)
    file(TO_CMAKE_PATH "${MEO_INTEROP_GENERATED_C}" MEO_INTEROP_GENERATED_C)
endif()
if(DEFINED MEO_BUFFER_GENERATED_C AND NOT EXISTS "${MEO_BUFFER_GENERATED_C}")
    message(FATAL_ERROR "MEO_BUFFER_GENERATED_C must name an emitted C file")
endif()
if(DEFINED MEO_BUFFER_GENERATED_C)
    file(TO_CMAKE_PATH "${MEO_BUFFER_GENERATED_C}" MEO_BUFFER_GENERATED_C)
endif()

include("$ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake")
project(meo_pico2_led_selfcheck C CXX ASM)
pico_sdk_init()

add_executable(meo_pico2_led_selfcheck
    "${CMAKE_CURRENT_LIST_DIR}/../led_wrapper.c"
    "${MEO_GENERATED_C}"
)
set_source_files_properties("${MEO_GENERATED_C}" PROPERTIES
    COMPILE_DEFINITIONS "main=meo_generated_main;MEO_RUNTIME_VALIDATE"
)
target_link_libraries(meo_pico2_led_selfcheck PRIVATE pico_stdlib)
if(DEFINED MEO_INTEROP_GENERATED_C)
    add_executable(meo_pico2_interop_selfcheck
        "${CMAKE_CURRENT_LIST_DIR}/../led_wrapper.c"
        "${CMAKE_CURRENT_LIST_DIR}/../interop_bridge.c"
        "${MEO_INTEROP_GENERATED_C}"
    )
    set_source_files_properties("${MEO_INTEROP_GENERATED_C}" PROPERTIES
        COMPILE_DEFINITIONS "main=meo_generated_main;MEO_RUNTIME_VALIDATE"
        COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/../interop_bridge.h"
    )
    target_compile_definitions(meo_pico2_interop_selfcheck PRIVATE MEO_LED_INTEROP=1)
    target_link_libraries(meo_pico2_interop_selfcheck PRIVATE pico_stdlib)
    pico_enable_stdio_usb(meo_pico2_interop_selfcheck 0)
    pico_enable_stdio_uart(meo_pico2_interop_selfcheck 0)
    pico_add_extra_outputs(meo_pico2_interop_selfcheck)
endif()
if(DEFINED MEO_BUFFER_GENERATED_C)
    configure_file("${MEO_BUFFER_GENERATED_C}" "${CMAKE_CURRENT_BINARY_DIR}/program.c" COPYONLY)
    add_executable(meo_pico2_buffer_selfcheck
        "${CMAKE_CURRENT_LIST_DIR}/../led_wrapper.c"
        "${CMAKE_CURRENT_LIST_DIR}/../buffer_bridge.c"
        "${CMAKE_CURRENT_LIST_DIR}/../buffer_probe.c"
    )
    target_include_directories(meo_pico2_buffer_selfcheck PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(meo_pico2_buffer_selfcheck PRIVATE MEO_LED_BUFFER=1)
    target_link_libraries(meo_pico2_buffer_selfcheck PRIVATE pico_stdlib)
    pico_enable_stdio_usb(meo_pico2_buffer_selfcheck 0)
    pico_enable_stdio_uart(meo_pico2_buffer_selfcheck 0)
    pico_add_extra_outputs(meo_pico2_buffer_selfcheck)
    foreach(mode IN ITEMS 1 2 3)
        if(mode EQUAL 1)
            set(name first_alloc)
            set(pulses 5)
        elseif(mode EQUAL 2)
            set(name resize_failure)
            set(pulses 6)
        else()
            # Finite 128-lifetime batch; subsequent LED pulses only report it.
            # Keep the existing artifact name for compatibility.
            set(name buffer_soak)
            set(pulses 7)
        endif()
        set(target meo_pico2_${name}_selfcheck)
        add_executable(${target}
            "${CMAKE_CURRENT_LIST_DIR}/../led_wrapper.c"
            "${CMAKE_CURRENT_LIST_DIR}/../buffer_bridge.c"
            "${CMAKE_CURRENT_LIST_DIR}/../buffer_probe.c")
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        target_compile_definitions(${target} PRIVATE MEO_BUFFER_MODE=${mode} MEO_LED_PULSES=${pulses})
        target_link_libraries(${target} PRIVATE pico_stdlib)
        pico_enable_stdio_usb(${target} 0)
        pico_enable_stdio_uart(${target} 0)
        pico_add_extra_outputs(${target})
    endforeach()
endif()
add_executable(pico2_led_heartbeat heartbeat.c)
target_link_libraries(pico2_led_heartbeat PRIVATE pico_stdlib)
if(PICO_BOARD STREQUAL "pico2_w")
    if(NOT TARGET pico_cyw43_arch_none)
        message(FATAL_ERROR "pico2_w requires the SDK-compatible cyw43-driver (PICO_CYW43_DRIVER_PATH)")
    endif()
    set(led_targets meo_pico2_led_selfcheck pico2_led_heartbeat)
    if(TARGET meo_pico2_interop_selfcheck)
        list(APPEND led_targets meo_pico2_interop_selfcheck)
    endif()
    if(TARGET meo_pico2_buffer_selfcheck)
        list(APPEND led_targets meo_pico2_buffer_selfcheck
            meo_pico2_first_alloc_selfcheck meo_pico2_resize_failure_selfcheck
            meo_pico2_buffer_soak_selfcheck)
    endif()
    foreach(target IN LISTS led_targets)
        target_compile_definitions(${target} PRIVATE MEO_LED_CYW43=1)
        target_link_libraries(${target} PRIVATE pico_cyw43_arch_none)
    endforeach()
endif()
pico_enable_stdio_usb(meo_pico2_led_selfcheck 0)
pico_enable_stdio_uart(meo_pico2_led_selfcheck 0)
pico_add_extra_outputs(meo_pico2_led_selfcheck)
pico_enable_stdio_usb(pico2_led_heartbeat 0)
pico_enable_stdio_uart(pico2_led_heartbeat 0)
pico_add_extra_outputs(pico2_led_heartbeat)
