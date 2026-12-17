if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/online_assets/online.bin")
    message(FATAL_ERROR "Run .venv/bin/python tools/prepare_online.py first")
endif()
idf_component_register(
    SRCS "main.c" "eva_paint.c" "eva_settings.c" "eva_settings_store.c"
         "eva_online.c" "eva_directory.c" "eva_services.c" "eva_network.c" "eva_fm.c" "eva_music.c"
         "eva_adpcm.c" "eva_logo_assets.c" "eva_radio_player.c" "eva_radio_stream.c"
         "music/music_lyrics.c" "music/music_playback_order.c"
         "music/netease_direct_adapter.c" "music/music_artwork.c" "music/music_cover_png.c"
         "music/music_artwork_policy.c" "music/music_provider.c" "music/music_qr_image.c"
    INCLUDE_DIRS "." "music"
    REQUIRES bsp esp_wifi esp_http_server esp_http_client esp_netif nvs_flash json esp_audio_codec
        mbedtls esp_timer lwip esp_app_format esp_event esp_hw_support audio_stream bounded_http
        netease_client netease_direct_client qqmusic_direct_client
    EMBED_FILES "../assets/audio/startup.adpcm" "online_assets/online.bin"
    EMBED_TXTFILES "eva_setup.html"
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE EVA_ONLINE=1)
if(EVA_DEVICE_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE EVA_DEVICE_TEST=1)
endif()
add_custom_target(eva_sdkconfig_check
    COMMAND "${PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/../tools/check_sdkconfig.py"
        --defaults "${CMAKE_CURRENT_LIST_DIR}/../sdkconfig.defaults" --config "${SDKCONFIG}"
    VERBATIM
)
add_dependencies(${COMPONENT_LIB} eva_sdkconfig_check)
