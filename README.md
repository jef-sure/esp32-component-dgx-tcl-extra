# DGX Tcl Extra

[Русская версия](README-ru.md)

Peripheral and network command sets for the [DGX Tcl interpreter](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-en.md). Each class can be constructed with TclOO `new` or `create`, inherited from in Tcl, and destroyed with `destroy`.

## Build

Add `jef-sure/dgx-tcl-extra` to the ESP-IDF project and enable `CONFIG_DGX_ENABLE_TCL`. The component needs ESP-IDF 5.4 or later and DGX 0.12.21 or later in the 0.12 series. `dgx_tcl_need()` compiles scripts at build time and `dgx_tcl_init()` adds the sets whose commands the scripts use. The normal DGX `KEEP` rules apply to modules loaded at run time and object names computed by a script.

For a firmware without build-time scripts, `dgx_tcl_extra.h` declares the individual `dgx_tcl_extra_*_init()` functions with which the program adds the sets after `dgx_tcl_init()`.

## Chip information and addressable LEDs

```tcl
set chip [esp info]
puts [dict get $chip chip]
puts [dict get $chip mac]
```

`esp info` returns a dictionary with the chip (`chip`), IDF chip revision (`revision`, major × 100 + minor), core count (`cores`), current CPU frequency (`cpu_mhz`), flash and PSRAM sizes in bytes (`flash_bytes`, `psram_bytes`), total and free internal 8-bit heap (`heap_internal_total`, `heap_internal_free`), free PSRAM (`psram_free`) and factory MAC (`mac`).

Enable `CONFIG_DGX_TCL_EXTRA_LED_STRIP` on a chip with RMT to add the `led_strip` class and its Espressif driver.

```tcl
led_strip create rgb -pin 48 -count 1
rgb set 0 24 0 0
rgb show
rgb clear
rgb destroy
```

The constructor accepts `-pin`, `-count` (1), `-model ws2812|sk6812|ws2811`, `-order grb|rgb|grbw|rgbw` and `-dma` (false; enable on chips supporting RMT DMA). `set index red green blue ?-white value?` changes one pixel and `fill red green blue ?-white value?` changes all pixels in the driver's buffer; components range from 0 to 255. `count` gives the length of the strip. `show` sends the colors to the LEDs, `clear` turns them off, and `destroy` releases the driver. Sending a frame pauses the calling script until the transfer finishes. The strip's buffer is available again when the transfer is complete.

The [ESP32-S3 N16R8 tutorial examples](examples/s3_tutorial/README.md) include the serial console, chip information, RGB colors, a rainbow, a BOOT button, touch, PSRAM, NVS, PWM, a potentiometer, a servo, sound through I²S and PWM, a Wi-Fi scan, a web page, an NTP clock, a USB keyboard and RGB over BLE. [The screen lessons](examples/s3_tutorial_screen/README.md) draw an animation and an analog clock on a round display.

## Touch inputs, persistent settings and memory buffers

Enable `CONFIG_DGX_TCL_EXTRA_TOUCH` on ESP-IDF 5.5 or later for capacitive touch pins on a supported chip. Objects on the same controller share continuous scanning, and `read` returns the latest sensor value. The driver filter is enabled on first- and third-generation sensors. The script can calibrate it against an untouched pad.

```tcl
touch create key -pin 4
after 100
puts [key read]
key destroy
```

`nvs` opens a namespace in the default NVS partition. Its methods `get_int`, `get_string` and `get_bytes` take a key and an optional fallback for a missing key (0 or empty). `set_int`, `set_string`, `set_bytes`, `erase` and `commit` write changes. `-readonly true` opens it for reading only. A binary value containing NUL belongs in `set_bytes`. Errors initializing the partition are returned to the script.

```tcl
nvs create settings -namespace my_app
settings set_int volume 23
settings commit
puts [settings get_int volume 10]
settings destroy
```

`buffer` allocates and zeros a buffer of `-size` bytes (required, at least 1) from `-memory internal` (default) or `psram`. The `size`, `read offset count`, `write offset data`, `fill data ?-offset offset? ?-count count?` and `sum ?-offset offset? ?-count count?` methods operate on bytes. `fill` repeats a byte pattern, and `sum` returns the sum of the unsigned bytes modulo 2³². A count of -1 for `fill` and `sum` means the remaining bytes. The buffer is freed by `destroy` and is independent of the interpreter's allocation limit.

```tcl
buffer create ram -size 4194304 -memory psram
ram fill [binary format H* 1234]
puts [ram sum]
ram destroy
```

## ADC and PWM

