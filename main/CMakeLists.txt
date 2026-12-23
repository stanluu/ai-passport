idf_component_register(
    SRCS "main.c"
         "launcher_nav.c"
         "ui_theme.c"
         "app_remote.c"
         "ble_hid.c"
         "hid_gesture.c"
         "app_findmy.c"
         "findmy.c"
         "findmy_adv.c"
    INCLUDE_DIRS "."
    REQUIRES bsp bt esp_hw_support esp_partition esp_timer nvs_flash
)
