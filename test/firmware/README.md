# Test firmware

[Русская версия](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/test/firmware/README-ru.md)

The default build checks that constructors reject bad arguments and that an object can be created again after a failed attempt. It also checks buffers, `json`, `crypto`, the chip information, the watchdog while it is fed, the RTC memory, and NVS entries in the `dgx_extra_test` namespace: write, read, reopen and erase.

## Building for every chip

`build_all.sh` builds the firmware for the chip in `IDF_TARGET` with every command set that chip has. It produces a firmware each for the peripherals, the network, BLE and, on ESP32, ESP32-S2 and ESP32-S3, the camera, with a 3 MB application partition (`partitions_ci.csv`). A warning in a source file of the component fails the build. CI (`.github/workflows/check.yml`) runs the same build on ESP-IDF 5.4, 5.5 and 6.1. The build directories are named `build-ci-<chip>-<part>`.

```sh
IDF_TARGET=esp32c3 ./build_all.sh
IDF_TARGET=esp32h4 ./build_all.sh --preview
```

The ADC checks (`adc_checks.tcl`) are built in only on chips that have an ADC.

## UART loopback test

On an ESP32, connect GPIO17 (TX) to GPIO16 (RX), if the module exposes these pins. The test uses UART1. It checks byte transfer, receive events, the timeout, cancelling a pending operation when the object is destroyed, flushing the buffer and reopening the port. Transfer is tested at 9600 to 921600 baud, with 5 to 8 data bits, with parity, and with one or two stop bits.

```sh
idf.py -B build-uart -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.uart -D DGX_EXTRA_UART_LOOPBACK=ON build
```

When the test passes, it prints `ALL UART LOOPBACK TESTS PASSED`.

## Tests with a single jumper wire

The same GPIO17 → GPIO16 jumper is enough to run UART, SPI, PWM and servo tests one after another. SPI drives SCLK on GPIO18, which stays unconnected. This build also runs the default constructor, NVS and buffer checks.

```sh
idf.py -B build-pair -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.pair -D DGX_EXTRA_PAIR_LOOPBACK=ON build
```

When all four tests pass, the firmware prints `ALL GPIO PAIR TESTS PASSED`.

To test I²C on the same board, add a jumper GPIO18 ↔ GPIO19. SDA uses the 16–17 pair and SCL uses the 18–19 pair. The firmware detects the second jumper with open drain and the internal pull-ups. If the jumper is there, it runs the extra I²C test; otherwise it prints `SKIP I2C`.

Add `sdkconfig.rgb.defaults` to the configuration and the test measures WS2812 data frames over the same GPIO17 → GPIO16 jumper. An RMT receiver checks the RGB/GRB component order, filling two LEDs, clearing, and creating the object again.

With `sdkconfig.pcnt.defaults` and `sdkconfig.rmt_tx.defaults`, the RMT transmitter on GPIO17 sends a given number of pulses and PCNT on GPIO16 counts them across the ±100 limits: accumulating up and down right after creation, after `clear`, and without accumulation. With `sdkconfig.modbus_rtu.defaults`, the Modbus RTU client transmits on GPIO17 and receives on GPIO19, while a Tcl server on UART2 receives on GPIO16 and replies from GPIO18 (this needs both jumpers; RTS is the free GPIO21). The server sends frames with a valid CRC: registers, replies 255, 256 and 257 bytes long, an invalid byte count, noise before the address, an exception, and silence. This build skips the default Modbus RTU check on a silent line, because the 17 → 16 jumper echoes the client's own request back to it.

```sh
idf.py -B build-pair -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.pair -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.rgb.defaults;sdkconfig.pcnt.defaults;sdkconfig.rmt_tx.defaults;sdkconfig.modbus_rtu.defaults' -D DGX_EXTRA_PAIR_LOOPBACK=ON build
```

## Touch pins

On a chip with capacitive touch inputs, add `sdkconfig.touch.defaults` to the configuration and set two free touch-capable GPIOs in `DGX_EXTRA_TOUCH_TEST_PIN` and `DGX_EXTRA_TOUCH_TEST_SECOND_PIN`. The self-test reads both channels, checks that a second object on a busy channel fails, deletes one channel and creates it again. On a plain ESP32, GPIO4 and GPIO27 work if they are free.