```tcl
adc create adc1 -pin 34 -atten 12
puts [adc1 read]
puts [adc1 millivolts]
adc1 destroy

pwm create backlight -pin 21 -frequency 5000 -resolution 10
backlight duty 75
puts [backlight frequency]
backlight stop
backlight destroy
```

`adc` reads an ADC-capable GPIO. `-atten` accepts 0, 2.5, 6 or 12 dB (default 12). `read` returns the raw ADC value and `millivolts` uses IDF calibration (on ESP32, the nominal reference of 1100 mV is used if no eFuse calibration is available). Channels on the same ADC unit share its oneshot driver. A second ADC object on the same channel is refused. A chip whose ADC ESP-IDF does not drive yet, such as the ESP32-H21, has no `adc`.

`pwm` uses LEDC in the low-speed group, with optional `-channel` and `-timer` (automatic by default), `-frequency` in Hz (1000), `-resolution` in bits (10), and initial `-duty` in percent (0). `duty` takes 0–100 percent, `frequency` reads the current frequency, and `stop ?-level bool?` holds the output low or high. Timers with matching settings can serve several channels. If other firmware components use LEDC, use explicitly available channel and timer numbers; the automatic allocator tracks channels and timers managed by this set.

### Servo motors

The [`servo`](tcl/servo.tcl) class is written in Tcl and inherits from `pwm`. It sets the frequency to 50 Hz and resolution to 14 bits. Its `angle degrees` method sets the position from 0 to 180 degrees. Options `-min_us` and `-max_us` set the pulse limits in microseconds (1000 and 2000 by default), while `-pin`, `-channel` and `-timer` are passed to the base class. The initial duty cycle is zero.

```tcl
servo create arm -pin 7 -min_us 1000 -max_us 2000
arm angle 90
arm angle 180
arm stop
arm destroy
```

Compile the class definition into the same Tcl module as the script that uses it. In the application's `CMakeLists.txt`, specify both files after `idf_component_register()`.

```cmake
idf_component_get_property(extra_dir jef-sure__dgx-tcl-extra COMPONENT_DIR)
dgx_tcl_need(app.tcl "${extra_dir}/tcl/servo.tcl")
```

[Lesson 13 for ESP32-S3](examples/s3_tutorial/main/lessons/13_servo.tcl) reads the position of a potentiometer through `adc`.

## I²C and SPI

```tcl
i2c_bus create bus0 -sda 21 -scl 22
if {[bus0 probe 0x44]} {
    i2c_device create sensor -bus bus0 -address 0x44
    sensor write [binary format H* 2400]
    set bytes [sensor read 6]
    sensor destroy
}
bus0 destroy

spi_bus create bus1 -host 2 -mosi 23 -miso 19 -sclk 18
spi_device create flash -bus bus1 -cs 5 -frequency 1000000 -mode 0
set answer [flash transfer [binary format H* 9f000000]]
flash destroy
bus1 destroy
```

| Class | Options and methods |
| --- | --- |
| `i2c_bus` | `-sda`, `-scl`, `-port` (automatic), `-pullup` (true). `probe address ?-timeout ms?` returns whether the slave acknowledges. |
| `i2c_device` | `-bus`, `-address` (7-bit), `-frequency` (100000 Hz). `write data`, `read count`, `transfer data count` (write followed by read with a repeated start), each with an optional `-timeout ms` (100). |
| `spi_bus` | `-host` (2 or 3, depending on chip), `-sclk`, `-mosi`, `-miso` (unused data pin can be -1), `-max_transfer` (4092 bytes). |
| `spi_device` | `-bus`, `-cs` (-1 leaves chip select to the program), `-frequency` (1000000 Hz), `-mode` (0–3). `write data`, `read count` (transmits zero bytes while reading), `transfer data` (full duplex). |

Transfers use Tcl byte values, as produced by `binary format`. Bus objects initialize the ESP-IDF hardware and can serve several device objects. The driver remains allocated until all devices and any outstanding transactions are gone. One worker task services the I²C and SPI requests while at least one bus exists; the script pauses until its transaction finishes. Creating an I²C device while a transaction is running may raise `ESP_ERR_INVALID_STATE`; retry once the transaction ends. The application must allocate the bus and pins to the scripts, or use the bus elsewhere only after the Tcl objects have been released.

## UART

```tcl
uart create serial -port 1 -tx 17 -rx 16 -baud 115200
serial write "hello\r\n"
set response [serial read 64 -timeout 100]
serial destroy
```

