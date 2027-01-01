# Changes

## 0.3.0 - 2027-01-01

Options that are off by default are now flags, so scripts that wrote `-notify true` have to be changed. DGX 0.13.7 is
needed, as before.

Changed:

- `-notify`, `-events`, `-indicate`, `-dma`, `-center`, `-invert`, `-invert_rts`, `-retain`, `-readonly`, `-extended`,
  `-remote`, `-broadcast`, `-attach` and `-hidden` are written without a value, like the flags of DGX:
  `uart create u -port 1 -notify`. A value computed by the script goes after `-options`: `-options -retain $keep`. The
  old form, `-notify true`, is an error.

Added:

- `wifi_ap` (`CONFIG_DGX_TCL_EXTRA_WIFI_AP`): the chip as a Wi-Fi access point with a DHCP server, alone or beside
  `wifi_station` and `esp_now`, with callbacks when a client joins or leaves.
- `captive_dns`, a class in Tcl (`tcl/captive_dns.tcl`): a phone that joins the access point is offered the page of the
  board.
- `wifi_station` and `wifi_ap` on the ESP32-P4, through the second chip of its board and Espressif's esp_hosted. ESP-IDF
  5.5 or later is needed for that.
- `mp3_player` (`CONFIG_DGX_TCL_EXTRA_MP3`): MP3 files of a pack and internet radio over HTTP and HTTPS, through
  `i2s_tx`, `pwm_audio` or a `mixer`, where it sounds together with music and sounds of the synthesizer.
- `es8311`, a class in Tcl (`tcl/es8311.tcl`): sets up the ES8311 codec that many boards have between I2S and the
  speaker.
- `camera` (`CONFIG_DGX_TCL_EXTRA_CAMERA`): JPEG pictures from a camera on the parallel port of an ESP32, ESP32-S2 or
  ESP32-S3 with PSRAM.
- `esp firmware`: the name, the version and the build time of the firmware, and the version of ESP-IDF.

Deprecated:

- `-gmt` of the `clock` commands: use `-timezone GMT`. It works until version 1.0, and its first use writes a warning to
  the log.

Fixed:

- `play` or `write` of an output, or a new `mixer` on it, right after a `mixer` that was still sounding was destroyed no
  longer fails with `ESP_ERR_INVALID_STATE`.
- `pwm_audio` builds on ESP-IDF 6.0.

## 0.2.3 - 2027-01-01

`clock` counts past 2038. This version needs DGX 0.13.7.

Added:

- `clock tm seconds` gives the date and time as a structure of numbers, the `struct tm` of C with the names of its
  members without `tm_`: `$t(hour)`, `$t(min)`, `$t(mday)`.
- `clock milliseconds` and `clock microseconds`.
- The option `-timezone zone` of `clock tm`, `format`, `scan` and `add` gives one call a time zone of its own, a POSIX TZ
  string as `clock timezone` takes, and leaves the zone of the program as it is.

Changed:

- The seconds of `clock` are an `int64_t`, so times after 19 January 2038 work. All its commands take the years 0000 to
  9999.
- With `-gmt 1`, `%Z` in `clock format` gives `GMT`, and `%z` and `%s` follow UTC, not the time zone of the program.

## 0.2.2 - 2026-12-27

Added:

- `clock scan text -format pattern ?-gmt bool?` reads a date and time from text, the reverse of `clock format`: in the
  local time zone, in UTC, or with the offset the text gives, as in `2026-12-27T14:30:00+01:00`.
- `clock add seconds ?count unit ...?` moves a time by seconds, minutes, hours, days, weeks, months and years. From days
  on the time of day stays when the clocks are moved, and a month after 31 January is the last day of February.

## 0.2.1 - 2026-12-27

Added:

- `json`: `get`, `items`, `type` and `exists` read a value of a JSON text by its path, `object`, `array` and `value` write
  JSON with the types the script names. The bytes of an HTTP answer or an MQTT message are read as UTF-8, and a number too
  long for Tcl keeps all its digits.