## ESP32-S3 N16R8

The build for a board with 16 MB flash, 8 MB octal PSRAM and an on-board RGB LED on GPIO48 uses the tutorial examples' profile. It checks filling up to 4 MiB of PSRAM, freeing and reallocating the buffer, touch inputs on GPIO4/5, and the network command sets. During the RGB sequence, watch the LED: it should show red, green and blue, then turn off.

```sh
idf.py -B build-s3 -D IDF_TARGET=esp32s3 -D SDKCONFIG=sdkconfig.s3 -D 'SDKCONFIG_DEFAULTS=../../examples/s3_tutorial/sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.network.defaults;sdkconfig.touch.defaults;sdkconfig.rgb.defaults' -D DGX_EXTRA_TOUCH_TEST_PIN=4 -D DGX_EXTRA_TOUCH_TEST_SECOND_PIN=5 -D DGX_EXTRA_LED_STRIP_TEST_PIN=48 build
```

## ESP32 hardware self-test

The UART, SPI, PWM and I²C tests need a plain ESP32 with two I²C controllers (for example, ESP32-WROOM-32). On a spare board, connect these pins:

| Output | Input | What it tests |
| --- | --- | --- |
| GPIO27 | GPIO14 | UART1 TX → RX |
| GPIO23 | GPIO19 | SPI2 MOSI → MISO |
| GPIO25 | GPIO26 | LEDC → RMT RX |
| GPIO21 | GPIO32 | I²C0 SDA ↔ I²C1 SDA |
| GPIO22 | GPIO33 | I²C0 SCL ↔ I²C1 SCL |

GPIO18 is the SPI clock output; leave it unconnected. For I²C, two external 4.7 kΩ pull-up resistors from GPIO21 and GPIO22 to 3.3 V are recommended. With short wires, the internal pull-ups that both drivers enable are also enough.

With ESP-IDF 5.5.4 and a local DGX checkout next to this repository, build the firmware from `test/firmware`:

```sh
idf.py -B build-loopback -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.loopback -D DGX_EXTRA_LOOPBACK=ON build
```

The build adds `sdkconfig.loopback.defaults`, which sets `CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2=y`. Once the jumpers are in place, find the spare board's USB port by its serial number and run:

```sh
idf.py -B build-loopback -p PORT flash monitor
```

The script checks:

- UART: 259 bytes including 0x00 and 0xff, the `on_data` callback, the read timeout, another script running while one waits, destroying the object during a pending read, and reopening the port.
- SPI: a 259-byte full-duplex transfer, read and write, destroying the bus object while a device still exists, and reopening the bus.
- I²C: ACK and NACK on two addresses, write, read, and a transfer with a repeated start. The I²C1 controller answers with a known byte sequence, and its ISR hands over the received data for comparison. The test also covers the bus lifetime and reopening.
- PWM: a 1 kHz frequency and the pulse width at 25 and 75 percent duty, and the output level at 0 and 100 percent. RMT on the input measures high and low times with 1 µs resolution and takes the median of the steady-state pulses. The test also creates the object again on the same channel and timer.
- Servo: 20 ms periods and 1000, 1500 and 2000 µs pulses for 0, 90 and 180 degrees. It uses the same GPIO25 → GPIO26 jumper; no servo is needed to measure the control signal.

The log shows `PASS` or `FAIL` for each set, the measured PWM timings, and `ALL LOOPBACK TESTS PASSED` when every check passes.

An analog ADC measurement needs a known voltage on the input, so it runs separately. The self-test only checks that the constructor rejects an invalid GPIO.

## Wi-Fi

To test scanning, rejection of bad arguments and reopening the station on chips with Wi-Fi, build a separate firmware. The larger application partition in `sdkconfig.wifi.defaults` fits the tests together with the network stack.

```sh
idf.py -B build-wifi -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.wifi -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.wifi.defaults' build
```