`uart` also accepts `-bits` (5–8, default 8), `-parity none|even|odd`, `-stop one|two`, `-rx_buffer` (1024 bytes, larger than the hardware FIFO), and `-notify` (false). `available` returns the number of buffered RX bytes, `read count ?-timeout ms?` reads up to the requested count and returns what has arrived at the deadline (default 0, -1 waits without a deadline); `write data ?-timeout ms?` returns the number queued to the TX FIFO (default 1000, -1 waits without a deadline). `flush` discards buffered input. An unfinished read or write pauses between attempts, allowing other scripts to run. The same port can have one read and one write in progress.

With `-notify true`, a derived class can implement `on_data count`, where `count` is the number of bytes available when the notification was posted. The application supplies a DGX Tcl message ring (`dgx_tcl_ring_init`) for these notifications. A method can read binary data with `my read $count`; the event itself does not consume any bytes.

## Wi-Fi

The `wifi_station` class is enabled with `CONFIG_DGX_TCL_EXTRA_WIFI` on chips with Wi-Fi. A single object manages the station and releases the driver on `destroy`. Use `-attach true` when the application has already initialized the standard station interface `WIFI_STA_DEF`. In that mode the script can scan and read the connection state, while the application manages the connection. Coordinate scanning between the application and script.

```tcl
wifi_station create wifi
foreach {ssid rssi channel auth} [wifi scan] {
    puts [format "%s %d dBm, channel %d, %s" $ssid $rssi $channel $auth]
}
wifi connect -ssid $network_ssid -password $network_password -timeout 15000
puts [wifi ip]
wifi disconnect
wifi destroy
```

`scan ?-hidden bool? ?-limit count?` returns a flat list of four-element groups (SSID, RSSI in dBm, channel and security type), up to 64 networks by default. `connect -ssid name ?-password text? ?-timeout ms?` searches all channels for the network, selects access points by signal strength, and waits for an IPv4 address from DHCP. `connected` checks the connection and address, `ip` returns the address, and `reason` returns the last access-point disconnection reason code for a managed station. `connect` and `disconnect` are available on an owned interface. The driver keeps the password in RAM. Scanning and connecting pause the script while they run on a separate network task. Disconnect before calling `connect` again. A connection timeout raises `ESP_ERR_TIMEOUT`.

## HTTP server and mDNS

`http_server` is enabled with `CONFIG_DGX_TCL_EXTRA_HTTP_SERVER`. It listens on `-port` (80), with a `-max_body` limit (4096 bytes), UDP `-control_port` (32768), and `-request_timeout` (10000 ms) for the script's response. Its `wait ?-timeout ms?` method returns a dictionary with the request `id`, `method`, `path`, URL-encoded `query`, and binary `body`. An expired wait returns an empty value (0 checks immediately, -1 waits indefinitely). Routes are handled in Tcl. The ESP-IDF server task serves requests sequentially.

```tcl
http_server create web -port 80
mdns create discovery -hostname dgx
discovery add_service _http 80
while {1} {
    set req [web wait]
    web respond [dict get $req id] -type text/plain -body {Hello from Tcl}
}
```

`respond id ?-status code? ?-type mime? ?-body data?` completes a request and waits for the send to finish. The defaults are status 200 and type `text/plain`. An expired or already answered request ID raises an error. The script pauses while receiving a request or sending a response.

`mdns` is enabled with `CONFIG_DGX_TCL_EXTRA_MDNS` and uses Espressif's mDNS component. A single object owns the responder, and `-hostname` specifies its name without the `.local` suffix. Its `add_service service port ?-protocol tcp|udp?` and `remove_service service ?-protocol tcp|udp?` methods advertise or remove services such as `_http`. Destroying the object releases its services and the responder. The application must allocate the responder to the script. Both classes use an already configured network interface.

## Wall clock

Enable `CONFIG_DGX_TCL_EXTRA_CLOCK` for `clock seconds` (seconds since the start of 1970) and `clock format seconds ?-format pattern? ?-gmt bool?`, with formats provided by ESP-IDF's `strftime`. `clock timezone zone` sets the system time zone using POSIX TZ syntax. Seconds are limited to the range of Tcl's 32-bit integers.

```tcl
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
sntp create ntp -server pool.ntp.org
ntp wait -timeout 20000
puts [clock format [clock seconds] -format {%Y-%m-%d %H:%M:%S}]
```

An `sntp` object starts the system SNTP client with the specified server. `wait ?-timeout ms?` waits for its first synchronization, for up to 15000 ms by default. `synced` becomes true after synchronization. `destroy` stops the client and the system clock keeps running. One client may be active at a time. Synchronization needs a configured network interface.

## MQTT client

