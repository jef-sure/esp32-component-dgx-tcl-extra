#pragma once

#include "dgx_tcl_extra.h"
#include "esp_err.h"

static inline dgx_tcl_status_t extra_error(dgx_tcl_call_t *call, esp_err_t err)
{
    return dgx_tcl_error_code(call, NULL, "ESP_ERR", esp_err_to_name(err), err);
}

typedef struct extra_adc dgx_tcl_adc_t;
typedef struct extra_pwm dgx_tcl_pwm_t;
typedef struct dgx_tcl_i2c_bus dgx_tcl_i2c_bus_t;
typedef struct dgx_tcl_i2c_device dgx_tcl_i2c_device_t;
typedef struct dgx_tcl_spi_bus dgx_tcl_spi_bus_t;
typedef struct dgx_tcl_spi_device dgx_tcl_spi_device_t;
typedef struct extra_uart dgx_tcl_uart_t;
typedef struct extra_led_strip dgx_tcl_led_strip_t;
typedef struct dgx_tcl_camera dgx_tcl_camera_t;
typedef struct dgx_tcl_nvs dgx_tcl_nvs_t;
typedef struct dgx_tcl_buffer dgx_tcl_buffer_t;
typedef struct dgx_tcl_touch dgx_tcl_touch_t;
typedef struct dgx_tcl_wifi_station dgx_tcl_wifi_station_t;
typedef struct dgx_tcl_wifi_ap dgx_tcl_wifi_ap_t;
typedef struct dgx_tcl_http_server dgx_tcl_http_server_t;
typedef struct dgx_tcl_mdns dgx_tcl_mdns_t;
typedef struct dgx_tcl_sntp dgx_tcl_sntp_t;
typedef struct dgx_tcl_mqtt_client dgx_tcl_mqtt_client_t;
typedef struct dgx_tcl_http_client dgx_tcl_http_client_t;
typedef struct dgx_tcl_i2s_tx dgx_tcl_i2s_tx_t;
typedef struct dgx_tcl_pwm_audio dgx_tcl_pwm_audio_t;
typedef struct dgx_tcl_usb_hid_keyboard dgx_tcl_usb_hid_keyboard_t;
typedef struct dgx_tcl_ble_server dgx_tcl_ble_server_t;
typedef struct dgx_tcl_ble_service dgx_tcl_ble_service_t;
typedef struct dgx_tcl_ble_characteristic dgx_tcl_ble_characteristic_t;
typedef struct dgx_tcl_pcnt dgx_tcl_pcnt_t;
typedef struct dgx_tcl_rmt_tx dgx_tcl_rmt_tx_t;
typedef struct dgx_tcl_rmt_rx dgx_tcl_rmt_rx_t;
typedef struct dgx_tcl_uart_rs485 dgx_tcl_uart_rs485_t;
typedef struct dgx_tcl_twai dgx_tcl_twai_t;
typedef struct dgx_tcl_tcp_socket dgx_tcl_tcp_socket_t;
typedef struct dgx_tcl_udp_socket dgx_tcl_udp_socket_t;