Add `sdkconfig.network.defaults` to the list to test HTTP, mDNS and the system clock format. Real HTTP requests and name resolution are covered by the `17_web_rgb` example, and getting the time from an NTP server by `18_ntp_clock`, both in `examples/s3_tutorial`.

In the network self-test, a test TCP client sends a POST with a binary body to the local HTTP server on the ESP32, and a test UDP server answers an SNTP request. The test also covers creating mDNS, publishing a service and reopening mDNS. Over two consecutive runs of the default test, NVS stores check values in the `dgx_persist` namespace and reads them back.

On an ESP32 with two I²C controllers, the network tests and the hardware self-test fit in one firmware. The connections are the same as in the table above.

```sh
idf.py -B build-all -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.all -D DGX_EXTRA_LOOPBACK=ON -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.network.defaults' build
```

With only the GPIO17 → GPIO16 jumper, use `DGX_EXTRA_PAIR_LOOPBACK=ON` instead of `DGX_EXTRA_LOOPBACK=ON`.

## DS18B20

With `sdkconfig.ds18b20.defaults` the test checks the arguments of the constructor. Set `DGX_EXTRA_DS18B20_TEST_PIN` to the GPIO of a line with one or more sensors, and it finds them, measures twenty times by all of them and once by each. When it passes, it prints `DS18B20 hardware checks passed`.

## ESP-NOW

With `sdkconfig.esp_now.defaults` the test checks addresses, peers, a broadcast, a packet nobody confirms, and creating the object again. With `sdkconfig.wifi.defaults` as well, it destroys `wifi_station` and `esp_now` in both orders.

Two boards check the radio. Both run the same firmware: they find each other, exchange 100 packets of 250 bytes at the same time and then encrypted ones. Each prints `ESP-NOW pair checks passed`.

```sh
idf.py -B build-now -D IDF_TARGET=esp32 -D SDKCONFIG=build-now/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.esp_now.defaults" -D DGX_EXTRA_SCRIPT=esp_now_pair -p PORT build flash monitor
```

## Access point

With `sdkconfig.wifi_ap.defaults` the test checks the options of `wifi_ap` and creates it with several addresses; with `sdkconfig.wifi.defaults` and `sdkconfig.esp_now.defaults` as well, it creates and destroys the three users of the radio in different orders. `sdkconfig.udp_socket.defaults` adds the checks of `captive_dns`.

Two boards check it on the air. One is the access point, with a DNS and a web server; start it first. The other joins it, by a wrong password at first, asks for pages by a name that does not exist, and becomes an access point itself while it is connected. They print `POINT CHECKS PASSED` and `CLIENT CHECKS PASSED`.

```sh
defaults="sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.wifi_ap.defaults;sdkconfig.udp_socket.defaults;sdkconfig.network.defaults;sdkconfig.http_client.defaults"
idf.py -B build-point -D IDF_TARGET=esp32s3 -D SDKCONFIG=build-point/sdkconfig -D "SDKCONFIG_DEFAULTS=$defaults" -D DGX_EXTRA_SCRIPT=wifi_ap_point -p PORT build flash monitor
idf.py -B build-client -D IDF_TARGET=esp32s3 -D SDKCONFIG=build-client/sdkconfig -D "SDKCONFIG_DEFAULTS=$defaults" -D DGX_EXTRA_SCRIPT=wifi_ap_client -p PORT build flash monitor
```

## Wi-Fi of the ESP32-P4

`sdkconfig.esp_hosted.defaults` brings in esp_hosted and gives the pins of an ESP32-C6 on the SDIO of an ESP32-P4. Put it last in the list, and the checks of `wifi_station` and `wifi_ap` run there, those between two boards too:

```sh
idf.py -B build-p4 -D IDF_TARGET=esp32p4 -D SDKCONFIG=build-p4/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.wifi_ap.defaults;sdkconfig.esp_hosted.defaults" -p PORT build flash monitor
```

## Restart, watchdog and deep sleep

This firmware restarts the board, lets the watchdog expire and sleeps for two seconds, and after each start checks the reason and the bytes in the RTC memory. It needs a chip that has that memory. The last start prints `Power cycle checks passed`.

