cmake_minimum_required(VERSION 3.13)

if(NOT DEFINED MEO_GENERATED_C OR NOT EXISTS "${MEO_GENERATED_C}")
    message(FATAL_ERROR "Set MEO_GENERATED_C to an existing C file emitted by meoc")
endif()

include("$ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake")
project(meo_pico2_usb_serial C CXX ASM)
pico_sdk_init()

add_executable(meo_pico2_usb_serial
    stdio_wrapper.c
    "${MEO_GENERATED_C}"
)

# The wrapper is the real C main(). Rename only the generated Meo entrypoint.
set_source_files_properties("${MEO_GENERATED_C}" PROPERTIES
    COMPILE_DEFINITIONS "main=meo_generated_main;MEO_RUNTIME_VALIDATE"
)

target_link_libraries(meo_pico2_usb_serial PRIVATE pico_stdlib)
pico_enable_stdio_usb(meo_pico2_usb_serial 1)
pico_enable_stdio_uart(meo_pico2_usb_serial 0)
pico_add_extra_outputs(meo_pico2_usb_serial)
