set(board_support_requires board_i2c epdiy e0470_epaper_waveform sc7a20h cst836u device_power fatfs fca9555 frontlight
                   esp_driver_gpio esp_driver_i2c esp_driver_ledc esp_driver_rmt esp_driver_sdmmc)

set(board_support_sources
    "board_init.c"
    "board_epd_timing.c"
    "board_sd.c"
    "board_crashlog.c"
    "board_buzzer_stub.c"
    "board_metalio_e4p.c"
)

if(MOGO_TTS OR CMAKE_BUILD_EARLY_EXPANSION)
    list(APPEND board_support_sources "board_speaker.c")
    list(APPEND board_support_requires esp_driver_i2s esp_driver_uart)
endif()

idf_component_register(
    SRCS ${board_support_sources}
    INCLUDE_DIRS "include"
    REQUIRES ${board_support_requires}
    PRIV_REQUIRES bootloader_support spi_flash freertos esp_timer esp_mm
)

if(MOGO_TTS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MOGO_TTS=1)
endif()