```sh
idf.py -B build-power -D IDF_TARGET=esp32 -D SDKCONFIG=build-power/sdkconfig -D DGX_EXTRA_SCRIPT=power_cycle -p PORT build flash monitor
```

## External network

The test network settings live in a file outside the repository. It sets `network_ssid`, `network_password` and, optionally, `network_ntp_server` (default `pool.ntp.org`). Pass its path at build time.

```sh
idf.py -B build-external -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.external -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.network.defaults' -D DGX_EXTRA_WIFI_EXTERNAL_CONFIG=/path/to/wifi.tcl build
```

After connecting and reconnecting to the network, the firmware checks SNTP and prints `NETWORK READY`, the IP address, the `.local` name and port 8080. From a computer on the same network, send GET `/health`, POST `/echo` with binary data, GET `/clock`, and finally GET `/done` to end the test and release resources.

If the computer is on the same subnet over both Ethernet and Wi-Fi, select the Wi-Fi interface explicitly when testing the HTTP server: `curl --interface <interface> http://<ip>:8080/health`.

## MQTT

Add `sdkconfig.mqtt.defaults` to the test firmware configuration. A test broker listens on local TCP port 18883, so no external broker is needed. The self-test covers CONNECT, SUBSCRIBE and UNSUBSCRIBE, QoS 0/1/2 publishing, retain, binary payloads, a fragmented 2048-byte incoming message, TclOO callbacks, a broker refusal, and reconnecting.

## HTTP client

Add `sdkconfig.http_client.defaults` to the test firmware configuration. A local test server checks a POST with a binary body and custom headers, 201/404/302 responses, chunked encoding, HEAD, connection close, size limits, the timeout, and reusing the client after an error.

## I²S

Add `sdkconfig.i2s_tx.defaults`. The test uses BCLK on GPIO4, WS on GPIO18 and DOUT on GPIO17. It plays an embedded PCM resource and stereo data, checks that stopping works while another script keeps running, and checks that the channel is released. The signal on the physical output can be checked separately.

## PWM audio

Add `sdkconfig.pwm_audio.defaults`. The test plays a PCM resource and binary data on GPIO17, with and without interpolation, checks stopping, and checks that resources are shared correctly with the `pwm` class.

## MP3 player

Add `sdkconfig.romfs.defaults` and `sdkconfig.mp3.defaults`. The test plays a second of a 440 Hz tone from a pack on I²S (BCLK on GPIO4, WS on GPIO18, DOUT on GPIO17), through the mixer together with its own sounds, and on PWM on GPIO17. It checks the time a file takes, the errors of `play` and `wait`, stopping, replacing what plays, and destroying the output, the mixer and the player in the middle of a sound, and prints the free memory before and after eight players. Playing over the network is checked on the computer, see `test/linux`.

## USB HID

On an ESP32-S3, add `sdkconfig.usb_hid.defaults`. The constructor, argument and reopen checks do not send keystrokes to the host. Testing report delivery needs a connection to the board's USB OTG port and a separate keyboard script.

## BLE GATT

Add `sdkconfig.ble_gatt.defaults`. The test creates a service with a characteristic and checks a binary value, size limits, starting advertising, and starting it again. Writes from a phone and notifications are tested separately.

With `sdkconfig.ble_client.defaults` as well, the client check runs after it: arguments, one owner of the stack, and a scan.

Two boards check the client against the server. One builds with `-D DGX_EXTRA_BLE_PAIR=server` and `sdkconfig.ble_gatt.defaults` and advertises as `DGX-Pair`; the other builds with `-D DGX_EXTRA_BLE_PAIR=client` and `sdkconfig.ble_client.defaults`, finds it, connects, writes and reads back short and long values and a write without response, subscribes to a counter and takes ten notifications in order, unsubscribes, disconnects and connects again. It prints `ALL BLE CLIENT PAIR TESTS PASSED`.

