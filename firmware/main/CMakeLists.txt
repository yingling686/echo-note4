idf_component_register(SRCS "main.cc" "app.cc" "ui.cc" "ui_pages.cc" "net.cc" "storage.cc" "http.cc" "echo_api.cc" "echo_data.cc" "power.cc" "comic.cc" "qimen.cc"
                       REQUIRES zectrix_epd driver esp_timer app_update esp_wifi esp_netif esp_event esp_http_client esp_http_server esp-tls nvs_flash json esp_adc
                       EMBED_FILES
                       "assets/f10.bin"
                       "assets/f13.bin"
                       "assets/f14.bin"
                       "assets/f15.bin"
                       "assets/f16.bin"
                       "assets/f17.bin"
                       "assets/f18.bin"
                       "assets/f20.bin"
                       "assets/f22.bin"
                       "assets/f36.bin"
                       "assets/f42.bin"
                       "assets/f88.bin")