Enable `CONFIG_DGX_TCL_EXTRA_MQTT` to add `mqtt_client`. The client uses an existing network interface and MQTT 3.1.1. ESP-IDF 5.x includes ESP-MQTT, and ESP-IDF 6.x uses the managed `espressif/mqtt` component.

```tcl
mqtt_client create mq -uri mqtt://192.168.1.10:1883 -client_id sensor1
try {
    mq connect
    mq subscribe sensors/temperature -qos 1
    mq publish sensors/status online -qos 1 -retain true
    while {[mq connected]} {
        set event [mq wait -timeout 1000]
        if {$event ne {} && [dict get $event type] eq "message"} {
            puts "[dict get $event topic]: [dict get $event payload]"
        }
    }
} finally {
    mq destroy
}
```

The constructor accepts `-uri` (`mqtt://` or `mqtts://`), `-client_id`, `-username`, `-password`, `-ca` (broker CA in PEM), `-keepalive` (60 seconds), `-reconnect` (true), `-max_message` (16384 bytes for topic and payload together), `-queue` (8 events) and `-notify` (false). With `mqtts://`, the client verifies the broker using the supplied CA or the ESP certificate bundle when enabled. Set the system clock before connecting over TLS.

`connect ?-timeout ms?` (15000) waits for the broker, `connected` returns the connection state, and `disconnect` stops the MQTT task. Automatic reconnection uses a clean MQTT session, so subscribe again after each `connected` event. `subscribe topic ?-qos 0|1|2?`, `unsubscribe topic` and `publish topic payload ?-qos 0|1|2? ?-retain bool?` return the packet ID (0 for QoS 0 publication). Publication sends the bytes through ESP-MQTT. MQTT operations that may block run in the network worker, suspending only the calling script.

`wait ?-timeout ms?` returns the next event dictionary (0 checks immediately, -1 waits indefinitely, an expired wait returns an empty value). All events have `type` and `id`. The `message` event also has `topic`, binary `payload`, `qos`, `retain` and `dup`. `connected` has `session_present`; `subscribed` has the granted `qos` (128 indicates refusal). The `published` event acknowledges QoS 1 or 2 publication, `unsubscribed` acknowledges removal of a subscription, and `disconnected` reports loss or explicit closure. `deleted` reports a QoS 1 or 2 message dropped from the outbox before it was acknowledged. `error` supplies `error_type`, `reason`, `tls_error` and `socket_error`. `lost` counts dropped events, including oversized or incomplete messages and a full receive queue. Incoming fragments are assembled before delivery.

With `-notify true`, a derived class can implement `on_event type` and retrieve the event using `my wait`. The application must provide a Tcl message ring. A full ring can lose notifications while the events remain available in the receive queue.

## HTTP client

Enable `CONFIG_DGX_TCL_EXTRA_HTTP_CLIENT` to add `http_client`. It uses an existing network interface and supports HTTP and HTTPS.

```tcl
http_client create fetch -timeout 5000 -max_body 8192
try {
    set response [fetch request post https://example.com/api \
        -headers {Content-Type application/json} \
        -body {{"temperature":21.5}}]
    puts [dict get $response status]
    puts [dict get $response body]
} finally {
    fetch destroy
}
```

Constructor options are `-timeout` (10000 ms for network operations), `-max_body` (16384 bytes), `-max_headers` (4096 bytes), and `-ca` (server CA in PEM). HTTPS verifies the server using the supplied CA or ESP certificate bundle when enabled. Set the system clock before connecting over TLS.

`request method url ?-body bytes? ?-headers list?` accepts `get`, `post`, `put`, `delete`, `head`, `patch` and `options`. Request headers are alternating names and values. Content length is derived from the binary body. The returned dictionary contains `status` (HTTP status code), `headers` (the response header block as bytes, one CRLF-terminated line per header, preserving repeated names), and `body` (binary bytes). Redirects and HTTP error status codes are returned to the script. Fixed-length, chunked and close-delimited bodies are supported. A response exceeding either configured limit raises `ESP_ERR_INVALID_SIZE`. Network work runs in the network worker, suspending the calling script during the request.

## I²S PCM output

Enable `CONFIG_DGX_TCL_EXTRA_I2S_TX` to add `i2s_tx`. Output is 16-bit stereo in standard Philips I²S format. Mono input is sent to both channels. The input format is unsigned 8-bit or signed little-endian 16-bit PCM, interleaved for stereo.

```tcl
i2s_tx create sound -bclk 7 -ws 8 -dout 9 -rate 16000
sound write [binary format H* 0000ff7f0080] -bits 16 -channels 1
sound play &voice
sound destroy
```