```sh
idf.py -B build-ble-server -D IDF_TARGET=esp32 -D SDKCONFIG=build-ble-server/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.ble_gatt.defaults" -D DGX_EXTRA_BLE_PAIR=server -p SERVER_PORT build flash
idf.py -B build-ble-client -D IDF_TARGET=esp32 -D SDKCONFIG=build-ble-client/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.ble_client.defaults" -D DGX_EXTRA_BLE_PAIR=client -p CLIENT_PORT build flash monitor
```

## PCNT

Add `sdkconfig.pcnt.defaults`. The test checks channel setup, start, stop, clearing and creating the counter again. Counting external pulses is covered by a separate hardware test.

## RMT TX

Add `sdkconfig.rmt_tx.defaults`. The test validates durations and levels, sends an odd and an even number of pulses, and creates the transmitter again. Measuring the pulses needs an external connection.

With `sdkconfig.rmt_rx.defaults`, the test checks the receive parameter limits, the timeout, destroying a waiting object, and creating the receiver again.

## RS-485

Add `sdkconfig.rs485.defaults`. The test uses UART1 with TX on GPIO17, RX on GPIO16 and RTS on GPIO18. It sends a binary frame and checks that the port is released. Communication over the line and the direction signal are tested with a transceiver.

## Modbus RTU

Add `sdkconfig.modbus_rtu.defaults`. The test uses UART1 with TX on GPIO17, RX on GPIO16 and RTS on GPIO18, with no devices attached. It checks rejection of bad arguments, a busy port, the timeout with no reply, a broadcast write, destroying the object while it waits, and reopening. Communication with a device is tested with an RS-485 transceiver.

## TWAI

Add `sdkconfig.twai.defaults`. The test validates frame identifiers, starts and stops the controller, reads its state and releases it. Frame exchange is tested with a transceiver.

## TCP

Add `sdkconfig.tcp_socket.defaults`. The test opens a server and a client on loopback, sends binary data, and checks EOF and reopening.

With `sdkconfig.udp_socket.defaults`, the test checks binary and empty datagrams, receive buffer overflow, and the timeout on loopback.

## Modbus TCP

Add `sdkconfig.modbus_tcp.defaults`. A Modbus TCP test server written in Tcl with `tcp_socket` answers the client on the loopback address. The test covers reading registers and coils, writes, device exceptions, the timeout, discarding a late reply, and closing the connection.

## WebSocket server

Add `sdkconfig.http_ws.defaults`. A local TCP client checks the handshake, a fragmented binary message, sending from the server, closing the connection, and rejection of a stale connection identifier.

## WebSocket client

Add `sdkconfig.websocket_client.defaults`. The test connects twice to a local WebSocket server, sends binary data, receives a long and an empty message, and checks the wait timeout and closing the connection.

## MCPWM

Add `sdkconfig.mcpwm.defaults`. The test uses GPIO17 and GPIO18. It creates two outputs on a shared timer in up and up-down counting modes, changes the duty cycle, stops, and creates the resources again. Measuring the waveforms is done separately.

## Camera

Add `sdkconfig.camera.defaults`. It turns on PSRAM, and on the ESP32-S3 in the octal mode of the modules with 8 MB. The test runs on the Seeed XIAO ESP32S3 Sense. It checks the constructor's arguments, takes 21 pictures at each of four sizes and reads the size from their headers, prints the time a picture takes, changes quality, brightness, contrast, saturation and exposure, destroys a camera during a capture, and checks that the camera returns its internal RAM.

`camera_web.tcl` shows the camera on a page of the board's own access point, as in the README. Build it with `-D DGX_EXTRA_SCRIPT=camera_web` and with `sdkconfig.wifi_ap.defaults`, `sdkconfig.udp_socket.defaults` and `sdkconfig.network.defaults` besides. Join the network `Camera` with the password `look-at-me` from a phone.

## I²S receive

Add `sdkconfig.i2s_rx.defaults`. The test uses BCLK on GPIO4, WS on GPIO18 and DIN on GPIO16. It checks the frame size for 16- and 32-bit stereo and single-slot reception, the slave-mode timeout with no clock, stopping, and reopening the channel. The PCM content can be checked with an external source.