- `esp restart`, `esp reset_reason`, `esp deep_sleep` with a time and pins to wake the chip, `esp wakeup`, and
  `esp watchdog`, which restarts the chip when the scripts stop calling it. `esp rtc_write` and `esp rtc_read` keep up to
  256 bytes through sleep and restarts (`CONFIG_DGX_TCL_EXTRA_RTC_BYTES`).
- `crypto`: SHA-256, HMAC-SHA-256, a comparison that takes the same time whatever differs, and random bytes.
- `ds18b20` (`CONFIG_DGX_TCL_EXTRA_DS18B20`): DS18B20 thermometers on a 1-Wire line. Only the script that called waits
  for a measurement, and one measurement serves all the sensors of the line.
- `esp_now` (`CONFIG_DGX_TCL_EXTRA_ESP_NOW`): packets between chips without an access point, plain and encrypted, beside
  `wifi_station` too.
- On the `linux` target `ds18b20` reads the temperatures the variable `DGX_DS18B20` gives, and programs with the same
  `DGX_ESP_NOW` hear each other by `esp_now`.

## 0.2.0 - 2026-12-25

DGX 0.13 is needed. It renames most of its drawing commands: `dgx text` is now `dgx text draw`, `dgx copy` is
`dgx vscreen copy`. Scripts that draw have to be changed with it; the commands of this component keep their names.

Changed:

- `stop` of `i2s_rx` no longer makes the waiting `read` fail: `read` returns the frames recorded before the stop.
- `http_server ws_send` sends its message also while an HTTP request waits for its answer. It failed with
  `ESP_ERR_INVALID_STATE` before.
- Lessons 12 and 18 of `examples/s3_tutorial_screen` use the names of DGX 0.13, with boards 0.2.11 and board-setup 0.2.
- The sound lessons of `examples/s3_tutorial`: lesson 14 plays a tune written as notes through `mixer`, with a bell over
  it on BOOT, and lesson 15 a WAV file of a pack of files, which `idf.py res-flash` replaces without the program.
- The manifest has tags and the links to the documentation and the issues, for the search of the registry.

Fixed:

- `http_server ws_send` called while the body of an HTTP request was arriving waited until that request ran out of
  time, for the script could not answer it meanwhile.
- When a connection broke in the middle of `read` of `tcp_socket`, the bytes already received were lost, and `write` did
  not tell how many had gone. They return them and their number now, and the next call raises the error.

## 0.1.1 - 2026-12-24

Added:

- The `linux` target of ESP-IDF, the program on the computer: `uart`, `uart_rs485` and `modbus_rtu_client` over the
  serial port the environment variable `DGX_UART<n>` names, a USB adapter or a pseudo-terminal;
  `http_server`, `http_client`, `websocket_client`, `mqtt_client`, `tcp_socket`, `udp_socket` and `modbus_tcp_client`
  over the network of the computer; `wifi_station`, which takes that network for the Wi-Fi one; `i2s_tx` and
  `pwm_audio`, which sound through its audio device; and `nvs`, `buffer`, `clock` and `sntp`. The other sets behave as
  on a board with nothing connected to its pins: arguments are checked, outputs are accepted, inputs give silence.
  Before, the component was empty on this target and a script that called any of its commands did not compile.