Optional constructor parameters are `-mclk` (-1, the default, outputs no master clock), `-port` (-1 selects a free controller) and `-rate` (16000 Hz, 8000–192000 Hz). `write data ?-bits 8|16? ?-channels 1|2?` returns the number of input frames played. `play` takes a named immutable PCM reference lent by the application. The application embeds a PCM file in flash, defines a static `dgx_tcl_pcm_t` descriptor with data, size, rate, bits and channels, and calls `dgx_tcl_extra_pcm_add(&tcl, "&voice", &descriptor)` after interpreter initialization. The descriptor and data must remain valid during playback. The resource rate must match the configured output rate. `busy` reports an active playback and `stop` cancels it; the waiting `write` or `play` then raises `ESP_ERR_INVALID_STATE`, as it does when the object is destroyed during playback. `i2s_tx` and `pwm_audio` objects share one audio worker, so their playbacks run one after another: a second `play` waits until the first ends. The audio worker converts frames block by block and drains DMA before returning; the calling script suspends during playback.

## PWM audio

Enable `CONFIG_DGX_TCL_EXTRA_PWM_AUDIO` to add `pwm_audio`. A low-speed LEDC channel produces the eight-bit PWM carrier, and a GPTimer interrupt advances the samples. PCM resources are the same immutable references as for I²S.

```tcl
pwm_audio create audio -pin 6
audio play &voice -factor 8 -linear true
audio destroy
```

The constructor takes `-pin`, `-carrier` (250000 Hz), `-channel` and `-timer` (automatic by default). `write data ?-rate hz? ?-bits 8|16? ?-channels 1|2? ?-factor n? ?-linear bool?` defaults to 8000 Hz, unsigned eight-bit mono and eightfold linear interpolation. `play` uses the resource format and accepts the interpolation options. The interpolation factor is 1–8 and the output sample rate, the input rate times the factor, is limited to 64000 Hz and to half the carrier frequency. Stereo input is mixed to mono. Playback uses a bounded internal sample ring; an underrun raises `ESP_ERR_TIMEOUT`. `busy` and `stop` have the same behavior as in I²S. The GPIO carries PWM and requires suitable filtering and amplification for a speaker.

## USB HID keyboard

On USB OTG targets enable `CONFIG_DGX_TCL_EXTRA_USB_HID` and set `CONFIG_TINYUSB_HID_COUNT=1`. `usb_hid_keyboard` owns the TinyUSB device stack and presents one boot keyboard interface.

```tcl
usb_hid_keyboard create keyboard
keyboard tap 4
keyboard text "Hello\n"
keyboard destroy
```

`ready` checks whether a report can be sent. `report keys ?-modifiers mask? ?-timeout ms?` sends up to six HID usage codes, with the modifier bitmask from the USB HID keyboard specification. `tap key` sends a press and release; `release` sends an empty report. `text` converts ASCII characters using the US keyboard layout. Reports wait cooperatively for the host, with a default timeout of 1000 ms (10000 ms for text). The timeout of `text` covers the whole string; each character takes two reports at the 10 ms polling interval, so pass a longer `-timeout` for text over a few hundred characters. Only one keyboard object can own the device.

## BLE GATT server

Enable `CONFIG_DGX_TCL_EXTRA_BLE_GATT`, `CONFIG_BT_ENABLED` and `CONFIG_BT_NIMBLE_ENABLED` on a BLE-capable target. Create the GATT services and characteristics before starting advertisements.

```tcl
ble_server create radio -device_name DGX
ble_service create service -server radio -uuid 12345678-1234-5678-1234-56789abcdef0
ble_characteristic create value -service service \
    -uuid 12345678-1234-5678-1234-56789abcdef1 -notify true -max_size 3
value set [binary format H* ff0000]
radio start
```

`ble_server start ?-timeout ms?` (5000) waits for advertising, `stop` stops the host, `advertising` and `connected` report state. Advertising resumes after disconnection. One server owns the NimBLE host. Leave enough internal RAM for `start`: when its allocations fail, the Bluetooth controller and NimBLE initialization of ESP-IDF 5.5 and 6.1 can halt the chip instead of returning an error. A characteristic accepts `-read`, `-write`, `-notify`, `-events`, `-max_size` (1 to 512 bytes, 512 by default) and an initial binary `-value`; it is readable, writable or both, `-notify` needs `-read` and `-events` needs `-write`. `get` and `set` read and replace its bytes, `notify` requests notification to subscribed clients. With `-events true` and a Tcl message ring, a derived class can implement `on_write count` and read the current value with `my get`. Services and characteristics are registered when the server starts; stop the server before adding new ones. The attributes use the ordinary unencrypted GATT read/write permissions.

