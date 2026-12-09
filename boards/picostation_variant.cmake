set(PICOSTATION_PINOUT_FILE "${CMAKE_CURRENT_LIST_DIR}/${PICOSTATION_VARIANT}.cmake")
if (EXISTS ${PICOSTATION_PINOUT_FILE})
    include(${PICOSTATION_PINOUT_FILE})
else()
    message(FATAL_ERROR "Pinout file not found: ${PICOSTATION_PINOUT_FILE}")
endif()

option(PICOSTATION_EXT_LEDS "Enable external SD/Error LEDs (GP28/GP22)" OFF)
if(NOT PICOSTATION_EXT_LEDS)
    set(GPIO_LED_SD 31)
    set(GPIO_LED_ERR 31)
endif()

message(STATUS "Building for ${PICOSTATION_VARIANT} (EXT_LEDS=${PICOSTATION_EXT_LEDS}).")

configure_file(${CMAKE_CURRENT_LIST_DIR}/picostation_pinout.h.in picostation_pinout.h @ONLY)

set(PROJECT_NAME "${PICOSTATION_VARIANT}")
