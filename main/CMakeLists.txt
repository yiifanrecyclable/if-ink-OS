# Pico derivative 2026-10-05: register the bounded Markdown parser component.
# 中文：注册有界Markdown解析器；原有硬件组件不变。
set(main_requires
    jpegdec
    app_update
    mbedtls
    md4c
    espressif__cjson
    espressif__expat
    esp_http_client
    esp_netif
    read_pico
    read_pico_transfer
    read_pico_search
    espressif__qrcode
    espressif__esp_jpeg
    espressif__libpng
    espressif__zlib
    espressif__esp_tinyusb
    e0470_epaper_waveform
    e0470_page_turn
    read_pico_pmu
    fatfs
    wear_levelling
    bootloader_support
    spi_flash
    heap
    nvs_flash
    esp_hw_support
    esp_rom
    esp_driver_gpio
    esp_driver_usb_serial_jtag
    esp_app_format
)
if("$ENV{IFINK_BLE_PAGER_COMPONENTS}" STREQUAL "ON")
    list(APPEND main_requires read_pico_ble_pager)
endif()
set(use_rle_boot_splash OFF)
if(IFINK_PUBLIC_BUILD OR IFINK_BETA_029_4_TEST OR IFINK_BETA_029_5_TEST)
    set(use_rle_boot_splash ON)
else()
    set(boot_splash_embed "assets/loading_4bpp.bin")
endif()
idf_component_register(
    SRCS
        "app_main.c"
        "ota_update.c"
        "ota_online.c"
        "ota_online_policy.c"
        "ota_stats.c"
        "display.c"
        "display_profiles.c"
        "sleep.c"
        "sleep_resume.c"
        "bundled_assets.c"
        "settings.c"
        "file_references.c"
        "wallpaper_preferences.c"
        "time_service.c"
        "time_zone.c"
        "operation_log.c"
        "shelf_perf.c"
        "power/battery_history.c"
        "app/app_loop.c"
        "app/app_registry.c"
        "ui/ui_kit.c"
        "ui/ui_book_cover.c"
        "ui/ui_i18n.c"
        "ui/ui_text_input.c"
        "ui/ui_standard_font.c"
        "ui/ui_time_zone.c"
        "ui/ui_download_wifi.c"
        "ui/ui_dictionary_catalog.c"
        "ui/ui_pinyin.c"
        "ui/ui_gesture.c"
        "ui/ui_power_dialog.c"
        "ui/ui_wifi_qr.c"
        "ui/datamatrix.c"
        "ui/ui_menu.c"
        "ui/ui_nav.c"
        "ui/ui_lunar.c"
        "ui/ui_banner.c"
        "ui/ui_prepare_splash.c"
        "ui/ui_image_dither.c"
        "ui/ui_wallpaper.c"
        "ui/ui_wallpaper_rotation.c"
        "apps/app_book.c"
        "apps/book_toc.c"
        "apps/app_dashboard.c"
        "apps/app_files.c"
        "apps/file_thumbnail.c"
        "apps/app_pindou.c"
        "apps/app_dictionary.c"
        "apps/cyber_beads.c"
        "apps/beads_png.c"
        "apps/file_tree.c"
        "apps/app_device_settings.c"
        "apps/app_first_setup.c"
        "assets/firmware_logo.c"
        "apps/app_image.c"
        "apps/app_transfer.c"
        "apps/transfer_appearance.c"
        "apps/app_cloud.c"
        "apps/usb_storage.c"
        "book/book_store.c"
        "book/record_store.c"
        "book/storage_maintenance.c"
        "book/book_progress.c"
        "book/book_progress_kv.c"
        "book/book_progress_snapshot.c"
        "book/book_recent_index.c"
        "book/book_shelf_index.c"
        "book/book_history_backup.c"
        "book/content_library.c"
        "book/book_title.c"
        "book/book_reading_stats.c"
        "book/reading_history_store.c"
        "book/book_source.c"
        "book/book_index_cache.c"
        "book/book_txt.c"
        "book/book_epub.c"
        "book/book_cover.c"
        "book/book_gif.c"
        "book/book_cover_store.c"
        "book/book_cover_auto.c"
        "book/zip_reader.c"
        "book/html_text.c"
        "book/markdown_text.c"
        "book/book_markdown.c"
        "book/book_excerpts.c"
        "book/document_image.c"
        "book/document_store.c"
        "cloud/cloud_protocol.c"
        "cloud/cloud_dav.c"
        "cloud/cloud_sync.c"
        "cloud/onedrive.c"
        "book/book_layout.c"
        "book/reader_input.c"
        "book/markdown_table.c"
        "book/gbk.c"
        "font/ttf_font.c"
        "font/app_font_context.c"
        "font/standard_font_install.c"
        "book/offline_dictionary.c"
        "font/ui_font.c"
        "factory/pmu_selftest.c"
        "factory/vcom_setup.c"
    REQUIRES ${main_requires}
    INCLUDE_DIRS "." "app" "apps" "font" "ui" "factory" "book" "cloud" "power"
    EMBED_FILES
        ${boot_splash_embed}
        "assets/builtin.ttf"
        "assets/reading.md"
        "assets/display-test.png"
)

