if(IDF_TARGET STREQUAL "linux")
    idf_component_register()
    return()
endif()

if(IDF_VERSION_MAJOR GREATER 5 OR (IDF_VERSION_MAJOR EQUAL 5 AND IDF_VERSION_MINOR GREATER_EQUAL 3))
    set(drivers esp_driver_gpio esp_driver_ledc esp_driver_i2c esp_driver_spi esp_driver_uart)
else()
    set(drivers driver)
endif()

set(srcs)
if(CONFIG_DGX_ENABLE_TCL)
    set(srcs "src/adc.c" "src/pwm.c" "src/io.c" "src/i2c.c" "src/spi.c" "src/uart.c" "src/esp_info.c"
        "src/nvs.c" "src/buffer.c")
    if(CONFIG_DGX_TCL_EXTRA_LED_STRIP)
        list(APPEND srcs "src/led_strip.c")
    endif()
    if(CONFIG_DGX_TCL_EXTRA_TOUCH)
        if("${IDF_VERSION_MAJOR}.${IDF_VERSION_MINOR}" VERSION_LESS "5.5")
            message(FATAL_ERROR "The touch command set requires ESP-IDF 5.5 or later")
        endif()
        list(APPEND srcs "src/touch.c")
    endif()
    if(CONFIG_DGX_TCL_EXTRA_WIFI)
        list(APPEND srcs "src/wifi.c")
    endif()
endif()

if("${IDF_VERSION_MAJOR}.${IDF_VERSION_MINOR}" VERSION_GREATER_EQUAL "5.5")
    list(APPEND drivers esp_driver_touch_sens)
endif()

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "src"
    PRIV_REQUIRES ${drivers} esp_adc esp_timer pthread esp_hw_support spi_flash esp_psram nvs_flash esp_wifi esp_netif esp_event
)

if(CONFIG_DGX_ENABLE_TCL)
    dgx_tcl_commands(src/extra_adc.tcmd INIT dgx_tcl_extra_adc_init)
    dgx_tcl_commands(src/extra_pwm.tcmd INIT dgx_tcl_extra_pwm_init)
    dgx_tcl_commands(src/extra_i2c.tcmd INIT dgx_tcl_extra_i2c_init)
    dgx_tcl_commands(src/extra_spi.tcmd INIT dgx_tcl_extra_spi_init)
    dgx_tcl_commands(src/extra_uart.tcmd INIT dgx_tcl_extra_uart_init)
    dgx_tcl_commands(src/extra_esp.tcmd INIT dgx_tcl_extra_esp_init)
    dgx_tcl_commands(src/extra_nvs.tcmd INIT dgx_tcl_extra_nvs_init)
    dgx_tcl_commands(src/extra_buffer.tcmd INIT dgx_tcl_extra_buffer_init)
    if(CONFIG_DGX_TCL_EXTRA_LED_STRIP)
        dgx_tcl_commands(src/extra_led_strip.tcmd INIT dgx_tcl_extra_led_strip_init)
    endif()
    if(CONFIG_DGX_TCL_EXTRA_TOUCH)
        dgx_tcl_commands(src/extra_touch.tcmd INIT dgx_tcl_extra_touch_init)
    endif()
    if(CONFIG_DGX_TCL_EXTRA_WIFI)
        dgx_tcl_commands(src/extra_wifi.tcmd INIT dgx_tcl_extra_wifi_init)
    endif()
endif()
