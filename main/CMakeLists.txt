idf_component_register(SRCS "pppos.c" "main.c" "user_task.c" "mqtt.c" 
"pppos.c"
INCLUDE_DIRS "."
REQUIRES driver freertos mqtt json esp_wifi nvs_flash
esp_netif
esp_event
esp_http_server
esp_http_server
esp_https_ota 
app_update
EMBED_TXTFILES "isrgrootx1.pem")