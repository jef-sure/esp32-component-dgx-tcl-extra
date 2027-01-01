# DGX Tcl Extra

[Русская версия](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README-ru.md)

ESP32 peripherals and network protocols for the [Tcl interpreter of DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-en.md): ADC, PWM, I²C and SPI buses, UART, sound, Wi-Fi, HTTP, MQTT, Modbus, BLE and more, as TclOO classes. The interpreter itself is part of DGX; this component adds command sets to it.

A script on a microcontroller waits a lot: for a sensor on a bus, for a frame to leave the wire, for a packet from the network. The task that runs the interpreter usually has other work too, such as the screen, the buttons and other scripts, so it cannot block. When a command of this component has to wait, it pauses only the script that called it and returns control to the owner task. The blocking work runs in tasks of the component, and when it is done the script resumes where it stopped. To the script it looks like an ordinary call: `set bytes [sensor read 6]`.

```tcl
i2c_bus create bus0 -sda 21 -scl 22
i2c_device create sensor -bus bus0 -address 0x44
sensor write [binary format H* 2400]
set bytes [sensor read 6]
```

Scripts run faster than in Lua 5.5.1 on average. By the geometric mean of fourteen programs written in both languages, a Tcl program takes 64% of the time of the Lua one on an ESP32, 66% on an ESP32-S3 and 54% on an ESP32-P4. Tcl is ahead most where one `vector` command computes a whole array of numbers; in some of the other programs, such as sorting with a heap, Lua is faster. The programs, the time of each and the memory they take are in [Tcl beside Lua](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md#tcl-beside-lua) of DGX.

## Quick start

The component is in the [Espressif component registry](https://components.espressif.com/components/jef-sure/dgx-tcl-extra). It needs ESP-IDF 5.4 or later and DGX 0.13.7 or later, which the component manager brings in. A project from scratch where a script fades an LED in and out:

```sh
idf.py create-project fade && cd fade
idf.py add-dependency "jef-sure/dgx-tcl-extra^0.2.0"
echo "CONFIG_DGX_ENABLE_TCL=y" > sdkconfig.defaults
```

The script goes in `main/fade.tcl`:

```tcl
# an LED on GPIO2 through a resistor: brighter, then dimmer, over and over
puts "Tcl on [dict get [esp info] chip]"
pwm create led -pin 2
while 1 {
    for {set duty 0} {$duty <= 100} {incr duty 2} {led duty $duty; after 20}
    for {set duty 100} {$duty >= 0} {incr duty -2} {led duty $duty; after 20}
}
```

`main/CMakeLists.txt` compiles it at build time and embeds it in the firmware:

```cmake
idf_component_register(SRCS "fade.c")
dgx_tcl_need(fade.tcl)
```

`main/fade.c` starts the interpreter and lets the script run:

```c
#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024);
    static dgx_tcl_t tcl;
    static dgx_tcl_unit_t fade;

    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    if (dgx_tcl_load(&tcl, dgx_asset_fade, dgx_asset_fade_size, &fade) != DGX_TCL_OK) return;
    if (dgx_tcl_start(&tcl, &fade, 0) != DGX_TCL_OK) return;
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}
```

```sh
idf.py set-target esp32
idf.py build flash monitor
```

The monitor shows `Tcl on esp32`. While the script waits in `after`, the `app_main` task is free: in `dgx_tcl_step_wait` it runs the scripts' steps when they are due. How to embed several scripts and give them a console and commands of your own in C is told in [the first steps with Tcl in DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-start-en.md).

## Building

Each command set has its own option in menuconfig, under "DGX Tcl Modules", and is built only when enabled. With no options set, the firmware has the `esp` commands (chip and firmware information, sleep, watchdog), `crypto`, `json`, NVS, buffers, ADC, PWM with the servo class, I²C, SPI and UART. Everything else, from addressable LEDs to BLE, is enabled by a `CONFIG_DGX_TCL_EXTRA_*` option named at the start of its section below. A set that needs a peripheral the chip lacks does not appear in the menu.

Some sets need other components: the LEDs need `led_strip`, the camera `esp32-camera`, mDNS needs `mdns`, the USB keyboard `esp_tinyusb`, the mixer `jef-sure/fm-synthesizer`, the MP3 player `esphome/micro-mp3`, and MQTT on ESP-IDF 6 needs `mqtt`, which moved out of the SDK there. There is no need to add them by hand. In this component's manifest each of these dependencies has a condition on the option of its set, and the component manager adds it only when the set is enabled. The manager of ESP-IDF 5.4 cannot read options in such conditions yet, so on 5.4 these components are always added, even when the set is off.

Scripts are compiled at build time by the CMake function `dgx_tcl_need()` of DGX; how to embed a script in the firmware and run it from `main.c` is told in [the first steps with Tcl in DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-start-en.md). The compiler sees which commands the scripts call, and `dgx_tcl_init()` adds only those sets to the interpreter. The usual DGX `KEEP` rules apply to modules loaded at run time and to command and object names a script computes. If no scripts are compiled into the firmware, the program adds the sets it needs itself after `dgx_tcl_init()`, with the `dgx_tcl_extra_*_init()` functions from `dgx_tcl_extra.h`.

This README tells how the component works and how to use it. Every option, default, return value and error of each method is listed in the [API reference](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/docs/reference-en.md).

## On the computer

The `linux` target of ESP-IDF, 5.5 or later here, builds the program for the computer, with the display in [a window of DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-en.md). The whole component is built there, and a script calls it as on a board. The serial port, the network and the sound are real:

- `uart`, `uart_rs485` and `modbus_rtu_client`, over a serial port of the computer;
- `http_server`, `http_client`, `websocket_client`, `mqtt_client`, `tcp_socket`, `udp_socket` and `modbus_tcp_client`, over the network of the computer;
- `wifi_station` and `wifi_ap`, with the network of the computer in place of a Wi-Fi one;
- `i2s_tx`, `pwm_audio`, and the `mixer` and the `mp3_player` that play through them, through its default audio device;
- `nvs`, `buffer`, `json`, `crypto`, `clock` and `sntp`. The computer keeps its own time, so `sntp` asks no server and is synchronized at once.

The other sets behave as on a board with nothing connected to its pins. They check their arguments and raise the same errors as on a chip, and when an object is created the log tells what it is not connected to:

- `pwm`, `servo`, `mcpwm`, `led_strip`, `rmt_tx` and the writes of `spi_device` accept everything, and nothing comes of it;
- `adc` reads 0, `touch` 1000, `pcnt` counts 0 and `spi_device` receives zeros; `i2c_bus` finds no devices;
- `rmt_rx` and `twai` receive nothing and wait for their timeout; `i2s_rx` records silence;
- `ble_client` finds nobody, nobody connects to `ble_server`, and `usb_hid_keyboard` is never ready;
- `mdns` does not announce the name;
- `ds18b20` finds the sensors whose temperatures the variable `DGX_DS18B20` gives, `"21.5 -10.125"` for two, and none without it;
- `esp_now` is heard by the programs of the computer that have the same UDP port in the variable `DGX_ESP_NOW`, and by nobody without it.

`esp restart` and `esp deep_sleep` end the program, and so does `esp watchdog` when nobody feeds it.

The environment variable `DGX_UART<n>` names the serial port that stands for `-port n`: a USB adapter, or a pseudo-terminal of a program that plays the device.

```sh
DGX_UART1=/dev/ttyUSB0 build/program.elf
```

The script stays the same. Its pins are checked and go nowhere, and an RS-485 adapter must switch the direction of the line itself. Without the variable the port opens and stays silent, as on a board with no wires, and the log tells which variable to set. A port that is named and does not open raises an error in the constructor, for example `ESP_ERR_NOT_FOUND`. When the adapter is pulled out while the program runs, the log says so and the line falls silent.

ESP-IDF gives the program a new empty flash at every run on this target, so `nvs` forgets its values at the end, unless the program keeps the flash. [jef-sure/boards](https://github.com/jef-sure/esp32-component-boards) does that for a program built for its host board.

The network needs no setting up, and a script that begins with `wifi_station` runs as it is: `connect` succeeds at once with any name and password, `ip` is the address of the computer, and `scan` finds nothing. An ordinary user may not open a port below 1024, so give `http_server` another one, `-port 8080` for example. Two programs that serve HTTP on one computer need different `-port` and `-control_port`. Leave `CONFIG_LWIP_ENABLE` off, as ESP-IDF has it on this target: the network sets use the sockets of the system, and the HTTP server of ESP-IDF 5.5 and 6.1 does not compile there with lwIP.

The sound needs no setting up either. On a computer without an audio device, a server for example, it is silent and lasts as long, so the script goes on at the same pace. The variable `SDL_AUDIODRIVER=dummy` turns it off.

A pack of files, which a chip has in a partition, is read there from a file that the build makes; `DGX_ROMFS_DIR=build/dgx_romfs` tells the program where it lies.

## How the commands behave

A few rules are the same for every class, so they are stated here once.

Objects are made with `create name` or `new` and removed with `destroy`; Tcl classes can inherit from them. Options of constructors and methods are given as `-name value`; below, the default follows an option in parentheses.

Data going to hardware or the network and coming back is Tcl bytes, for example from `binary format`. NUL bytes and invalid UTF-8 pass unchanged.

While a command waits, its script is paused and the other scripts and the program keep running. The waiting happens in tasks of the component: one shared by I²C, SPI, 1-Wire, RS-485, the RMT transmitter and addressable LEDs; one for `i2s_tx` and `pwm_audio`; one per `mixer`; three network tasks with 8 KB of stack each, taking jobs from one queue; and one per I²S receiver. With three network tasks, a slow peer holds up other network operations only when three of them wait at once. The `-timeout ms` option limits the wait: `0` means "check and return at once" and `-1` means "wait without a limit" where the method allows it. Each method has its own default, given in its description. Most methods that wait for something that may never come, such as an event, a message or a datagram, do not wait by default: their timeout is 0, so a loop that waits for them must pass one.

Wrong options and value types known at build time are reported by the `dgx_tclc` compiler. Errors at run time, ESP-IDF driver errors included, are raised as Tcl errors with `-errorcode {ESP_ERR name number}`, and Modbus device exceptions with `{MODBUS name code}`:

```tcl
try {
    adc create adc1 -pin -1
} trap {ESP_ERR ESP_ERR_INVALID_ARG} {message options} {
    puts $message
}
```

Some classes can report events on their own: UART on received bytes, MQTT on messages, BLE on a write to a characteristic, ESP-NOW on packets. The object is created with `-notify` (`-events` for BLE), and a subclass defines `on_data`, `on_event`, `on_write` or `on_packet`. Notifications go through the interpreter's message ring, so the program must create one with `dgx_tcl_ring_init()` and pass it in the `ring` field of the interpreter's configuration, as described in [the C API of DGX Tcl](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-en.md). A notification only says that something happened; the method fetches the data itself with an ordinary call through `my`. The tasks that post notifications must stop before `dgx_tcl_deinit()`, as DGX requires, so a program that ends the interpreter destroys its objects with `-notify` first.

The pin numbers in the examples are for the ESP32, except `led_strip`, which uses the RGB LED of an ESP32-S3 board. The program and the scripts share buses, pins and peripherals. The program gives a script what it may use, or uses it after the Tcl objects are destroyed.

## Chip, memory and storage

`esp info` returns a dictionary about the chip:

```tcl
set chip [esp info]
puts [dict get $chip chip]
puts [dict get $chip mac]
```

It holds the model (`chip`), the revision (`revision`, major × 100 + minor), the number of cores (`cores`), the current CPU clock (`cpu_mhz`), the flash and PSRAM sizes in bytes (`flash_bytes`, `psram_bytes`), the total and free internal 8-bit heap (`heap_internal_total`, `heap_internal_free`), the free PSRAM (`psram_free`) and the factory MAC address (`mac`).

`esp firmware` tells about the firmware: the project (`name`), its version (`version`), the version of ESP-IDF (`idf`) and when it was built (`built`, in seconds as `clock` counts them).

### Sleep, restart and watchdog

A device on a battery measures, sends and sleeps. Deep sleep loses the RAM, and the program starts from the beginning when it ends, so what must be remembered goes to the RTC memory with `esp rtc_write`:

```tcl
set count [esp rtc_read]
if {$count eq {}} {set count 0}
incr count
esp rtc_write $count
puts "start $count after [esp reset_reason], woken by [dict get [esp wakeup] causes]"
# ... measure and send ...
esp deep_sleep -time 60000 -pins 33 -level low
```

This one wakes after a minute or when a button connects GPIO33 to the ground. `-pins` takes a list, from the GPIOs of the chip that can wake it; `-pull true`, the default, turns on the internal resistors that hold the other level. The memory keeps up to 256 bytes (`CONFIG_DGX_TCL_EXTRA_RTC_BYTES`) through sleep and restarts, until the power is lost; the ESP32-C2 and ESP32-C61 do not have it.

`esp restart` restarts the chip. `esp watchdog ms` does it when it is not called again in time:

```tcl
while 1 {
    esp watchdog 30000
    poll_sensors
    after 5000
}
```

If `poll_sensors` hangs or the script ends with an error, the chip restarts 30 seconds after the last call, and `esp reset_reason` is `watchdog` then. `esp watchdog 0` stops the count.

### Hashes, signatures and random bytes

`crypto sha256 data` and `crypto hmac key data` return the 32 bytes of SHA-256 and HMAC-SHA-256, `crypto random count` returns random bytes, and `crypto equal a b` compares two signatures in a time that does not depend on them:

```tcl
binary scan [crypto hmac $secret $body] H* signature
set nonce [crypto random 16]
```

### Settings and buffers

`nvs` opens a namespace in the default NVS partition. `get_int`, `get_string` and `get_bytes` take a key and a value to return if the key is missing (0 or empty without one). `set_int`, `set_string` and `set_bytes` write, `erase` removes a key, and `commit` puts the changes in flash. Binary data, NUL bytes included, is stored with `set_bytes`. `-readonly` opens the namespace for reading only. If the NVS partition cannot be initialized, the script gets the error.

```tcl
nvs create settings -namespace my_app
settings set_int volume 23
settings commit
puts [settings get_int volume 10]
settings destroy
```

`buffer` is for large amounts of bytes, such as a frame for an LED strip or recorded sound. It allocates `-size` bytes (required, at least 1) in internal memory (`-memory internal`, the default) or in PSRAM (`-memory psram`) and zeroes them. This memory is outside the interpreter's own and is freed by `destroy`. `size` returns the size, `read offset count` and `write offset data` read and write bytes, `fill data ?-offset n? ?-count n?` repeats a pattern, and `sum ?-offset n? ?-count n?` adds the bytes as unsigned values modulo 2³². `-count -1` means "to the end of the buffer".

```tcl
buffer create ram -size 4194304 -memory psram
ram fill [binary format H* 1234]
puts [ram sum]
ram destroy
```

## Peripherals

### DS18B20 thermometers

`ds18b20` (`CONFIG_DGX_TCL_EXTRA_DS18B20`) reads thermometers on a 1-Wire line. One GPIO is enough for all of them, with a resistor of 4.7 kΩ from it to 3.3 V; the sensors get their supply by a wire of its own.

```tcl
ds18b20 create line -pin 4
puts [line read]                      ;# the only sensor of the line, 21.5
dict for {address celsius} [line read_all] {
    puts "$address: $celsius"         ;# 28ff641e821603e2: 21.5
}
```

A measurement takes 0.8 s at 12 bits and 0.1 s at 9 (`-resolution`). Only the script that called waits for it, and `read_all` measures by all the sensors at once. `search` returns the addresses, and `read address` measures by one of them. Every reading has a checksum: a spoilt one is taken again, and after three in a row the script gets an error and not a wrong number.

### ADC and PWM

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

`adc` reads an analog input given by its GPIO number. The attenuation `-atten` is 0, 2.5, 6 or 12 dB (12). `read` returns the raw value and `millivolts` the voltage from ESP-IDF calibration; on an ESP32 without factory calibration in eFuse, the nominal reference of 1100 mV is used. Channels of one ADC unit share its oneshot driver, and a second object on the same channel is refused. A chip whose ADC ESP-IDF does not drive yet, such as the ESP32-H21, has no `adc`.

`pwm` uses the low-speed group of LEDC. The options are `-frequency` in Hz (1000), `-resolution` in bits (10), the initial duty `-duty` in percent (0), and the `-channel` and `-timer` numbers (picked automatically). `duty` sets the duty cycle from 0 to 100 percent, `frequency` returns the frequency, and `stop ?-level bool?` holds the output low or high. Channels with the same frequency and resolution share a timer. Automatic picking only knows the channels and timers this set has taken, so if other components use LEDC too, give the numbers explicitly.

### Servo

The [`servo`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/tcl/servo.tcl) class is written in Tcl and inherits from `pwm`, which also makes it an example of a Tcl class derived from a C class. It sets 50 Hz and 14 bits, and `angle degrees` sets the position from 0 to 180 degrees. `-min_us` (1000) and `-max_us` (2000) are the pulse limits in microseconds; `-pin`, `-channel` and `-timer` go to the base class. Until the first `angle` the duty is zero and the output has no pulses.

```tcl
servo create arm -pin 7 -min_us 1000 -max_us 2000
arm angle 90
arm angle 180
arm stop
arm destroy
```

The class is compiled into one module with the script that uses it, so the application's `CMakeLists.txt` names both files after `idf_component_register()`:

```cmake
idf_component_get_property(extra_dir jef-sure__dgx-tcl-extra COMPONENT_DIR)
dgx_tcl_need(app.tcl "${extra_dir}/tcl/servo.tcl")
```

In [lesson 13 for the ESP32-S3](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/13_servo.tcl) a potentiometer read by `adc` sets the servo position.

### I²C and SPI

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

A bus object opens the ESP-IDF driver, and one bus can carry several devices. The driver is released once all devices are destroyed and the transfers already started have finished. The transfers run in the shared peripheral task, which exists while it has at least one user, such as a bus. Creating an I²C device while a transfer is running on the bus may fail with `ESP_ERR_INVALID_STATE`; retry after the transfer.

| Class | Options and methods |
| --- | --- |
| `i2c_bus` | `-sda`, `-scl`, `-port` (picked automatically), `-pullup` (true). `probe address ?-timeout ms?` checks whether a device answers at the address. |
| `i2c_device` | `-bus`, `-address` (7-bit), `-frequency` (100000 Hz). `write data`, `read count` and `transfer data count` (write, repeated start, read), each with `-timeout ms` (100, `-1` is not allowed). |
| `spi_bus` | `-host` (2 or 3 depending on the chip), `-sclk`, `-mosi`, `-miso` (-1 for an unused data line), `-max_transfer` (4092 bytes). |
| `spi_device` | `-bus`, `-cs` (-1 when the program drives chip select), `-frequency` (1000000 Hz), `-mode` (0-3). `write data`, `read count` (sends zero bytes while reading) and `transfer data` (full duplex). |

### UART

```tcl
uart create serial -port 1 -tx 17 -rx 16 -baud 115200
serial write "hello\r\n"
set response [serial read 64 -timeout 100]
serial destroy
```

Besides the pins and the baud rate, `uart` takes `-bits` (5-8, default 8), `-parity none|even|odd`, `-stop one|two`, and the receive buffer size `-rx_buffer` (1024 bytes, must be larger than the hardware FIFO). `available` returns the number of bytes waiting in the buffer. `read count ?-timeout ms?` reads up to `count` bytes and, if fewer arrive by the deadline, returns what has arrived; the default timeout is 0. `write data ?-timeout ms?` returns the number of bytes handed to the FIFO; the default timeout is 1000 ms. `flush` clears the receive buffer. A port can have one read and one write in progress at the same time.

With `-notify`, a subclass gets `on_data count` with the number of bytes available at the moment of the event and fetches them with `my read $count`.

### RS-485 and Modbus RTU

`uart_rs485` (`CONFIG_DGX_TCL_EXTRA_RS485`) is a UART in half-duplex mode that switches the direction of an external RS-485 transceiver by the RTS pin.

```tcl
uart_rs485 create bus -port 1 -tx 17 -rx 16 -rts 18 -baud 115200
```

It takes the options of `uart` except `-notify`, plus `-tx_buffer` and `-invert_rts`; the `-tx`, `-rx` and `-rts` pins are required. `write data ?-timeout ms?` (1000, `0` is not allowed) returns once the frame has physically left the line and the direction is switched back; if the timeout expires in the middle of a frame, the error comes after the frame ends. `read` (default timeout 0), `available` and `flush` work as in `uart`, except that operations go one at a time: a read during a write fails with `ESP_ERR_INVALID_STATE`.

`modbus_rtu_client` (`CONFIG_DGX_TCL_EXTRA_MODBUS_RTU`) is a Modbus RTU client (master) on such a line. It owns the UART, and no other class can open the same port. `-port`, `-tx`, `-rx` and `-rts` are required; the others are `-baud` (19200), `-bits` (8), `-parity` (`even`), `-stop` (`one`), `-invert_rts` and `-turnaround` (100 ms, see below). The driver buffers are 512 bytes each.

```tcl
modbus_rtu_client create meter -port 1 -tx 17 -rx 16 -rts 18 -baud 9600
set power [meter read_input_registers 1 12 2]
meter write_register 3 100 1500
meter destroy
```

The first argument of every request is the device address, 1-247. The script waits for the answer for at most `-timeout ms` (1000; -1 waits without a limit, 0 is not allowed).

- `read_coils unit address count` and `read_discrete_inputs` return a list of 0 and 1, up to 2000 values.
- `read_holding_registers unit address count` and `read_input_registers` return a list of registers from 0 to 65535, up to 125 values.
- `write_coil unit address bool` and `write_register unit address value` write one value. A register takes -32768 to 65535 and keeps the low 16 bits.
- `write_coils unit address list` and `write_registers unit address list` write up to 1968 coils or 123 registers.
- `request unit function data` sends any other function with binary request data and returns the response data without the function code.
- `busy` tells whether a request is in progress. Requests go one at a time: a second one started during the first gets `ESP_ERR_INVALID_STATE`.

Address 0 is a broadcast write, or a `request` to all devices. Nobody answers it, so the command returns as soon as the frame is sent, and the next request waits `-turnaround` ms after it. A request's timeout counts from the start of its transmission, so this wait is not part of it. Frames are separated by 3.5 characters of silence, or 1750 µs above 19200 baud.

Errors: a device exception raises `-errorcode {MODBUS name code}`, for example `MODBUS ILLEGAL_DATA_ADDRESS 2`; no answer, `ESP_ERR_TIMEOUT`; a corrupted frame, `ESP_ERR_INVALID_CRC`; an answer that does not match the request, `ESP_ERR_INVALID_RESPONSE`; an answer to `request` longer than a Modbus frame, `ESP_ERR_INVALID_SIZE`.

An RTU frame has no transaction number. So after a timeout the line stays silent for another `-turnaround` ms, and an answer arriving in that time is discarded before the next request. An answer later than that, with the same address, function and length, is taken as the answer to the next request, so set `-turnaround` to at least the longest delay of the slowest device. An answer is accepted once the line has been silent after it for about 12 characters plus 2 ms. For the eight functions listed above the answer length is known in advance, and extra bytes after it raise `ESP_ERR_INVALID_SIZE`; for `request` with any other function, that silence alone marks the end. The answer is read by polling the receive buffer from the waiting script itself; no extra task is involved.

### Addressable LEDs

`led_strip` (`CONFIG_DGX_TCL_EXTRA_LED_STRIP`, chips with RMT) drives a strip through the Espressif addressable LED driver.

```tcl
led_strip create rgb -pin 48 -count 1
rgb set 0 24 0 0
rgb show
rgb clear
rgb destroy
```

The options are `-pin`, `-count` (1), `-model ws2812|sk6812|ws2811`, `-order grb|rgb|grbw|rgbw` and the flag `-dma` (not every chip has DMA for RMT). `set index red green blue ?-white value?` changes one LED in the buffer and `fill red green blue ?-white value?` all of them; each component is 0-255. `count` returns the number of LEDs, `show` sends the buffer to the strip and `clear` turns it off. While a frame is being sent the script waits; after that the buffer can be changed again.

### Touch pins

`touch` (`CONFIG_DGX_TCL_EXTRA_TOUCH`, ESP-IDF 5.5 or later, chips with capacitive touch pins) reads a touch pin of the chip itself.

```tcl
touch create key -pin 4
after 100
puts [key read]
key destroy
```

Objects on one controller share its continuous scan, and `read` returns the latest value: smoothed by the driver's filter on the ESP32 and ESP32-P4, raw on the ESP32-S2 and ESP32-S3. The class has no touch threshold: the script remembers the value without a touch and decides itself what change counts as a touch.

### Pulse counter

`pcnt` (`CONFIG_DGX_TCL_EXTRA_PCNT`). `pcnt create counter ?-low n? ?-high n? ?-accumulate bool? ?-filter ns?` creates a counter with limits -30000 and 30000; with `-accumulate` (true) the value keeps counting past them. Channels are added while the counter is not running (before `start` or after `stop`) with `channel -edge pin ?-level pin? ?-positive hold|increase|decrease? ?-negative ...? ?-level_high keep|inverse|hold? ?-level_low ...?`. `stop` stops counting, `count` reads the value and `clear` zeroes it. A quadrature encoder takes two channels with opposite edge and level actions.

### RMT pulses

`rmt_tx` (`CONFIG_DGX_TCL_EXTRA_RMT_TX`) sends a sequence of pulses. `rmt_tx create tx -pin 17 ?-resolution hz? ?-invert? ?-idle bool?` creates a transmitter with a resolution of 1 MHz by default. `send pulses ?-timeout ms?` takes a list of pairs "duration in ticks, level 0 or 1", durations 1-32767, waits until the transmission ends and returns the number of pulses. The default timeout is 1000 ms, -1 waits without a limit, 0 is not allowed. `busy` tells whether a transmission is in progress.

`rmt_rx` (`CONFIG_DGX_TCL_EXTRA_RMT_RX`) receives. `rmt_rx create rx -pin 16 ?-resolution hz? ?-invert? ?-symbols count?` (1 MHz and 256 symbols by default). `receive ?-min_ns ns? ?-max_ns ns? ?-timeout ms?` waits for a complete sequence (1000 ms at most by default, -1 without a limit) and returns the same pairs, or an empty list on timeout. Pulses shorter than `-min_ns` (1000 ns) are ignored as glitches. `busy` tells whether reception is in progress.

How many pulses fit: an RMT symbol holds two pulses, and at the end of a frame the receiver writes a zero duration, which takes a place too. So `-symbols n` holds up to 2n - 1 pulses, and a longer sequence raises `ESP_ERR_INVALID_SIZE`. On the ESP32 and ESP32-S2 the receiver keeps the whole frame in RMT memory, and every 64 symbols take the memory of one channel (8 channels on the ESP32, 4 on the ESP32-S2): with `-symbols 64` the other channels stay free. Newer chips receive into the two halves of a buffer in turn (ping-pong) and need one block for any `-symbols`.

A frame ends with a pause longer than `-max_ns` (20 ms). The receiver's idle counter measures it and holds 65535 ticks on the ESP32 and ESP32-S2 and 32767 on newer chips. With 20 ms this limits the resolution to about 3.2 MHz on the ESP32 and ESP32-S2 and 1.6 MHz on the others; above that, lower `-max_ns`.

### MCPWM

`mcpwm` (`CONFIG_DGX_TCL_EXTRA_MCPWM`). `mcpwm create motor -pin 17 ?-pin_b 18? ?-group n? ?-frequency hz? ?-resolution hz? ?-center? ?-duty percent? ?-duty_b percent?` takes a timer and one or two outputs with a common period and separate duty cycles. The default frequency is 1000 Hz and the counter clock 1 MHz; `-center` selects symmetric up-down counting. After creation the outputs are held low. `start` starts the waveform, `stop` drives both outputs low, and `duty percent ?-output a|b?` sets the duty from 0 to 100. `frequency` returns the frequency computed from the counter clock and the period rounded to whole ticks, so it may differ slightly from the one requested. `running` tells whether the timer runs.

### TWAI (CAN)

`twai` (`CONFIG_DGX_TCL_EXTRA_TWAI`) is a CAN 2.0 controller on the classic TWAI driver. Chips with a CAN FD controller, such as the ESP32-C5, do not have it. The controller connects to the bus through a CAN transceiver.

`twai create can -tx 21 -rx 22 ?-port n? ?-baud rate? ?-mode normal|noack|listen?`, with driver queue lengths `-tx_queue` and `-rx_queue` (8 frames each). The bit rates are 50000, 100000, 125000, 250000, 500000 (the default) and 1000000. `start`, `stop` and `recover` control the controller. `status` returns a dictionary with `state`, the frames in the queues `tx_pending` and `rx_pending`, and the error counters `tx_errors` and `rx_errors`. `send id data ?-extended? ?-remote? ?-dlc n? ?-timeout ms?` queues a frame of up to 8 bytes, waiting for room for up to 1000 ms. `receive ?-timeout ms?` (0) returns a dictionary with `id`, `extended`, `remote`, `dlc` and `data`, or an empty value on timeout. `destroy` waits for a recovery in progress for up to 100 ms; if the bus does not let the controller recover, it stays busy until a reset.

### Sound over I²S

`i2s_tx` (`CONFIG_DGX_TCL_EXTRA_I2S_TX`) plays PCM in the standard Philips I²S format, 16-bit stereo; mono goes to both channels. The input is 8-bit unsigned or 16-bit signed little-endian, with stereo channels interleaved.

```tcl
i2s_tx create sound -bclk 7 -ws 8 -dout 9 -rate 16000
sound write [binary format H* 0000ff7f0080] -bits 16 -channels 1
sound play &voice
sound destroy
```

Besides the pins, the constructor takes `-mclk` (-1, no MCLK output), `-port` (-1, the first free controller) and `-rate` (16000 Hz, from 8000 to 192000). `write data ?-bits 8|16? ?-channels 1|2?` plays bytes from the script and returns the number of input frames played.

There is no reason to keep a long sound in the interpreter's memory, so `play` plays a resource straight from flash. The program embeds a PCM file in the firmware, describes it with a static `dgx_tcl_pcm_t` (data, size, rate, bits, channels) and, after initializing Tcl, registers it under a name: `dgx_tcl_extra_pcm_add(&tcl, "&voice", &descriptor)`. The descriptor and the data must stay valid as long as the interpreter lives and the sound plays, and the resource's rate must match the output rate.

A sound can also lie in a [pack of files](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-en.md), a directory that the build writes to a flash partition of its own and that can be replaced without the firmware. The program opens the pack and lends it to the scripts, and `play` takes the pack and the path of a WAV file in it. The file is PCM, 8 or 16 bits, mono or stereo, at the rate of the output, and it is played from flash without a copy in memory:

```c
#include "dgx_romfs.h"
#include "dgx_tcl_romfs.h"

static dgx_romfs_t res;
if (dgx_romfs_open_partition("res", &res) == ESP_OK)
    dgx_tcl_ref_add(&tcl, "&res", &dgx_tcl_romfs_pack_type, &res);
```

```tcl
sound play &res sounds/bell.wav
```

`busy` tells whether a sound is playing and `stop` cuts it off. A cut-off `write` or `play` fails with `ESP_ERR_INVALID_STATE`, as it does on `destroy` during playback. `i2s_tx` and `pwm_audio` share one sound task, so sounds of different objects play in turn: `play` on a second object waits for the first to finish. A second `write` or `play` on the same object while it plays fails at once with `ESP_ERR_INVALID_STATE`. The task converts frames in blocks and returns control to the script when DMA has played the last one.

On many boards the samples go to an ES8311 codec, which has to be set up over I²C before it sounds. The [`es8311`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/tcl/es8311.tcl) class, written in Tcl over `i2c_device`, does that. This is the wiring of the Guition JC8012P4A1C:

```tcl
i2c_bus create wires -sda 7 -scl 8
i2s_tx create speaker -mclk 13 -bclk 12 -ws 10 -dout 9 -rate 44100
es8311 create codec -bus wires -rate 44100 -gain -24
gpio mode 20 output
gpio set 20 1                    ;# the amplifier
mp3_player create player -output speaker
player play &res music/morning.mp3
```

`-rate` is the rate of the `i2s_tx`. On a board without the MCLK line `-mclk false` lets the codec take its clock from BCLK, at 32000 Hz and above. `gain` changes the gain from -95.5 to 32 dB, and `mute` silences the codec. The file is compiled together with the script, as with `servo`: `dgx_tcl_need(app.tcl "${extra_dir}/tcl/es8311.tcl")`.

### Sound over PWM

`pwm_audio` (`CONFIG_DGX_TCL_EXTRA_PWM_AUDIO`) plays the same PCM resources without a codec: an LEDC channel makes an 8-bit PWM carrier, and a GPTimer hardware timer updates the duty at the sample rate. The GPIO outputs PWM, so a speaker needs a filter and an amplifier.

```tcl
pwm_audio create audio -pin 6
audio play &voice -factor 4 -linear true
audio destroy
```

The constructor takes `-pin`, the carrier frequency `-carrier` (250000 Hz), and `-channel` and `-timer` (picked automatically). `write data ?-rate hz? ?-bits 8|16? ?-channels 1|2? ?-factor n? ?-linear bool?` treats the data as 8-bit unsigned mono at 8000 Hz by default and interpolates it linearly eight times; `play` takes the format from the resource and accepts the same `-factor` and `-linear`. The factor is 1-8, and the output sample rate, input rate × factor, is at most 64000 Hz and at most half the carrier frequency. So the 16000 Hz resource of the I²S example plays with `-factor 4`; with eight times interpolation it would raise `ESP_ERR_INVALID_ARG`. Stereo is mixed to mono. Samples pass through a bounded ring in internal memory; if it runs empty, playback fails with `ESP_ERR_TIMEOUT`. `busy` and `stop` work as in `i2s_tx`, and `play &res sounds/bell.wav` plays a WAV file of a pack in the same way.

### Mixer: sounds over music

`write` and `play` occupy an output until the sound ends, so a click of a button cannot sound during a melody. `mixer` (`CONFIG_DGX_TCL_EXTRA_SYNTH`) adds up several sounds and a song and sends them to an `i2s_tx` or a `pwm_audio` as one stream. The sounds and the songs come from [jef-sure/fm-synthesizer](https://github.com/jef-sure/esp32-component-fm-synthesizer): sounds are recordings stored as 4-bit ADPCM, and songs are notes in a text file, from which the synthesizer computes the samples while the song plays. Its README shows such a song and compares the sizes: 7.6 seconds of music take 280 bytes as notes and 84 KB as ADPCM.

The sounds and the songs are files of one folder, here `tick.wav`, `bell.wav` and `morning.mml` in `main/sounds`. A CMake function of fm-synthesizer, called in `main/CMakeLists.txt`, puts the folder into the firmware:

```cmake
fm_synth_sounds(sounds PREFIX CLOCK)   # after idf_component_register()
```

The program lends the result to the scripts:

```c
#include "clock_sounds.h"      /* made by the build */
#include "dgx_tcl_extra.h"

static const dgx_tcl_sounds_blob_t clock_blob = {clock_sounds, clock_sounds_size};
dgx_tcl_extra_sounds_add(&tcl, "&clock", &clock_blob);
```

The script calls the sounds and the songs by the names of their files:

```tcl
i2s_tx create speaker -bclk 7 -ws 8 -dout 9 -rate 22050
sounds create bank &clock
mixer create mix -sounds bank -output speaker
mix music morning
for {set i 0} {$i < 10} {incr i} {mix play tick; after 1000}
mix music_level 30 -time 200     ;# the song quieter under the bell
mix play bell
after 3000
mix music "" -fade 1000
mix wait
mix destroy
```

`play sound ?-volume n? ?-pan n?` and `music song ?-fade ms?` return at once; `wait` waits until everything has sounded to its end. A song with a loop point repeats until it is stopped or replaced, and `wait` waits for that too, so without a `-timeout` it would never return. `-voices` (4) is how many sounds play at once; when all the voices are taken, the oldest sound stops. The song has its own place, and sounds do not displace it. `volume`, `effects_volume` and `music_volume` set the common volume, that of the sounds and that of the music, from 0 to 255.

The output belongs to the mixer while the mixer lives, and its own `write` and `play` fail with `ESP_ERR_INVALID_STATE`. An `i2s_tx` plays in stereo at its own `-rate`. For a `pwm_audio`, which plays in mono, the constructor of the mixer takes `-rate` (16000), `-factor` (4) and `-linear` (true), with the same limits as in `pwm_audio write`. Each mixer has a task with a stack of 4 KB.

The firmware has only the FM synthesizer unless `fm_synth_use(chip nes fm)` in `main/CMakeLists.txt` names others. The file of sounds can also lie in a pack, `sounds create bank &res sounds/clock.bin`; the [command-line tool](https://github.com/jef-sure/esp32-component-fm-synthesizer/blob/main/docs/api-en.md#the-command-line) of fm-synthesizer makes it from the folder.

### MP3 and internet radio

`mp3_player` (`CONFIG_DGX_TCL_EXTRA_MP3`) plays MP3 files of a pack and radio stations through an `i2s_tx`, a `pwm_audio` or a `mixer`:

```tcl
i2s_tx create speaker -bclk 7 -ws 8 -dout 9 -rate 44100
mp3_player create player -output speaker
player volume 120
player play &res music/morning.mp3
player wait
```

`play` returns when the sound begins, so a missing file or a server that does not answer is an error of `play` itself. It waits up to 10 s; `-timeout` sets another limit, and `-timeout 0` does not wait at all. `wait` waits for the end, and `stop` ends the sound at once. The sound is converted to the rate of the output, so an MP3 of any rate plays on the same `i2s_tx`.

A station is given by its address, `http://` or `https://`; the address of its `.m3u` or `.pls` playlist works as well. With `-notify` the object calls `on_title` when the next song begins:

```tcl
oo::class create radio {
    superclass mp3_player
    method on_title {title} {puts "[my station]: $title"}
}
radio create tuner -output speaker -notify
tuner play https://ice1.somafm.com/groovesalad-128-mp3
```

The network must be up first, for example through `wifi_station`. The program gives the interpreter a ring of messages for `on_title`, as for the other notifications. When a station breaks off, the player connects to it again until `stop`; `state` returns `waiting` meanwhile. `-buffer` (16384) is how many bytes are received ahead: at 128 kbit/s, 16 KB bridge a pause of one second. With PSRAM the buffer lies there and can be far larger. Stations that send AAC or HLS do not play.

To hear the radio together with a song of the synthesizer and short sounds, give the player a `mixer` as its output:

```tcl
sounds create bank &clock
mixer create mix -sounds bank -output speaker
radio create tuner -output mix
tuner play https://ice1.somafm.com/groovesalad-128-mp3
tuner volume 60                  ;# the radio quieter under the bell
mix play bell
```

On an ESP32-S3-Zero at 240 MHz, decoding 128 kbit/s stereo at 44.1 kHz takes 9 to 12 % of one core, and receiving it another 2 % over HTTP or 4 % over HTTPS. The player takes 4 KB of RAM, 31 KB while it plays a file, and up to 61 KB while it plays a station over HTTP or 66 KB over HTTPS, the 16 KB buffer included. `CONFIG_DGX_TCL_EXTRA_MP3_HTTP` turned off leaves only the files of packs; in a program that uses neither the HTTP client nor TLS for anything else it saves 182 KB of flash.

### I²S input

`i2s_rx` (`CONFIG_DGX_TCL_EXTRA_I2S_RX`) receives sound, for example from a digital microphone. `i2s_rx create mic -bclk 21 -ws 22 -din 16 ?-mclk pin? ?-port n? ?-rate hz? ?-bits 16|32? ?-slot stereo|left|right? ?-role master|slave?` sets up the standard Philips I²S format (16 kHz, 16-bit stereo, master by default). A microphone with a 24-bit value in a 32-bit slot needs `-bits 32` and its slot. `read frames ?-timeout ms?` (1000) returns whole frames of signed little-endian samples, interleaved for stereo. On timeout it returns what has arrived; `-1` waits without a limit, and `0` returns an empty value without starting reception. `busy` tells whether reception is in progress and `stop` ends it: `read` returns the frames recorded so far, which suits recording while a button is held. Each receiver has its own task, so receivers wait neither for each other nor for playback.

### Camera

`camera` (`CONFIG_DGX_TCL_EXTRA_CAMERA`, ESP32, ESP32-S2 and ESP32-S3 with PSRAM) takes JPEG pictures with a sensor on the parallel camera port, such as OV2640, OV3660 or OV5640, through the driver `espressif/esp32-camera`. `capture` returns a picture as bytes, which `dgx jpeg draw` shows on a screen and `http_server` sends. This script for the Seeed XIAO ESP32S3 Sense shows the camera on a phone without a router: the phone joins the network `Camera` and opens the page, and the page asks for the next picture as soon as it has shown the last one.

```tcl
wifi_ap create point -ssid Camera -password look-at-me -address 4.3.2.1
captive_dns create names -address [point ip]
camera create eye -data {15 17 18 16 14 12 11 48} -vsync 38 -href 47 -pclk 13 -sda 40 -scl 39 -xclk 10 -size 640x480
http_server create web
set page {<!doctype html><meta name="viewport" content="width=device-width"><title>Camera</title>
<body style="margin:0;background:black">
<img src="/shot" style="width:100%" onload="setTimeout(() => this.src = '/shot?' + Date.now(), 20)">}
while 1 {
    set request [web wait]
    set id [dict get $request id]
    catch {
        if {[dict get $request path] eq "/shot"} {
            web respond $id -type image/jpeg -body [eye capture]
        } else {
            web respond $id -type text/html -body $page
        }
    }
}
```

The XIAO has no antenna on the board: connect the one that comes with it, or the network is hardly seen a few steps away. The pins are in the schematic of the board; `-data` lists D0 to D7, called Y2 to Y9 on many boards. `-size` is the size of the picture, up to what the sensor has, `-quality` goes from 1, the finest, to 63, and `-mirror -flip` turn the picture by 180 degrees. `eye adjust brightness 1` changes brightness, contrast, saturation or exposure while the camera works.

On the XIAO ESP32S3 Sense with the OV3660 a picture takes 37 ms at 640x480 and 72 ms at 1600x1200. Two frame buffers lie in PSRAM, and the driver takes 22 KB of internal RAM while the camera is on. With every sensor it knows the driver is 78 KB of flash and 12 KB of static RAM, most of it the tables of the sensors: turn off those the program does not need in menuconfig. A picture is a value of the script, 5 to 20 KB at 640x480, so give the interpreter memory in PSRAM, as `test/firmware/main/main.c` does:

```c
static const uint32_t psram = MALLOC_CAP_SPIRAM;
static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(2 * 1024 * 1024);
memory.arg = (void *)&psram;
```

### USB HID keyboard

`usb_hid_keyboard` (`CONFIG_DGX_TCL_EXTRA_USB_HID`, chips with USB OTG) makes the chip a boot-protocol USB keyboard through the TinyUSB stack. The set also needs `CONFIG_TINYUSB_HID_COUNT=1`. There can be one keyboard object.

```tcl
usb_hid_keyboard create keyboard
keyboard tap 4
keyboard text "Hello\n"
keyboard destroy
```

`ready` tells whether a report can be sent. `report keys ?-modifiers mask? ?-timeout ms?` sends up to six HID key codes and the modifier mask from the USB HID specification. `tap key` presses and releases a key, `release` sends an empty report, and `text` types ASCII in the US layout. The default timeout is 1000 ms, and 10000 ms for the whole string of `text`. Every character takes two reports at the 10 ms polling interval, so a string longer than a few hundred characters needs a larger `-timeout`.

## Network

The network classes work over a network interface that is already set up: Wi-Fi can be connected by the `wifi_station` class or by the program. Operations that wait for the network run in the network tasks of the component.

### Wi-Fi

`wifi_station` (`CONFIG_DGX_TCL_EXTRA_WIFI`, chips with Wi-Fi and the [ESP32-P4 with a second chip](#wi-fi-on-the-esp32-p4)) controls the Wi-Fi station. There can be one object, and `destroy` releases the driver unless `wifi_ap` or `esp_now` uses it.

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

`scan ?-hidden? ?-limit count?` returns a flat list of four items per network: SSID, RSSI in dBm, channel and security type; up to 64 networks by default. `connect -ssid name ?-password text? ?-timeout ms?` (15000) looks for access points of the network on all channels, picks them by signal strength and waits for an IPv4 address from DHCP; if the timeout expires, it raises `ESP_ERR_TIMEOUT`. Disconnect before calling `connect` again. `connected` checks for a connection and an address, `ip` returns the address, and `reason` the reason code of the last disconnection from the access point. The driver keeps the password in RAM.

If the program has already created the default station interface `WIFI_STA_DEF`, the object attaches to it with `-attach`. The script can then scan and read the state (except `reason`, which is always 0 there) while the program manages the connection; `connect` and `disconnect` work only on an interface the object owns. The program and the script agree between themselves on who scans when.

### Access point

`wifi_ap` (`CONFIG_DGX_TCL_EXTRA_WIFI_AP`, the same chips) makes the board an access point with a DHCP server, for a device that works where there is no router. A phone joins it and opens the page of the board:

```tcl
oo::class create door {
    superclass wifi_ap
    method on_join {mac} {puts "$mac has joined"}
}
door create point -ssid Greenhouse -password tomatoes-27 -address 4.3.2.1 -notify
captive_dns create names -address [point ip]
http_server create web
set start [uptime]
while 1 {
    set request [web wait]
    set page "<h1>Greenhouse</h1><p>On for [uptime since s $start] s</p>"
    catch {web respond [dict get $request id] -type {text/html; charset=utf-8} -body $page}
}
```

`-password` is 8 to 63 characters; without it the network is open. `point clients` returns three items for each client: the MAC address, the IP address and the RSSI. `-notify` turns on `on_join` and `on_leave`; the program must give the interpreter a message ring for them.

[`captive_dns`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/tcl/captive_dns.tcl) is written in Tcl over `udp_socket`. It gives the address of the board for every name, so the phone finds the page of the board in place of its own check page and offers to open it, with the notification "Sign in to network" on Android. That is why the server above answers any path with the page. Android takes only a public address for that, which is why the example has `-address 4.3.2.1` and not the usual 192.168.4.1. The file is named in `dgx_tcl_need()` beside the script, as `servo.tcl` is.

The access point works beside `wifi_station` and `esp_now`. The radio has one channel, and when the station is connected it is that of its network.

### Wi-Fi on the ESP32-P4

The ESP32-P4 has no radio, and its boards carry a second chip for that, usually an ESP32-C6. `wifi_station` and `wifi_ap` work through it as on a chip with its own radio, and so does everything that uses the network: the servers and clients, MQTT, SNTP, internet radio. ESP-IDF 5.5 or later is needed, and two components of Espressif in the `idf_component.yml` of the program:

```yaml
dependencies:
  espressif/esp_hosted: "^3.0.9"
  espressif/esp_wifi_remote:
    version: "^1.3.1"
    rules:
      - if: "idf_version <6.1"   # part of ESP-IDF since 6.1
```

The pins that lead to the second chip go to `sdkconfig.defaults`. These are the ones of the ESP32-P4-Function-EV-Board, the Guition JC8012P4A1C and many others:

```ini
CONFIG_DGX_TCL_EXTRA_WIFI=y
CONFIG_ESP_HOSTED_SDIO_SLOT_1=y
CONFIG_ESP_HOSTED_HOST_SDIO_BUS_WIDTH_4=y
CONFIG_ESP_HOSTED_HOST_SDIO_PIN_CLK=18
CONFIG_ESP_HOSTED_HOST_SDIO_PIN_CMD=19
CONFIG_ESP_HOSTED_HOST_SDIO_PIN_D0=14
CONFIG_ESP_HOSTED_HOST_SDIO_PIN_D1=15
CONFIG_ESP_HOSTED_HOST_SDIO_PIN_D2=16
CONFIG_ESP_HOSTED_HOST_SDIO_PIN_D3=17
CONFIG_ESP_HOSTED_HOST_RESET_GPIO=54
```

The second chip runs the firmware of [esp_hosted](https://components.espressif.com/components/espressif/esp_hosted), which must suit the version in the program; at the start the log shows both. A program made with [boards](https://github.com/jef-sure/esp32-component-boards) needs none of this by hand: with `CONFIG_BOARD_RADIO=y` it brings in the components and the pins of the board, and `idf.py flash` updates the second chip as well.

`esp_now` does not work through a second chip.

### ESP-NOW

`esp_now` (`CONFIG_DGX_TCL_EXTRA_ESP_NOW`, chips with Wi-Fi) sends packets of up to 250 bytes straight from chip to chip, without an access point and without connecting. A sensor on a battery is on the air for milliseconds this way:

```tcl
set gateway a0:b7:65:00:00:01         ;# what "radio mac" printed there
esp_now create radio -channel 6
radio add_peer $gateway
if {![radio send $gateway "kitchen 21.5"]} {puts "not delivered"}
radio destroy
```

The other side waits for packets:

```tcl
esp_now create radio -channel 6
puts [radio mac]
while 1 {
    set packet [radio receive -timeout -1]
    puts "[dict get $packet from]: [dict get $packet data], [dict get $packet rssi] dBm"
}
```

`send` waits for the radio of the other side to confirm the packet and returns whether it did. The address `ff:ff:ff:ff:ff:ff` sends to everyone who listens and needs no `add_peer`. `add_peer mac -key bytes` encrypts the packets to one chip with a key of 16 bytes, which both sides give.

Both sides must be on one channel. A gateway that passes the packets on to MQTT is connected to an access point and has its channel: `radio channel` tells which, and the sensors use it. It creates `wifi_station` first and `esp_now` after it.

### HTTP server

`http_server` (`CONFIG_DGX_TCL_EXTRA_HTTP_SERVER`) accepts requests and passes them to the script, which does its own routing. The server handles one request at a time, in the task of `esp_http_server`.

```tcl
http_server create web -port 80
mdns create discovery -hostname dgx
discovery add_service _http 80
while {1} {
    set req [web wait]
    web respond [dict get $req id] -type text/plain -body {Hello from Tcl}
}
```

The options are `-port` (80), the largest body `-max_body` (4096 bytes), the UDP control port `-control_port` (32768), and the time the script has to answer, `-request_timeout` (10000 ms). `wait ?-timeout ms?` (by default -1, without a limit) returns a request dictionary: the `id`, the `method`, the `path`, the `query` string (still URL-encoded) and the binary `body`; if no request comes by the deadline, an empty value. `respond id ?-status code? ?-type mime? ?-body data?` (200, `text/plain`) answers and waits until the answer is sent. Answering a request that has expired or was already answered raises an error.

The pages of a site need not be in the scripts. `respond` sends a file of a [pack](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-en.md), lent to the scripts as in the section "Sound over I²S", straight from flash and chooses the type by the extension of the file:

```tcl
set path [dict get $req path]
if {$path eq "/"} {set path /index.html}
if {[catch {web respond [dict get $req id] -pack &res -file www$path}]} {
    catch {web respond [dict get $req id] -status 404 -body {Not found}}
}
```

The `catch` is needed because the path comes from the client: one that names no file, a directory or `..` raises an error, and so does a client that has left before the answer.

#### WebSocket

With `CONFIG_DGX_TCL_EXTRA_HTTP_WS`, the same server accepts WebSocket connections on the path given by `-ws_path`, for example `-ws_path /ws`. A plain GET of that path without the upgrade gets 400. `ws_wait ?-timeout ms?` (0) returns a dictionary with the `event` (`open`, `message` or `close`) and the `client`, and for a message also its `type` (`text` or `binary`) and `data`. Fragmented messages are reassembled, and `-max_body` limits their size as well as the size of outgoing ones. `ws_send client data ?-type text|binary?` sends a message to one connection, also while an HTTP request waits for its answer. A text message with invalid UTF-8 closes its connection. The event queue holds `-ws_queue` events (8); `ws_lost` counts events lost to a full queue or a lack of memory, and `ws_clients` lists the open connections.

### mDNS

`mdns` (`CONFIG_DGX_TCL_EXTRA_MDNS`) announces the device name and services on the local network with the Espressif mDNS component (see the HTTP server example above). There is one responder, and the program must leave it to the script. `-hostname` is given without `.local`. `add_service service port ?-protocol tcp|udp?` and `remove_service service ?-protocol tcp|udp?` announce and withdraw services such as `_http`. `destroy` withdraws the services and stops the responder.

### System clock

`CONFIG_DGX_TCL_EXTRA_CLOCK` adds the `clock` command and the `sntp` class.

```tcl
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
sntp create ntp -server pool.ntp.org
ntp wait -timeout 20000
puts [clock format [clock seconds] -format {%Y-%m-%d %H:%M:%S}]
```

`clock seconds` returns seconds since the start of 1970 as an integer of 64 bits, so the clock goes on after 2038; `clock milliseconds` and `clock microseconds` give the same moment in smaller units. `clock tm seconds` gives the date and time as a structure with the fields of `struct tm` of C: `$t(hour)`, `$t(mday)`. `clock format seconds ?-format pattern? ?-timezone zone?` formats the time with `strftime` of ESP-IDF and accepts its formats. `clock scan text -format pattern ?-timezone zone?` is the reverse: it reads a date and time from text, such as `clock scan "2026-12-27 18:30" -format {%Y-%m-%d %H:%M}`, and gives the seconds. `clock add seconds ?count unit ...?` moves a time, as in `clock add $now 1 month -1 day`; days, weeks, months and years keep the time of day when the clocks are moved. `clock timezone zone` sets the system time zone as a POSIX TZ string; `-timezone zone`, in `tm`, `format`, `scan` and `add`, gives one call a zone of its own.

`sntp` starts the system SNTP client with the server `-server`. There can be one client. `wait ?-timeout ms?` waits for the first synchronization, up to 15000 ms by default, and after it `synced` returns true. `destroy` stops the client; the system clock keeps running.

### HTTP client

`http_client` (`CONFIG_DGX_TCL_EXTRA_HTTP_CLIENT`) makes HTTP and HTTPS requests.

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

The options are the timeout of network operations `-timeout` (10000 ms), the largest body `-max_body` (16384 bytes) and response headers `-max_headers` (4096 bytes), and a CA certificate `-ca` in PEM. HTTPS checks the server certificate against `-ca` or, when it is enabled, the ESP certificate bundle. The certificate may lie in a pack of files, `-ca [romfs read &res certs/ca.pem]`, and is then replaced without building the program again; the same goes for `mqtt_client` and `websocket_client`. Set the clock before using TLS: without it the validity dates of a certificate cannot be checked.

`request method url ?-body bytes? ?-headers list?` supports `get`, `post`, `put`, `delete`, `head`, `patch` and `options`. Headers are a list of name-value pairs, and the length comes from the size of the body. The result is a dictionary with the `status` code, the response `headers` (raw bytes, each line ending in CRLF, repeated names kept) and the `body`. Redirects and HTTP error codes are returned to the script; the client does not follow them. A body may come with a length, chunked, or until the connection closes. A response over a limit raises `ESP_ERR_INVALID_SIZE`.

### MQTT

`mqtt_client` (`CONFIG_DGX_TCL_EXTRA_MQTT`) is an MQTT 3.1.1 client on ESP-MQTT. On ESP-IDF 5 the library is part of the SDK; on ESP-IDF 6 the `espressif/mqtt` component is added.

```tcl
mqtt_client create mq -uri mqtt://192.168.1.10:1883 -client_id sensor1
try {
    mq connect
    mq subscribe sensors/temperature -qos 1
    mq publish sensors/status online -qos 1 -retain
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

The options are `-uri` (`mqtt://` or `mqtts://`), `-client_id`, `-username`, `-password`, a CA certificate `-ca` in PEM, `-keepalive` (60 seconds), `-reconnect` (true), the largest message `-max_message` (16384 bytes for topic and payload together), the event queue length `-queue` (8) and the flag `-notify`. With `mqtts://` the broker's certificate is checked against `-ca` or the ESP certificate bundle, and, as with HTTPS, the clock must be set.

`connect ?-timeout ms?` (15000) waits for the connection to the broker, `connected` returns its state, and `disconnect` stops the MQTT task. With `-reconnect false`, after a lost connection `connect` fails with `ESP_ERR_INVALID_STATE` until `disconnect` is called. An automatic reconnection starts a clean session, so subscribe again after the `connected` event. `subscribe topic ?-qos 0|1|2?`, `unsubscribe topic` and `publish topic payload ?-qos 0|1|2? ?-retain?` return the packet id (0 for a QoS 0 publish).

`wait ?-timeout ms?` (0) returns the next event as a dictionary, or an empty value on timeout. Every event has `type` and `id`:

- `message`: a message arrived, with `topic`, binary `payload`, `qos`, `retain` and `dup`. Fragments are reassembled before delivery.
- `connected`: the connection is up, with `session_present`.
- `subscribed`: a subscription was accepted, with the `qos` granted by the broker (128 means refused).
- `published`: a QoS 1 or 2 publish was acknowledged; `unsubscribed`: a subscription was removed.
- `deleted`: a QoS 1 or 2 message was dropped from the outbox without acknowledgement.
- `disconnected`: the connection was lost.
- `error`: with `error_type`, `reason`, `tls_error` and `socket_error`.

`lost` returns the number of lost events: messages too large or incomplete, and events that did not fit in the queue. With `-notify`, a subclass gets `on_event type` and fetches the event with `my wait`. If the message ring is full, the notification is lost while the event stays in the queue.

### JSON

`json` reads the answers of HTTP services and the messages of MQTT and writes them. It is always built. A value is taken by its path, the keys of objects and the numbers of array elements from 0, and no tree of the text is made in memory:

```tcl
set body {{"main": {"temp": 21.5}, "days": [{"max": 24}, {"max": 19}]}}
puts [json get $body main temp]            ;# 21.5
puts [json get $body days 1 max]           ;# 19
foreach day [json items $body days] {
    puts [json get $day max]
}
if {[json exists $body wind]} {puts [json get $body wind]}
```

`get` returns a string without its quotes and escapes, a number as it is written, `true` and `false` as 1 and 0, and `null` as the empty string. An object or an array comes as its JSON text, which the same commands read further. `items` returns a list of the elements of an array, or a dictionary of the members of an object. `type` tells `object`, `array`, `string`, `number`, `bool` or `null`. The text is checked whole each time, so an answer cut short is an error `JSON SYNTAX` and not a part of the data.

The integers of Tcl have 32 bits and its floats about 7 digits. A number that does not fit keeps all its digits as text, and only arithmetic on it is limited: for a time in milliseconds `expr` raises `integer overflow`, and `string range $time 0 end-3` makes seconds of it.

When JSON is written, the script names the type of each value, since in Tcl the string `1` and the number `1` are the same:

```tcl
set report [json object \
    room string "Kitchen" \
    temp number 21.5 \
    heating bool true \
    history json [json array number {21.0 21.2 21.5}]]
mq publish sensors/kitchen $report
```

This gives `{"room":"Kitchen","temp":21.5,"heating":true,"history":[21.0,21.2,21.5]}`. The types are `string`, `number`, `bool` and `json`, a value that is JSON already; `json value type value` makes one value. Characters outside ASCII are written as `\u041a`, so the result can go to any command that takes bytes, `-body` of `http_client` among them.

### TCP and UDP

`tcp_socket` (`CONFIG_DGX_TCL_EXTRA_TCP_SOCKET`). `tcp_socket create sock ?-family ipv4|ipv6?` creates a socket. `connect host port ?-timeout ms?` resolves the name and connects within 15000 ms by default; the timeout is required here, so 0 and -1 are refused. `listen ?-address address? ?-port port? ?-backlog n?` binds and listens (port 0 picks a free one), and `accept client ?-timeout ms?` creates the object `client` for an accepted connection; its default timeout is 0, and with no connection waiting `accept` raises `ESP_ERR_TIMEOUT`. `local` and `peer` return dictionaries with the address and port. `read count` (timeout 0) and `write data` (1000 ms) pass bytes and on timeout return what they managed; when the connection breaks after some bytes have passed, they return those, and the next call raises the error. `eof` tells that the peer has closed its side, and `close` releases the descriptor so the object can connect again.

`udp_socket` (`CONFIG_DGX_TCL_EXTRA_UDP_SOCKET`). `udp_socket create sock ?-family ipv4|ipv6? ?-address address? ?-port port? ?-broadcast?` binds the socket at once; `local` returns its address and port. `send host port data ?-timeout ms?` (1000) sends one datagram and returns its size. `receive ?-max_size n? ?-timeout ms?` (2048 bytes, timeout 0) returns a dictionary with the address, the port and the data; an empty datagram gives empty data, and a timeout an empty value. A datagram larger than `-max_size` raises `ESP_ERR_INVALID_SIZE`.

### WebSocket client

`websocket_client` (`CONFIG_DGX_TCL_EXTRA_WEBSOCKET_CLIENT`). `websocket_client create ws -uri ws://host/path ?-ca pem? ?-max_message bytes? ?-queue n? ?-timeout ms?` creates a client with a queue of 8 events and messages of up to 4096 bytes. `wss://` needs `-ca` or the ESP-IDF certificate bundle. `-timeout` (10000 ms) limits the connection and the handshake separately, so `connect` may take up to twice as long, and also each send. `connect` connects, `connected` reports the state, and `disconnect` closes the connection; after a close, `connect` can be called again. `send data ?-type text|binary?` sends a whole message. A separate task receives, reassembles fragments and answers pings. `wait ?-timeout ms?` (0) returns a dictionary whose `event` is `open`, `close`, `message` (with `type`, `text` or `binary`, and `data`) or `error` (with `code`). `lost` counts lost events.

### Modbus TCP client

`modbus_tcp_client` (`CONFIG_DGX_TCL_EXTRA_MODBUS_TCP`) is a Modbus TCP client (master). `modbus_tcp_client create plc ?-family ipv4|ipv6?` creates it without connecting. `connect host ?-port 502? ?-timeout ms?` resolves the name and connects; the timeout (5000 ms) limits the connection, not the name lookup, `close` closes the connection and `connected` reports it.

```tcl
modbus_tcp_client create plc
plc connect 192.168.1.20
set levels [plc read_holding_registers 1 0 4]
plc write_coil 1 8 true
plc destroy
```

The requests are those of `modbus_rtu_client`, with the same limits, results and errors. The unit id is 0-255: a gateway uses it to pass the request to a device on a serial line, and a server addressed directly usually accepts 1 or 255. Over TCP every request is answered, address 0 included. Here there is a transaction number, so an answer that comes after its request has timed out is recognized and discarded. If the server closes the connection, the request fails with `ESP_ERR_INVALID_STATE` (`ESP_FAIL` on a reset or another socket error) and `connected` returns false; call `connect` again to go on. A request whose timeout expires in the middle of sending also closes the connection.

## Bluetooth LE

Both classes run on the NimBLE stack and need `CONFIG_BT_ENABLED` and `CONFIG_BT_NIMBLE_ENABLED`; their options appear in the menu once those are on. The stack is one per chip, and one object owns it: a server or a client. A new owner can be created once the old one is destroyed and the stack has stopped, which the destruction finishes in the background. The stack is stopped only after it has synced with the controller; a stop that meets a reset the controller asks for at that very moment can still crash the host task, which only NimBLE could prevent.

`start` of the server and the first `scan` or `connect` of the client need spare internal memory. When it is short, the initialization of the Bluetooth controller and NimBLE in ESP-IDF 5.5 and 6.1 can stop the chip instead of returning an error.

### GATT server

`ble_server`, `ble_service` and `ble_characteristic` (`CONFIG_DGX_TCL_EXTRA_BLE_GATT`, chips with BLE) make a GATT server that phones and computers connect to.

```tcl
ble_server create radio -device_name DGX
ble_service create service -server radio -uuid 12345678-1234-5678-1234-56789abcdef0
ble_characteristic create value -service service \
    -uuid 12345678-1234-5678-1234-56789abcdef1 -notify -max_size 3
value set [binary format H* ff0000]
radio start
```

Services and characteristics are registered when the server starts, so they are created before `start`; to add new ones, stop the server. `start ?-timeout ms?` (5000) waits until advertising begins or a client connects, `stop` stops the stack, and `advertising` and `connected` return the state. After a client disconnects, advertising starts again.

A characteristic can be read (`-read`, true) and written (`-write`, true); either can be turned off. `-write` allows writes with and without response. `-notify` requires `-read`, and `-events` requires `-write`. The value holds `-max_size` bytes, 1 to 512 (512), and `-value` gives the initial bytes. `get` and `set` read and replace the bytes, and `notify` notifies subscribed clients. With `-events`, a subclass gets `on_write count` after a client writes and reads the value with `my get`. Reads and writes use plain GATT permissions without encryption.

### GATT client

`ble_client` (`CONFIG_DGX_TCL_EXTRA_BLE_CLIENT`, chips with BLE) finds a device that advertises, connects to its GATT server, reads and writes its characteristics and receives its notifications: a sensor, a multimeter, another board with `ble_server`. The example reads a Bluetooth multimeter that advertises as `BDM` and sends its readings as notifications of characteristic `0xfff4`:

```tcl
ble_client create meter
lassign [meter scan -name BDM -limit 1 -duration 10000] address type rssi name services
meter connect $address -type $type
meter subscribe 0xfff0 0xfff4
while {[meter connected]} {
    set event [meter wait -timeout 1000]
    if {$event ne {} && [dict get $event type] eq "notification"} {
        binary scan [dict get $event data] H* hex
        puts $hex
    }
}
meter destroy
```

`scan ?-duration ms? ?-name text? ?-service uuid? ?-limit n? ?-active bool?` listens to advertising for `-duration` ms (3000, 100 to 60000) and returns a flat list of five items per device: the address, its type (`public` or `random`), RSSI in dBm, the name and the list of advertised service UUIDs. `-name` keeps devices with exactly that name, `-service` those that advertise that service, and the scan ends early once `-limit` devices (32, at most 64) match. `-active` (true) asks devices for their scan response, where many put the name.

`connect address ?-type public|random? ?-timeout ms? ?-mtu n?` connects (10000 ms by default; `-1` waits without a limit), asks for an MTU of `-mtu` bytes (247, 23 to 517) and discovers every service, characteristic and client configuration descriptor of the server before it returns. `characteristics` then returns a flat list of three items per characteristic: the service UUID, the characteristic UUID and the list of its properties (`read`, `write`, `write_no_response`, `notify`, `indicate` and others). `mtu` returns the MTU agreed. `disconnect ?-timeout ms?` (2000) ends the connection, and `connected` tells whether there is one. A client has one connection at a time and cannot scan while connected. Between two ESP32 boards about one attempt in eight did not connect within its timeout although the server advertised, and the next attempt did; a script that must connect tries again.

A characteristic is named by the UUID of its service and its own, as text: `0xfff0` or `fff0` for 16 bits, `6e400001-b5a3-f393-e0a9-e50e24dcca9e` for 128. `read service characteristic` returns its value as bytes, up to `-max_value` bytes of the constructor (512). `write service characteristic data ?-response bool?` writes with response (true) or without; a value longer than the MTU allows is written in parts, which a write without response cannot do. `subscribe service characteristic ?-indicate?` turns on notifications, or indications, by writing the characteristic's client configuration descriptor, and `unsubscribe` turns them off. Each of these takes `-timeout ms` (5000). A write given up by its timeout is not taken back: the server may still receive it later. A characteristic that the server does not have gives `ESP_ERR_NOT_FOUND`, one without the property needed `ESP_ERR_NOT_SUPPORTED`.

Notifications and the end of the connection come as events. `wait ?-timeout ms?` (0) returns the next one as a dictionary, or an empty value on timeout: `type notification` with `service`, `characteristic`, `data` and `indication`, or `type disconnected` with the HCI `reason`. The queue holds `-queue` events (16); `lost` counts events lost to a full queue, a lack of memory or a value over `-max_value`. With `-notify`, a subclass gets `on_event type` and fetches the event with `my wait`.

## Examples

The [lessons for the ESP32-S3 N16R8](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/README.md) go from simple to complex: printing to the console, chip information, the RGB LED and a rainbow, the BOOT button, a touch pin, PSRAM, NVS, PWM, a potentiometer, a servo, sound over I²S and over PWM, a Wi-Fi scan, a web page, an NTP clock, a USB keyboard and the LED colour over BLE. The [lessons with a screen](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial_screen/README.md) draw an animation and an analog clock on a round display; they need ESP-IDF 5.5 or later.
