cmake_minimum_required(VERSION 3.13)

if(NOT DEFINED VO4_GENERATED_C OR NOT EXISTS "${VO4_GENERATED_C}")
    message(FATAL_ERROR "Set VO4_GENERATED_C to an existing C file emitted by vo4c")
endif()

include("$ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake")
project(vo4_pico2_usb_serial C CXX ASM)
pico_sdk_init()

add_executable(vo4_pico2_usb_serial
    stdio_wrapper.c
    "${VO4_GENERATED_C}"
)

# The wrapper is the real C main(). Rename only the generated Vo4 entrypoint.
set_source_files_properties("${VO4_GENERATED_C}" PROPERTIES
    COMPILE_DEFINITIONS "main=vo4_generated_main;VO4_RUNTIME_VALIDATE"
)

target_link_libraries(vo4_pico2_usb_serial PRIVATE pico_stdlib)
pico_enable_stdio_usb(vo4_pico2_usb_serial 1)
pico_enable_stdio_uart(vo4_pico2_usb_serial 0)
pico_add_extra_outputs(vo4_pico2_usb_serial)