## Pulse counter

Enable `CONFIG_DGX_TCL_EXTRA_PCNT` on chips with PCNT. `pcnt create counter ?-low n? ?-high n? ?-accumulate bool? ?-filter ns?` creates a counter with limits -30000 and 30000 and accumulation across those limits enabled by default. `channel -edge pin ?-level pin? ?-positive hold|increase|decrease? ?-negative ...? ?-level_high keep|inverse|hold? ?-level_low ...?` configures one hardware channel. Add channels before `start`; `stop` disables counting, `count` reads the value and `clear` resets it. Two channels with opposite edge and level actions can decode a quadrature encoder.

## RMT pulse transmitter

Enable `CONFIG_DGX_TCL_EXTRA_RMT_TX`. `rmt_tx create tx -pin 17 ?-resolution hz? ?-invert bool? ?-idle bool?` creates a transmitter with a default resolution of 1 MHz. `send pulses ?-timeout ms?` takes a flat list of duration-in-ticks and level (0 or 1) pairs; durations are 1–32767. It waits cooperatively for transmission and returns the pulse count; `-timeout` is 1000 ms by default, -1 waits indefinitely, 0 is refused. `busy` reports an outstanding transmission.

Enable `CONFIG_DGX_TCL_EXTRA_RMT_RX` for `rmt_rx create rx -pin 16 ?-resolution hz? ?-invert bool? ?-symbols count?` (1 MHz and 256 symbols by default). `receive ?-min_ns ns? ?-max_ns ns? ?-timeout ms?` waits for a complete pulse sequence, returning duration-in-ticks and level pairs, or an empty list on timeout. Each symbol holds two pulses, and the receiver ends a frame with a zero duration that takes room too, so `-symbols n` holds up to 2n − 1 pulses; a longer sequence raises `ESP_ERR_INVALID_SIZE`. A timeout of -1 waits indefinitely. `-max_ns`, the silence that ends a frame (20 ms by default), must fit the receiver's idle counter: at most 65535 ticks on ESP32 and ESP32-S2 and 32767 on later chips, so with the default a resolution above about 3.2 MHz on ESP32 and ESP32-S2, or 1.6 MHz on later chips, needs a lower `-max_ns`. `busy` reports an active reception. On ESP32 and ESP32-S2 the receiver keeps the whole frame in RMT memory: every 64 symbols of `-symbols` take the memory of one RMT channel (8 channels on ESP32, 4 on ESP32-S2), so `-symbols 64` leaves the other channels free. Chips with ping-pong reception use one block for any `-symbols`.

## RS-485

Enable `CONFIG_DGX_TCL_EXTRA_RS485` for `uart_rs485 create bus -port 1 -tx 17 -rx 16 -rts 18 -baud 115200`. The class uses the UART half-duplex mode and automatically drives the transceiver direction through RTS. Optional serial settings include `-bits`, `-parity`, `-stop`, `-rx_buffer`, `-tx_buffer` and `-invert_rts`. `write data ?-timeout ms?` sends a binary frame and waits for physical transmission to finish, including direction release. A timeout is reported after the frame drains. `read count ?-timeout ms?` returns up to the requested bytes, `available` returns the receive count and `flush` clears the receive buffer. Access the wire through an RS-485 transceiver.

## Modbus RTU client

Enable `CONFIG_DGX_TCL_EXTRA_MODBUS_RTU` for `modbus_rtu_client`, a Modbus RTU client (master) on an RS-485 line. The constructor takes the line settings of `uart_rs485` with fixed 512-byte driver buffers: `-port`, `-tx`, `-rx` and `-rts` are required, and `-baud` (19200), `-bits` (8), `-parity` (`even`), `-stop` (`one`) and `-invert_rts` are optional. The class owns the UART; another class cannot open the same port.

```tcl
modbus_rtu_client create meter -port 1 -tx 17 -rx 16 -rts 18 -baud 9600
set power [meter read_input_registers 1 12 2]
meter write_register 3 100 1500
meter destroy
```

Every request names the server's unit address (1-247) and waits cooperatively for the answer, 1000 ms by default (`-timeout ms`, -1 waits indefinitely, 0 is refused).

- `read_coils unit address count` and `read_discrete_inputs` return a list of 0 and 1, up to 2000 values.
- `read_holding_registers unit address count` and `read_input_registers` return a list of registers from 0 to 65535, up to 125 values.
- `write_coil unit address bool` and `write_register unit address value` write one value; a register takes -32768 to 65535 and keeps its low 16 bits.
- `write_coils unit address list` and `write_registers unit address list` write up to 1968 coils or 123 registers.
- `request unit function data` sends any other function with its binary request data and returns the data of the response without the function code.
- `busy` reports a request in progress. One request runs at a time: another raises `ESP_ERR_INVALID_STATE`.