void dgx_tcl_adc_free(dgx_tcl_adc_t *adc);
void dgx_tcl_pwm_free(dgx_tcl_pwm_t *pwm);
void dgx_tcl_i2c_bus_free(dgx_tcl_i2c_bus_t *bus);
void dgx_tcl_i2c_device_free(dgx_tcl_i2c_device_t *device);
void dgx_tcl_spi_bus_free(dgx_tcl_spi_bus_t *bus);
void dgx_tcl_spi_device_free(dgx_tcl_spi_device_t *device);
void dgx_tcl_uart_free(dgx_tcl_uart_t *uart);
void dgx_tcl_led_strip_free(dgx_tcl_led_strip_t *strip);
void dgx_tcl_camera_free(dgx_tcl_camera_t *camera);
void dgx_tcl_nvs_free(dgx_tcl_nvs_t *storage);
void dgx_tcl_buffer_free(dgx_tcl_buffer_t *buffer);
void dgx_tcl_touch_free(dgx_tcl_touch_t *touch);
void dgx_tcl_wifi_station_free(dgx_tcl_wifi_station_t *station);
void dgx_tcl_wifi_ap_free(dgx_tcl_wifi_ap_t *ap);
void dgx_tcl_http_server_free(dgx_tcl_http_server_t *server);
void dgx_tcl_mdns_free(dgx_tcl_mdns_t *responder);
void dgx_tcl_sntp_free(dgx_tcl_sntp_t *client);
void dgx_tcl_mqtt_client_free(dgx_tcl_mqtt_client_t *client);
void dgx_tcl_http_client_free(dgx_tcl_http_client_t *client);
void dgx_tcl_i2s_tx_free(dgx_tcl_i2s_tx_t *output);
void dgx_tcl_pwm_audio_free(dgx_tcl_pwm_audio_t *output);
void dgx_tcl_usb_hid_keyboard_free(dgx_tcl_usb_hid_keyboard_t *keyboard);
void dgx_tcl_ble_server_free(dgx_tcl_ble_server_t *server);
void dgx_tcl_ble_service_free(dgx_tcl_ble_service_t *service);
void dgx_tcl_ble_characteristic_free(dgx_tcl_ble_characteristic_t *characteristic);
void dgx_tcl_pcnt_free(dgx_tcl_pcnt_t *counter);
void dgx_tcl_rmt_tx_free(dgx_tcl_rmt_tx_t *output);
void dgx_tcl_rmt_rx_free(dgx_tcl_rmt_rx_t *input);
void dgx_tcl_uart_rs485_free(dgx_tcl_uart_rs485_t *serial);
void dgx_tcl_twai_free(dgx_tcl_twai_t *bus);
void dgx_tcl_tcp_socket_free(dgx_tcl_tcp_socket_t *socket);
void dgx_tcl_udp_socket_free(dgx_tcl_udp_socket_t *socket);

typedef struct dgx_tcl_websocket_client dgx_tcl_websocket_client_t;
void dgx_tcl_websocket_client_free(dgx_tcl_websocket_client_t *client);

typedef struct dgx_tcl_mcpwm dgx_tcl_mcpwm_t;
void dgx_tcl_mcpwm_free(dgx_tcl_mcpwm_t *pwm);

typedef struct dgx_tcl_i2s_rx dgx_tcl_i2s_rx_t;
void dgx_tcl_i2s_rx_free(dgx_tcl_i2s_rx_t *input);

typedef struct dgx_tcl_modbus_rtu_client dgx_tcl_modbus_rtu_client_t;
void dgx_tcl_modbus_rtu_client_free(dgx_tcl_modbus_rtu_client_t *client);

typedef struct dgx_tcl_modbus_tcp_client dgx_tcl_modbus_tcp_client_t;
void dgx_tcl_modbus_tcp_client_free(dgx_tcl_modbus_tcp_client_t *client);

typedef struct dgx_tcl_ble_client dgx_tcl_ble_client_t;
void dgx_tcl_ble_client_free(dgx_tcl_ble_client_t *client);

typedef struct dgx_tcl_sounds dgx_tcl_sounds_t;
typedef struct dgx_tcl_mixer dgx_tcl_mixer_t;
void dgx_tcl_sounds_free(dgx_tcl_sounds_t *sounds);
void dgx_tcl_mixer_free(dgx_tcl_mixer_t *mixer);

typedef struct dgx_tcl_mp3_player dgx_tcl_mp3_player_t;
void dgx_tcl_mp3_player_free(dgx_tcl_mp3_player_t *player);

typedef struct dgx_tcl_ds18b20 dgx_tcl_ds18b20_t;
void dgx_tcl_ds18b20_free(dgx_tcl_ds18b20_t *sensor);

typedef struct dgx_tcl_esp_now dgx_tcl_esp_now_t;
void dgx_tcl_esp_now_free(dgx_tcl_esp_now_t *radio);