- `mixer` and `sounds` (`CONFIG_DGX_TCL_EXTRA_SYNTH`): recorded sounds and songs written as notes, of
  [jef-sure/fm-synthesizer](https://github.com/jef-sure/esp32-component-fm-synthesizer), several sounds at once over a
  song, through an `i2s_tx` or a `pwm_audio`. The program lends the sounds built into it with
  `dgx_tcl_extra_sounds_add()`; they may also lie in a pack of files.
- `play` of `i2s_tx` and `pwm_audio` takes a WAV file of a pack of files that the program lends to the scripts:
  `sound play &res sounds/bell.wav`.
- `http_server respond` sends a file of a pack, `-pack &res -file www/index.html`, with the type by its name. An empty
  `-type`, the default now, is `text/plain` for a `-body` as before.

Changed:

- DGX 0.12.24 or a later 0.12 is needed, for the packs of files.

Fixed:

- `i2s_tx create` and `i2s_rx create` without `-port`, or with `-port -1`, failed with `ESP_ERR_INVALID_ARG` on
  ESP-IDF 5. They take the first free controller, as the reference says. With 0.1.0, name one: `-port 0`.
- `http_server`: the answer to a HEAD request carried the body given to `respond`, which a client of a persistent
  connection takes for the start of the next answer. It is now the head alone, with the `Content-Length` of that body.

## 0.1.0 - 2026-12-21

The first release: peripherals and network protocols of ESP32 chips as commands and classes of the Tcl interpreter of
DGX 0.12.21 or a later 0.12, for ESP-IDF 5.4 or later. Chip information, NVS, buffers, ADC on chips that have one, PWM,
I2C, SPI and UART are always there; every other set is turned on in menuconfig and is built only when it is on. Of the
sets built, `dgx_tcl_init()` adds those that the scripts compiled by `dgx_tcl_need()` call. A command that waits for
hardware or for the network suspends its script only: other scripts and the program go on, and work that blocks runs in
a task of the component.

- Peripherals: `adc`, `pwm` with the Tcl class `servo` derived from it, `i2c_bus` and `i2c_device`, `spi_bus` and
  `spi_device`, `uart`, `uart_rs485`, `led_strip`, `touch`, `pcnt`, `rmt_tx`, `rmt_rx`, `mcpwm`, `twai`; sound out of
  `i2s_tx` and `pwm_audio`, which play PCM given as bytes or kept in flash and lent by the program, and sound in by
  `i2s_rx`; `usb_hid_keyboard` on chips with USB OTG; over BLE with NimBLE, a GATT server of `ble_server`, `ble_service`
  and `ble_characteristic` and a GATT client, `ble_client`, which scans, connects, reads, writes and takes
  notifications.
- Memory and the chip: `nvs`, `buffer` in internal RAM or PSRAM, `esp info`.
- Network: `wifi_station`, `http_server` with WebSocket endpoints, `http_client`, `websocket_client`, `mqtt_client`,
  `tcp_socket`, `udp_socket`, `mdns`, `sntp`, `clock`, and the Modbus clients `modbus_rtu_client` and
  `modbus_tcp_client`.
- Binary data passes whole, NUL bytes and invalid UTF-8 included. Errors of ESP-IDF raise Tcl errors with `-errorcode
  {ESP_ERR <name> <number>}`, Modbus exceptions `{MODBUS <name> <code>}`. Every option, default, result and error is
  listed in `docs/reference-en.md` and `docs/reference-ru.md`, which a check of the CI keeps in step with the command
  files.
- Network work runs in three tasks of 8 KB taking one queue, so an operation waiting for a slow peer holds up the
  others only when three wait at once; each I2S receiver reads in a task of its own.
- Examples: `examples/s3_tutorial`, lessons for the ESP32-S3 N16R8 (messages, the chip, the RGB LED, a button, touch,
  PSRAM, NVS, PWM, a potentiometer, a servo, sound through I2S and through PWM, a Wi-Fi scan, a web page, an NTP
  clock, a USB keyboard and RGB over BLE), and `examples/s3_tutorial_screen`, an animation and an analog clock on a
  round display set up by jef-sure/boards, with Wi-Fi from a phone and the time by jef-sure/board-setup.
- Built with ESP-IDF 5.4, 5.5 and 6.1 by the CI of the repository for the chips it lists under each, with every command
  set the chip has turned on. Tried on an ESP32 with GPIO16-17 and GPIO18-19 connected (UART at 9600 to 921600 baud, SPI
  modes 0-3, I2C between its two controllers, PWM and servo pulses, WS2812 data read back by RMT, PCNT counting RMT
  pulses across its limits, a Modbus RTU server written in Tcl over the two wires, an I2S receiver independent of
  another, touch, NVS after a reset), on the local network (HTTP, mDNS, SNTP, MQTT, TCP, UDP, WebSocket, Modbus TCP,
  HTTPS and wss:// to public servers), over BLE from a computer and between two ESP32 boards, a server and a client, as
  a USB keyboard, and with the sound of the amplifier of a Guition JC3248W535.