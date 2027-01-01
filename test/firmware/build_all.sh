#!/bin/bash
# Builds the test firmware for $IDF_TARGET with every command set the chip has: the peripherals, the network, BLE and,
# on the chips whose camera port the driver supports, the camera, each with an application partition of 3 MB. A warning
# in a file of the component fails the build. Runs from this directory with ESP-IDF active:
# IDF_TARGET=esp32c3 ./build_all.sh [--preview]
set -eo pipefail
cd "$(dirname "$0")"
: "${IDF_TARGET:?set IDF_TARGET}"
# an ESP-IDF set up by the installer of 6.x makes idf.py a function of the shell, which a script does not get
if ! command -v idf.py >/dev/null; then
    idf.py() { python "$IDF_PATH/tools/idf.py" "$@"; }
fi

periph="sdkconfig.defaults;sdkconfig.rgb.defaults;sdkconfig.pcnt.defaults;sdkconfig.rmt_tx.defaults"
periph+=";sdkconfig.rmt_rx.defaults;sdkconfig.modbus_rtu.defaults;sdkconfig.rs485.defaults;sdkconfig.twai.defaults"
periph+=";sdkconfig.mcpwm.defaults;sdkconfig.i2s_tx.defaults;sdkconfig.i2s_rx.defaults;sdkconfig.pwm_audio.defaults"
periph+=";sdkconfig.synth.defaults;sdkconfig.mp3.defaults;sdkconfig.usb_hid.defaults;sdkconfig.ds18b20.defaults"
# the touch set needs ESP-IDF 5.5
version=$(idf.py --version)
if [[ ! $version =~ v5\.[0-4] ]]; then
    periph+=";sdkconfig.touch.defaults"
fi
net="sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.network.defaults;sdkconfig.http_client.defaults"
net+=";sdkconfig.mqtt.defaults;sdkconfig.tcp_socket.defaults;sdkconfig.udp_socket.defaults;sdkconfig.http_ws.defaults"
net+=";sdkconfig.websocket_client.defaults;sdkconfig.modbus_tcp.defaults;sdkconfig.esp_now.defaults;sdkconfig.wifi_ap.defaults"
# the ESP32-P4 has Wi-Fi through a second chip, by esp_hosted for ESP-IDF 5.5 and later
if [[ $IDF_TARGET == esp32p4 && ! $version =~ v5\.[0-4] ]]; then
    net+=";sdkconfig.esp_hosted.defaults"
fi
ble="sdkconfig.defaults;sdkconfig.ble_gatt.defaults;sdkconfig.ble_client.defaults"

camera="sdkconfig.defaults;sdkconfig.camera.defaults"
groups="periph net ble"
case $IDF_TARGET in
    esp32 | esp32s2 | esp32s3) groups+=" camera" ;;
esac

for group in $groups; do
    dir="build-ci-$IDF_TARGET-$group"
    echo "== $IDF_TARGET: $group on $version"
    mkdir -p "$dir"
    idf.py $1 -B "$dir" -D IDF_TARGET="$IDF_TARGET" -D SDKCONFIG="$dir/sdkconfig" \
        -D SDKCONFIG_DEFAULTS="${!group};sdkconfig.ci.defaults" build 2>&1 | tee "$dir/build.log"
    if grep -E "jef-sure__dgx-tcl-extra/(src|include)/[^:]*:[0-9]+:[0-9]+: warning:" "$dir/build.log"; then
        echo "a warning in the component" >&2
        exit 1
    fi
done
