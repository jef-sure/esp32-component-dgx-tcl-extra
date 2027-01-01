set(shared ../../firmware/main)
idf_component_register(SRCS "main.c" ${shared}/network_fixture.c ${shared}/mqtt_fixture.c
    PRIV_INCLUDE_DIRS ../../../host ../../../host/include PRIV_REQUIRES esp_partition esp_timer)
# a module for each program of run.py, named by its first script
dgx_tcl_need(unconnected.tcl ${shared}/uart_rs485_checks.tcl ${shared}/modbus_rtu_checks.tcl)
dgx_tcl_need(storage.tcl ${shared}/nvs_checks.tcl ${shared}/json_checks.tcl ${shared}/crypto_checks.tcl ${shared}/power_checks.tcl)
dgx_tcl_need(${shared}/uart_loopback.tcl ${shared}/uart_only.tcl)
dgx_tcl_need(pair.tcl ${shared}/uart_loopback.tcl ${shared}/pair_modbus_rtu.tcl pair_rs485.tcl)
dgx_tcl_need(port_errors.tcl)
dgx_tcl_need(cut_wire.tcl)
dgx_tcl_need(network.tcl ${shared}/wifi_checks.tcl wifi_computer.tcl ${shared}/tcp_socket_checks.tcl ${shared}/udp_socket_checks.tcl ${shared}/modbus_tcp_checks.tcl
    ${shared}/http_checks.tcl ${shared}/http_ws_checks.tcl ${shared}/http_client_checks.tcl ${shared}/websocket_client_checks.tcl
    ${shared}/esp_now_checks.tcl ${shared}/esp_now_station_checks.tcl ${shared}/wifi_ap_checks.tcl ${shared}/wifi_ap_station_checks.tcl
    ../../../tcl/captive_dns.tcl ${shared}/captive_dns_checks.tcl)
dgx_tcl_need(portal.tcl ../../../tcl/captive_dns.tcl)
dgx_tcl_need(mqtt.tcl ${shared}/mqtt_checks.tcl ${shared}/mqtt_tcp_checks.tcl)
dgx_tcl_need(outside.tcl)
dgx_tcl_need(${shared}/peripherals.tcl ${shared}/adc_checks.tcl ${shared}/touch_checks.tcl ${shared}/pcnt_checks.tcl ${shared}/rmt_tx_checks.tcl
    ${shared}/rmt_rx_checks.tcl ${shared}/mcpwm_checks.tcl ${shared}/twai_checks.tcl ${shared}/usb_hid_keyboard_checks.tcl ${shared}/mdns_checks.tcl
    ${shared}/i2s_tx_checks.tcl ${shared}/i2s_rx_checks.tcl ${shared}/pwm_audio_checks.tcl ${shared}/ble_gatt_checks.tcl ${shared}/ble_client_checks.tcl)
dgx_tcl_need(${shared}/camera_checks.tcl)
dgx_tcl_need(silence.tcl)
dgx_tcl_need(thermometers.tcl ${shared}/ds18b20_checks.tcl)
dgx_tcl_need(${shared}/esp_now_pair.tcl)
dgx_tcl_need(restart.tcl)
dgx_tcl_need(watchdog.tcl)
dgx_tcl_need(deep_sleep.tcl)
dgx_tcl_need(sound_i2s.tcl)
dgx_tcl_need(sound_pwm.tcl)
dgx_tcl_need(pack.tcl ${shared}/pack_checks.tcl ${shared}/i2s_wav_checks.tcl ${shared}/pwm_wav_checks.tcl ${shared}/http_file_checks.tcl)
dgx_tcl_need(mixer.tcl ${shared}/pack_checks.tcl ${shared}/synth_checks.tcl)
dgx_tcl_need(mixer_i2s.tcl)
dgx_tcl_need(mixer_pwm.tcl)
dgx_tcl_need(mp3.tcl ${shared}/pack_checks.tcl ${shared}/mp3_checks.tcl ${shared}/mp3_mixer_checks.tcl)
# the rate of the MP3 file, a higher one and a lower one
foreach(rate 22050 48000 16000)
    configure_file(mp3_rate.tcl.in "${CMAKE_CURRENT_BINARY_DIR}/mp3_${rate}.tcl" @ONLY)
    dgx_tcl_need("${CMAKE_CURRENT_BINARY_DIR}/mp3_${rate}.tcl")
endforeach()
dgx_tcl_need(radio.tcl)
dgx_tcl_need(codec.tcl ../../../tcl/es8311.tcl)
include(${shared}/test_pack.cmake)
dgx_tcl_commands(${shared}/network_fixture.tcmd INIT network_fixture_init)
dgx_tcl_commands(${shared}/mqtt_fixture.tcmd INIT mqtt_fixture_init)