Unit 0 broadcasts a write, or a `request`, to all servers: nothing answers, the command returns once the frame is sent, and the next request waits `-turnaround` ms (100) after the broadcast. The timeout of a request runs from the start of its transmission, so that wait does not count against it. Requests keep the 3.5-character silence between frames. A server's exception raises an error with `-errorcode {MODBUS name code}`, for example `MODBUS ILLEGAL_DATA_ADDRESS 2`. A missing answer raises `ESP_ERR_TIMEOUT`, a corrupted frame `ESP_ERR_INVALID_CRC`, a response that does not match the request `ESP_ERR_INVALID_RESPONSE`, and an answer to `request` longer than a Modbus frame `ESP_ERR_INVALID_SIZE`. After a timeout the line stays quiet for `-turnaround` ms, and an answer that arrives within that time is discarded before the next request. RTU frames carry no transaction number, so an answer later than that can be taken for the answer to the next request when it has the same unit, function and length; set `-turnaround` to at least the longest delay of the slowest server. The length of an answer to `request` with a function other than the eight above is found from the silence after it, about 12 character times plus 2 ms. The answer is read by polling the receive buffer from the waiting script, so other scripts and peripheral classes keep running.

## TWAI (classic CAN)

Enable `CONFIG_DGX_TCL_EXTRA_TWAI`. `twai create can -tx 21 -rx 22 ?-port n? ?-baud rate? ?-mode normal|noack|listen?` creates a CAN 2.0 controller. The class uses the classic TWAI driver and is not available on chips with a CAN FD controller, such as ESP32-C5. Supported bit rates are 50000, 100000, 125000, 250000, 500000 (default) and 1000000. `-tx_queue` and `-rx_queue` set the driver queue lengths (8 frames each). `start`, `stop` and `recover` control the controller and `status` returns a dictionary with `state`, the queued frame counts `tx_pending` and `rx_pending`, and the error counters `tx_errors` and `rx_errors`. `send id data ?-extended bool? ?-remote bool? ?-dlc n? ?-timeout ms?` queues a frame (up to 8 bytes); `receive` returns a dictionary with `id`, `extended`, `remote`, `dlc`, `data` or an empty result on timeout. `destroy` waits up to 100 ms for a recovery in progress to finish; if the bus keeps the controller from recovering, the controller stays reserved until restart. A suitable CAN transceiver is required.

## TCP sockets

Enable `CONFIG_DGX_TCL_EXTRA_TCP_SOCKET`. `tcp_socket create sock ?-family ipv4|ipv6?` creates a reusable socket. `connect host port ?-timeout ms?` resolves the host and connects; `listen ?-address address? ?-port port? ?-backlog n?` binds and listens (port 0 selects a free port). `accept client ?-timeout ms?` creates a connected socket. `local` and `peer` return address/port dictionaries. `read count` and `write data` accept `-timeout` and transfer binary bytes, returning a partial result on timeout. `eof` reports a peer closure; `close` releases the descriptor and permits reconnecting.

Enable `CONFIG_DGX_TCL_EXTRA_UDP_SOCKET` for `udp_socket create sock ?-family ipv4|ipv6? ?-address address? ?-port port? ?-broadcast bool?`. The socket binds immediately; `local` returns the address and port. `send host port data ?-timeout ms?` sends one datagram and returns its size. `receive ?-max_size n? ?-timeout ms?` returns address, port and binary data as a dictionary. An empty datagram is a valid dictionary with empty data, while an expired wait produces an empty result. A truncated datagram raises `ESP_ERR_INVALID_SIZE`.

## Modbus TCP client

Enable `CONFIG_DGX_TCL_EXTRA_MODBUS_TCP` for `modbus_tcp_client`, a Modbus TCP client (master). `modbus_tcp_client create plc ?-family ipv4|ipv6?` creates it unconnected. `connect host ?-port 502? ?-timeout ms?` resolves the host and connects in the network worker (5000 ms by default), `close` drops the connection and `connected` reports it.

```tcl
modbus_tcp_client create plc
plc connect 192.168.1.20
set levels [plc read_holding_registers 1 0 4]
plc write_coil 1 8 true
plc destroy
```

