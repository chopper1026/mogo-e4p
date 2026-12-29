# SPDX-FileCopyrightText: 2026 mindreset
# SPDX-License-Identifier: Apache-2.0
# 独立热点传书组件与嵌入页面。/ Standalone hotspot transfer component and embedded page.
idf_build_get_property(web_python PYTHON)
set(transfer_packer "${CMAKE_CURRENT_LIST_DIR}/../../tools/compress_transfer_page.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${transfer_packer}")
set(transfer_pages "")
foreach(name IN ITEMS upload tts_setup)
    set(source_page "${CMAKE_CURRENT_LIST_DIR}/${name}.html")
    set(packed_page "${CMAKE_CURRENT_BINARY_DIR}/web_assets/${name}.html.gz")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source_page}")
    execute_process(COMMAND "${web_python}" "${transfer_packer}"
        --source "${source_page}" --output "${packed_page}"
        RESULT_VARIABLE transfer_page_result)
    if(NOT transfer_page_result EQUAL 0)
        message(FATAL_ERROR "Transfer page compression failed for ${name}")
    endif()
    list(APPEND transfer_pages "${packed_page}")
endforeach()
idf_component_register(SRCS "wifi_transfer.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES restore_nvs
    REQUIRES memory_peak ble_page_turner book_search esp_wifi esp_netif esp_event esp_http_server nvs_flash fatfs esp_timer espressif__cjson
    EMBED_FILES ${transfer_pages})
target_compile_definitions(${COMPONENT_LIB} PRIVATE MOGO_TTS=1)