if(use_rle_boot_splash)
    idf_build_get_property(python PYTHON)
    set(splash_source "${CMAKE_CURRENT_SOURCE_DIR}/assets/loading_4bpp.bin")
    set(splash_encoder "${CMAKE_CURRENT_SOURCE_DIR}/../tools/pack_boot_splash.py")
    set(splash_output "${CMAKE_CURRENT_BINARY_DIR}/loading_4bpp.rle")
    add_custom_command(OUTPUT "${splash_output}"
        COMMAND "${python}" "${splash_encoder}" "${splash_source}" "${splash_output}"
        DEPENDS "${splash_encoder}" "${splash_source}"
        VERBATIM)
    target_add_binary_data(${COMPONENT_LIB} "${splash_output}" BINARY)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE IFINK_RLE_BOOT_SPLASH=1)
endif()

# 网络与文档存储逻辑节约程序空间，渲染器和BSP保留原性能选项。
# Size-optimize network/document storage logic; keep renderer and BSP performance options.
set_source_files_properties(
    "cloud/cloud_protocol.c" "cloud/cloud_dav.c" "cloud/cloud_sync.c" "cloud/onedrive.c"
    "book/document_store.c" "book/markdown_text.c" "book/book_markdown.c"
    "font/standard_font_install.c" "ui/ui_standard_font.c"
    PROPERTIES COMPILE_OPTIONS "-Os"
)

if(NOT IFINK_ONEDRIVE_CLIENT_ID STREQUAL "")
    string(REGEX REPLACE "[0-9A-Fa-f]" "x" ifink_onedrive_id_shape "${IFINK_ONEDRIVE_CLIENT_ID}")
    if(NOT ifink_onedrive_id_shape STREQUAL "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx")
        message(FATAL_ERROR "IFINK_ONEDRIVE_CLIENT_ID must be a Microsoft public application GUID")
    endif()
    set_property(SOURCE "cloud/onedrive.c" APPEND PROPERTY COMPILE_DEFINITIONS "IFINK_ONEDRIVE_CLIENT_ID=\"${IFINK_ONEDRIVE_CLIENT_ID}\"")
endif()

if(IFINK_INKBUDDY)
    target_sources(${COMPONENT_LIB} PRIVATE "apps/app_inkbuddy.c" "apps/inkbuddy_wire.c")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE IFINK_INKBUDDY=1)
endif()
if(IFINK_BLE_PAGER_ENABLED)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE IFINK_BLE_PAGER=1)
endif()
if(IFINK_PUBLIC_BUILD OR IFINK_BETA_029_5_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE IFINK_COVER_MIDTONE_DITHER=1)
endif()
if(IFINK_DOCUMENT_TIMING)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE IFINK_DOCUMENT_TIMING=1)
endif()