The requests are those of `modbus_rtu_client`: `read_coils`, `read_discrete_inputs`, `read_holding_registers`, `read_input_registers`, `write_coil`, `write_register`, `write_coils`, `write_registers`, `request` and `busy`, with the same limits, results and errors. The unit identifier takes 0 to 255; gateways use it to reach a serial device, and a server addressed directly usually accepts 1 or 255. Every request is answered on TCP, unit 0 included. An answer that arrives after its request timed out is recognized by its transaction number and dropped. When the server closes the connection, the request raises `ESP_ERR_INVALID_STATE` (`ESP_FAIL` for a reset or another socket error) and `connected` becomes false; call `connect` again to continue. A request cut off in the middle of sending by its timeout also closes the connection.

## Errors

Invalid options and argument types that are known at compile time are checked by `dgx_tclc`. Runtime errors, including errors from ESP-IDF drivers, propagate through the normal Tcl exception mechanism.

```tcl
try {
    adc create adc1 -pin -1
} trap {ESP_ERR ESP_ERR_INVALID_ARG} {message options} {
    puts $message
}
```

The component's test firmware in `test/firmware` builds against a local checkout of DGX beside this repository, with the sets each configuration turns on. Without jumpers it checks constructor arguments, memory, NVS and the network protocols against local peers; with GPIO16-17 and GPIO18-19 connected on an ESP32 it exchanges data on the buses. [test/firmware/README.md](test/firmware/README.md) lists the configurations.

### WebSocket server

Enable `CONFIG_DGX_TCL_EXTRA_HTTP_WS` and create `http_server` with `-ws_path /ws` to accept WebSocket connections at that path. `-ws_queue` bounds the number of pending events (8 by default); `-max_body` also limits the size of an assembled incoming message and of a message passed to `ws_send`. `ws_wait ?-timeout ms?` returns a dictionary with `event` (`open`, `message`, or `close`) and `client`. Message events include `type` (`text` or `binary`) and `data`. `ws_send client data ?-type text|binary?` pushes a message to the identified connection. A plain GET of the path without the upgrade gets 400 and opens no session. A text message that is not valid UTF-8 closes its connection. `ws_clients` lists active connection identifiers and `ws_lost` counts events dropped when the queue or memory is exhausted. Respond to pending HTTP requests before sending WebSocket messages.

## WebSocket client

Enable `CONFIG_DGX_TCL_EXTRA_WEBSOCKET_CLIENT`. `websocket_client create ws -uri ws://host/path ?-ca pem? ?-max_message bytes? ?-queue n? ?-timeout ms?` creates a client with a bounded message queue (8 events, 4096 bytes per message by default). For `wss://`, provide a trusted CA or enable the ESP-IDF certificate bundle. `connect` establishes the connection, `connected` reports its state, `disconnect` closes it, and `send data ?-type text|binary?` sends a complete message. The receiving task assembles fragmented messages and answers ping frames. `wait ?-timeout ms?` returns an event dictionary whose `event` is `open`, `close`, `message` with `type` (`text` or `binary`) and `data`, or `error` with `code`. The constructor's `-timeout` (10000 ms) bounds the connection and each send. `lost` counts dropped events. Reconnect explicitly with `connect` after closure.

## MCPWM

Enable `CONFIG_DGX_TCL_EXTRA_MCPWM`. `mcpwm create motor -pin 17 ?-pin_b 18? ?-group n? ?-frequency hz? ?-resolution hz? ?-center bool? ?-duty percent? ?-duty_b percent?` allocates a timer and one or two independently controlled outputs sharing its period. The default frequency is 1000 Hz and the counter resolution is 1 MHz. `-center` selects symmetric up/down counting. Outputs start low. `start` and `stop` enable the waveforms or hold both outputs low; `duty percent ?-output a|b?` sets a duty from 0 to 100. `frequency` returns the nominal frequency calculated from the configured counter resolution and period, and `running` reports whether the timer has been started.

## I²S capture

Enable `CONFIG_DGX_TCL_EXTRA_I2S_RX`. `i2s_rx create mic -bclk 21 -ws 22 -din 16 ?-mclk pin? ?-port n? ?-rate hz? ?-bits 16|32? ?-slot stereo|left|right? ?-role master|slave?` configures standard Philips I²S (16 kHz, stereo 16-bit, master by default). For microphones with 24-bit values in 32-bit slots, use `-bits 32` and the appropriate slot. `read frames ?-timeout ms?` captures PCM in the receiver's own task and returns whole frames as signed little-endian samples, interleaved for stereo. On timeout it returns the frames already received. `-1` waits indefinitely and `0` returns an empty value at once without starting capture. `busy` reports an outstanding capture and `stop` cancels it. Receivers do not wait for each other or for playback.
