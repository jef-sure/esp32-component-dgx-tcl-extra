#pragma once

#include "dgx_tcl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The build adds each command set used by dgx_tcl_need() automatically.
 * For scripts loaded at run time, a program without build-time scripts
 * may add the sets it makes available using these functions. */
dgx_tcl_status_t dgx_tcl_extra_adc_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_pwm_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_i2c_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_spi_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_uart_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_esp_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_nvs_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_buffer_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_json_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_crypto_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_DS18B20 is enabled. */
dgx_tcl_status_t dgx_tcl_extra_ds18b20_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_ESP_NOW is enabled. */
dgx_tcl_status_t dgx_tcl_extra_esp_now_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_LED_STRIP is enabled. */
dgx_tcl_status_t dgx_tcl_extra_led_strip_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_CAMERA is enabled. */
dgx_tcl_status_t dgx_tcl_extra_camera_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_TOUCH is enabled. */
dgx_tcl_status_t dgx_tcl_extra_touch_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_WIFI is enabled. */
dgx_tcl_status_t dgx_tcl_extra_wifi_init(dgx_tcl_t *tcl);

/* Available when CONFIG_DGX_TCL_EXTRA_WIFI_AP is enabled. */
dgx_tcl_status_t dgx_tcl_extra_wifi_ap_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_HTTP_SERVER is enabled. */
dgx_tcl_status_t dgx_tcl_extra_http_server_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_MDNS is enabled. */
dgx_tcl_status_t dgx_tcl_extra_mdns_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_CLOCK is enabled. */
dgx_tcl_status_t dgx_tcl_extra_clock_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_sntp_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_MQTT is enabled. */
dgx_tcl_status_t dgx_tcl_extra_mqtt_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_HTTP_CLIENT is enabled. */
dgx_tcl_status_t dgx_tcl_extra_http_client_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_I2S_TX is enabled. */
dgx_tcl_status_t dgx_tcl_extra_i2s_tx_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_PWM_AUDIO is enabled. */
dgx_tcl_status_t dgx_tcl_extra_pwm_audio_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_USB_HID is enabled. */
dgx_tcl_status_t dgx_tcl_extra_usb_hid_keyboard_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_BLE_GATT is enabled. */
dgx_tcl_status_t dgx_tcl_extra_ble_gatt_init(dgx_tcl_t *tcl);

/* Available when CONFIG_DGX_TCL_EXTRA_BLE_CLIENT is enabled. */
dgx_tcl_status_t dgx_tcl_extra_ble_client_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_PCNT is enabled. */
dgx_tcl_status_t dgx_tcl_extra_pcnt_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_RMT_TX is enabled. */
dgx_tcl_status_t dgx_tcl_extra_rmt_tx_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_RMT_RX is enabled. */
dgx_tcl_status_t dgx_tcl_extra_rmt_rx_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_RS485 is enabled. */
dgx_tcl_status_t dgx_tcl_extra_uart_rs485_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_TWAI is enabled. */
dgx_tcl_status_t dgx_tcl_extra_twai_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_TCP_SOCKET is enabled. */
dgx_tcl_status_t dgx_tcl_extra_tcp_socket_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_UDP_SOCKET is enabled. */
dgx_tcl_status_t dgx_tcl_extra_udp_socket_init(dgx_tcl_t *tcl);

/* Available when CONFIG_DGX_TCL_EXTRA_WEBSOCKET_CLIENT is enabled. */
dgx_tcl_status_t dgx_tcl_extra_websocket_client_init(dgx_tcl_t *tcl);

/* Available when CONFIG_DGX_TCL_EXTRA_MCPWM is enabled. */
dgx_tcl_status_t dgx_tcl_extra_mcpwm_init(dgx_tcl_t *tcl);

/* Available when CONFIG_DGX_TCL_EXTRA_I2S_RX is enabled. */
dgx_tcl_status_t dgx_tcl_extra_i2s_rx_init(dgx_tcl_t *tcl);

/* Available when CONFIG_DGX_TCL_EXTRA_MODBUS_RTU is enabled. */
dgx_tcl_status_t dgx_tcl_extra_modbus_rtu_client_init(dgx_tcl_t *tcl);

/* Available when CONFIG_DGX_TCL_EXTRA_MODBUS_TCP is enabled. */
dgx_tcl_status_t dgx_tcl_extra_modbus_tcp_client_init(dgx_tcl_t *tcl);

/* Available when CONFIG_DGX_TCL_EXTRA_SYNTH is enabled. */
dgx_tcl_status_t dgx_tcl_extra_synth_init(dgx_tcl_t *tcl);
/* Available when CONFIG_DGX_TCL_EXTRA_MP3 is enabled. */
dgx_tcl_status_t dgx_tcl_extra_mp3_init(dgx_tcl_t *tcl);

/* Immutable PCM: unsigned 8-bit or signed little-endian 16-bit samples,
 * interleaved when channels is two. The descriptor and data must remain
 * valid for the lifetime of the interpreter and any outstanding playback. */
typedef struct {
    const uint8_t *data;
    size_t size;
    uint32_t rate;
    uint8_t bits;
    uint8_t channels;
} dgx_tcl_pcm_t;
/* Available when CONFIG_DGX_TCL_EXTRA_I2S_TX or CONFIG_DGX_TCL_EXTRA_PWM_AUDIO is enabled. */
dgx_tcl_status_t dgx_tcl_extra_pcm_add(dgx_tcl_t *tcl, const char *name, const dgx_tcl_pcm_t *pcm);

/* A file of sounds and music of jef-sure/fm-synthesizer built into the firmware, as fm_synth_sounds() of its CMake
 * makes it: clock_sounds and clock_sounds_size of clock_sounds.h. The descriptor and the file must remain valid for the
 * lifetime of the interpreter; a script opens it with "sounds create bank &clock". */
typedef struct {
    const void *data;
    size_t size;
} dgx_tcl_sounds_blob_t;
/* Available when CONFIG_DGX_TCL_EXTRA_SYNTH is enabled. DGX_TCL_ERROR when the file is no file of sounds. */
dgx_tcl_status_t dgx_tcl_extra_sounds_add(dgx_tcl_t *tcl, const char *name, const dgx_tcl_sounds_blob_t *blob);

#ifdef __cplusplus
}
#endif
