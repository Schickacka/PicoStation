cmake_minimum_required(VERSION 3.12)
pico_sdk_init()
math(EXPR PICO_FLASH_SIZE_BYTES "${PICO_FLASH_SIZE_BYTES}")
math(EXPR BOOTLOADER_SIZE "${BOOTLOADER_SIZE}")
add_compile_options(-Wall -Wextra -Wnull-dereference -Wno-unused-parameter -Wno-unused-function -Wno-unused-variable)
# boot3 must be added before boot2
add_subdirectory(boot3)
add_subdirectory(boot2)
