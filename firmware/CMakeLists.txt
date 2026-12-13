cmake_minimum_required(VERSION 3.20)
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards)
set(PICO_BOARD greycat CACHE STRING "Board")
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(greycat_workshop C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()
foreach(role target reader)
  add_executable(greycat_${role} ${role}.c reader_tools.c)
  target_include_directories(greycat_${role} PRIVATE ${CMAKE_CURRENT_LIST_DIR})
  target_link_libraries(greycat_${role} pico_stdlib hardware_uart hardware_spi hardware_pwm)
  target_compile_options(greycat_${role} PRIVATE -Wall -Wextra -Werror)
  pico_enable_stdio_usb(greycat_${role} 1)
  pico_enable_stdio_uart(greycat_${role} 0)
  # Trying 1200 baud must not reset a student badge into BOOTSEL.
  target_compile_definitions(greycat_${role} PRIVATE PICO_ENABLE_USB_RESET_VIA_BAUD_RATE=0)
  pico_add_extra_outputs(greycat_${role})
endforeach()
target_sources(greycat_target PRIVATE uart_tests.c clock_diagnostics.c led_effects.c name_store.c
  oled/oled.c oled/display.c oled/menu.c audio/audio.c audio/speech.c audio/feedback.c)
# Optional OLED support lives in oled/ and buzzer audio in audio/; the reader uses neither.
target_include_directories(greycat_target PRIVATE ${CMAKE_CURRENT_LIST_DIR}/oled
  ${CMAKE_CURRENT_LIST_DIR}/audio)
target_include_directories(greycat_target SYSTEM PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/audio/third_party)
target_link_libraries(greycat_target hardware_clocks hardware_i2c hardware_dma hardware_flash pico_flash pico_multicore)
