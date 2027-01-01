# API reference

[Русская версия](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/docs/reference-ru.md)

*Every command and class of DGX Tcl Extra: options, defaults, return values and errors. How the component works and why, with examples, is told in the [README](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README.md); the Tcl language itself is described in the [Tcl reference of DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-reference-en.md).*

## How to read this reference

A synopsis shows a call as it is written in a script. A word in `?…?` may be left out; `obj` stands for the name of an object. Options are given as `-name value` in any order after the positional arguments; a flag is `-name` alone, and leaving it out turns it off. The tables give each option's type and default:

| Type | What the value is |
| --- | --- |
| integer | a Tcl integer, 32 bits |
| number | an integer or a float |
| boolean | `0`, `1`, `true`, `false` and the other Tcl booleans |
| flag | no value: the option is on when it is written |
| bytes | a byte string, for example from `binary format`; NUL bytes and invalid UTF-8 pass unchanged |
| text | a string |
| list | a Tcl list |
| one of `a`, `b` | one of the words listed |

When the script computes whether a flag is on, write the flag after the word `-options`, where every option has a value: `mq publish $topic $text -qos 1 -options -retain $keep`.

Each class is a TclOO class: an object is made with `create name` or `new` and removed with `destroy`, and a Tcl class may inherit from it. Wrong options and value types known at build time are reported by the `dgx_tclc` compiler.

**Errors.** A failure raises a Tcl error. An error of ESP-IDF or of the component has `-errorcode {ESP_ERR name number}`, for example `{ESP_ERR ESP_ERR_TIMEOUT 263}`, and a Modbus device exception `{MODBUS name code}`. The lists of errors below name the codes by their ESP-IDF names. A few errors that are not about the hardware, such as a call from a script that cannot wait, are plain Tcl errors without an error code; their sections say so.

**Waiting.** A method marked as waiting pauses only its script while a task of the component does the work; other scripts and the program go on. Its `-timeout ms` limits the wait. Each method's section gives its default and which of `0` (check and return at once) and `-1` (no limit) it accepts.

**Notifications.** A callback method such as `on_data` is called in a subclass when the object was created with `-notify` (or `-events`) and the program has given the interpreter a message ring (`dgx_tcl_ring_init()`, the `ring` field of the configuration).

## Contents

- Chip, memory and storage: [`esp`](#esp), [`crypto`](#crypto), [`nvs`](#nvs), [`buffer`](#buffer)
- Peripherals: [`ds18b20`](#ds18b20), [`adc`](#adc), [`pwm`](#pwm), [`servo`](#servo), [`i2c_bus`](#i2c_bus), [`i2c_device`](#i2c_device), [`spi_bus`](#spi_bus), [`spi_device`](#spi_device), [`uart`](#uart), [`uart_rs485`](#uart_rs485), [`modbus_rtu_client`](#modbus_rtu_client), [`led_strip`](#led_strip), [`touch`](#touch), [`pcnt`](#pcnt), [`rmt_tx`](#rmt_tx), [`rmt_rx`](#rmt_rx), [`mcpwm`](#mcpwm), [`twai`](#twai), [PCM resources](#pcm-resources), [`i2s_tx`](#i2s_tx), [`es8311`](#es8311), [`pwm_audio`](#pwm_audio), [`sounds`](#sounds), [`mixer`](#mixer), [`mp3_player`](#mp3_player), [`i2s_rx`](#i2s_rx), [`camera`](#camera), [`usb_hid_keyboard`](#usb_hid_keyboard)
- Network: [`wifi_station`](#wifi_station), [`wifi_ap`](#wifi_ap), [`captive_dns`](#captive_dns), [`esp_now`](#esp_now), [`http_server`](#http_server), [`mdns`](#mdns), [`clock`](#clock), [`sntp`](#sntp), [`json`](#json), [`http_client`](#http_client), [`mqtt_client`](#mqtt_client), [`tcp_socket`](#tcp_socket), [`udp_socket`](#udp_socket), [`websocket_client`](#websocket_client), [`modbus_tcp_client`](#modbus_tcp_client)
- Bluetooth: [`ble_server`](#ble_server), [`ble_service`](#ble_service), [`ble_characteristic`](#ble_characteristic), [`ble_client`](#ble_client)


## esp

Information about the chip, restart, deep sleep, a watchdog, and bytes that outlive all of them.

Always built.

### esp info

Returns information about the chip, its memory and its flash.

On the `linux` target `chip` is `linux`, `mac` is the address of the first network interface of the computer, `flash_bytes` the size of the file ESP-IDF keeps the flash in, and `cpu_mhz` the highest clock of the processor. There is no PSRAM, and the sizes of the heap are numbers of ESP-IDF that never change.

```
esp info
```

Takes no arguments.

**Returns:** a dictionary (a flat list of key and value) with these keys, in this order:

| Key | Value |
| --- | --- |
| `chip` | the target name from `CONFIG_IDF_TARGET`, for example `esp32s3` |
| `mac` | the factory MAC address from eFuse, six lowercase hex pairs separated by colons |
| `revision` | the chip revision as major × 100 + minor |
| `cores` | the number of CPU cores |
| `cpu_mhz` | the current CPU clock in MHz |
| `flash_bytes` | the flash size in bytes |
| `psram_bytes` | the PSRAM size in bytes; 0 if the build has no PSRAM support or PSRAM is not initialized |
| `heap_internal_total` | the total size of the internal 8-bit capable heap in bytes |
| `heap_internal_free` | the free internal 8-bit capable heap in bytes |
| `psram_free` | the free 8-bit capable PSRAM heap in bytes; 0 without PSRAM |

**Waits:** no.

**Errors:** the error of `esp_flash_get_size()` or `esp_efuse_mac_get_default()`, passed through.

### esp firmware

Returns information about the firmware that runs, from the description ESP-IDF puts into it.

```
esp firmware
```

Takes no arguments.

**Returns:** a dictionary with these keys, in this order:

| Key | Value |
| --- | --- |
| `name` | the name of the project, from `project()` of its `CMakeLists.txt` |
| `version` | the version of the project: `PROJECT_VER`, the text of `version.txt`, or what `git describe` gives |
| `idf` | the version of ESP-IDF, for example `v5.5.4` |
| `built` | when the firmware was built, in seconds since 1970, as `clock seconds` counts them: an `int64_t`; 0 when the firmware holds no date |

- The firmware holds the date and time as the clock of the computer showed them, without a time zone. `built` takes them as local time of the program, so `clock format` shows the same digits after `clock timezone`, and the seconds are right when both are in one zone.
- It is the time when ESP-IDF compiled the description. A build that compiles only what has changed may leave it as it was; `idf.py fullclean` before the build makes it new.
- The firmware holds no date with `CONFIG_APP_REPRODUCIBLE_BUILD` on or `CONFIG_APP_COMPILE_TIME_DATE` off.

```tcl
set firmware [esp firmware]
puts "[dict get $firmware name] [dict get $firmware version]"
puts [clock format [dict get $firmware built] -format {%Y-%m-%d %H:%M}]
```

**Waits:** no.

**Errors:** none of its own.

### esp restart

```
esp restart
```

Restarts the chip, after what the scripts have printed has gone out. The shutdown handlers of the program run, as with `esp_restart()`.

**Returns:** never. On the `linux` target the program ends.

### esp reset_reason

```
esp reset_reason
```

**Returns:** why the chip has started this time:

| Value | Reason |
| --- | --- |
| `power_on` | the power was turned on |
| `external` | the reset pin, on the chips that tell it from the power |
| `restart` | `esp restart` or `esp_restart()` |
| `panic` | an exception or `abort()` |
| `watchdog` | `esp watchdog`, or the task watchdog of ESP-IDF |
| `interrupt_watchdog`, `other_watchdog` | the other watchdogs of the chip |
| `deep_sleep` | the end of a deep sleep |
| `brownout` | the supply voltage fell too low |
| `usb`, `jtag` | the USB peripheral or a debugger |
| `unknown` | anything else |

**Waits:** no.

### esp deep_sleep

```
esp deep_sleep ?-time ms? ?-pins list? ?-level low|high? ?-pull boolean?
```

Puts the chip into deep sleep. RAM is lost: after waking up the program starts from the beginning. At least one of `-time` and `-pins` is needed.

- `-time` (0): wakes the chip after so many milliseconds; 0: the time does not wake it.
- `-pins` (empty): a list of GPIOs that wake it. Only some GPIOs of a chip can: 0, 2, 4, 12-15, 25-27 and 32-39 on the ESP32, 0 to 5 on the ESP32-C3.
- `-level` (`low`): the level that wakes, on any of the pins. If a pin already has it, the chip wakes at once.
- `-pull` (1): turns on the internal resistor of each pin that keeps the opposite level. `false` leaves the pins to resistors on the board.

Wi-Fi and Bluetooth are not closed in order here: destroy their objects first, so the access point or the other device learns of it.

**Returns:** never. On the `linux` target the program ends.
**Errors:**
- `ESP_ERR_INVALID_ARG` without a source of waking up, for a negative time, or for a pin that cannot wake the chip.
- `ESP_ERR_NOT_SUPPORTED` for `-level low` with several pins on the ESP32, which can wake only when all of them are low; for `-pull false` on the ESP32-C2 and ESP32-C3 while `CONFIG_ESP_SLEEP_GPIO_ENABLE_INTERNAL_RESISTORS` is on, as it is by default; on a chip without deep sleep.
- Errors of the `esp_sleep_enable_...` functions, passed through.

### esp wakeup

```
esp wakeup
```

**Returns:** a dictionary with two keys. `causes` is a list of `timer`, `pins`, `touch` and `other`, `pins` a list of the GPIOs that woke the chip. Both are empty when the chip did not start from deep sleep.
**Waits:** no.

### esp watchdog

```
esp watchdog ms
```

Restarts the chip unless it is called again within `ms` milliseconds. Each call starts the count anew, and `esp watchdog 0` stops it. After such a restart `esp reset_reason` is `watchdog`. There is one watchdog for all the scripts of the program. It outlives the script that started it and the interpreter: an error that ends the script leaves nobody to feed it, and the chip restarts.

The restart is immediate, without the shutdown handlers of the program.

**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for a negative time; `ESP_ERR_NO_MEM`.

### esp rtc_write

```
esp rtc_write data
```

Keeps `data` (bytes) in the RTC memory of the chip, in place of what was there. They survive deep sleep and a restart of any kind, but not a loss of power. The largest size is `CONFIG_DGX_TCL_EXTRA_RTC_BYTES`, 256 by default.

**Waits:** no.
**Errors:** `ESP_ERR_INVALID_SIZE` for too many bytes; `ESP_ERR_NOT_SUPPORTED` on the ESP32-C2 and ESP32-C61, which have no such memory, or when the option is 0.

### esp rtc_read

```
esp rtc_read
```

**Returns:** the bytes kept by `esp rtc_write`; empty when there are none. A checksum tells them from what the memory holds after the power is turned on. On the `linux` target they are gone when the program ends.
**Waits:** no.
**Errors:** `ESP_ERR_NOT_SUPPORTED`, as for `esp rtc_write`.

## crypto

SHA-256, HMAC-SHA-256 and random bytes.

Always built. Works the same on the `linux` target.

The words `data`, `key`, `a` and `b` are bytes. Text of ASCII characters will do; a character above U+00FF is an error of Tcl.

### sha256

```
crypto sha256 data
```

**Returns:** the 32 bytes of the SHA-256 digest.
**Waits:** no.
**Errors:** `ESP_FAIL` when mbedTLS fails.

### hmac

```
crypto hmac key data
```

**Returns:** the 32 bytes of HMAC-SHA-256 (RFC 2104) of `data` with `key`, which has any length but 0.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for an empty key; `ESP_FAIL` when mbedTLS fails.

### equal

```
crypto equal a b
```

**Returns:** boolean, whether the bytes are the same. The time does not depend on where they differ, so it gives away nothing about a signature being checked.
**Waits:** no.

### random

```
crypto random count
```

**Returns:** `count` random bytes, 1 to 4096, from `esp_fill_random()`. They are fit for keys while Wi-Fi or Bluetooth is on; without a radio ESP-IDF calls them pseudo-random.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for a count out of range; `ESP_ERR_NO_MEM`.

## nvs

An open namespace in the default NVS partition. Values are 32-bit integers, text strings and byte blobs.

Always built.

### Constructor

```
nvs create name -namespace text ?-readonly?
nvs new -namespace text ?-readonly?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-namespace` | text | required | The namespace name. Must not be empty and must not contain a NUL byte. NVS limits names to 15 characters. |
| `-readonly` | flag | off | Open the namespace for reading only. Writes then fail with the NVS error. |

The constructor calls `nvs_flash_init()` first. On an already initialized partition this does nothing. A partition that cannot be initialized (for example, one that is full or has a newer format) is not erased: the error goes to the script, and the application must recover the partition.

Errors:

- `ESP_ERR_INVALID_ARG` when the namespace is empty or contains a NUL byte.
- `ESP_ERR_NO_MEM`.
- Errors of `nvs_flash_init()` and `nvs_open()`, passed through. For example, `ESP_ERR_NVS_NOT_FOUND` when `-readonly` names a namespace that does not exist yet.

`destroy` closes the handle. It does not commit.

### get_int

```
obj get_int key ?fallback?
```

Reads a 32-bit signed integer. `fallback` (integer, default 0) is returned when the key does not exist.

**Returns:** integer.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when the key contains a NUL byte; `ESP_ERR_NVS_TYPE_MISMATCH` when the key exists with another type; other NVS errors passed through.

### get_string

```
obj get_string key ?fallback?
```

Reads a text string. `fallback` (text, default empty) is returned when the key does not exist.

**Returns:** text.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when the key contains a NUL byte; `ESP_ERR_NVS_TYPE_MISMATCH` when the key exists with another type; `ESP_ERR_NO_MEM`; other NVS errors passed through.

### get_bytes

```
obj get_bytes key ?fallback?
```

Reads a blob. `fallback` (bytes, default empty) is returned when the key does not exist.

**Returns:** bytes; empty for an empty blob.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when the key contains a NUL byte; `ESP_ERR_NVS_TYPE_MISMATCH` when the key exists with another type; `ESP_ERR_NO_MEM`; other NVS errors passed through.

### set_int

```
obj set_int key value
```

Writes `value` (integer, 32-bit signed) under `key`.

**Returns:** nothing.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when the key contains a NUL byte; NVS errors passed through (for example `ESP_ERR_NVS_READ_ONLY`).

### set_string

```
obj set_string key value
```

Writes `value` (text) under `key`. Text with a NUL byte must be stored with `set_bytes`.

**Returns:** nothing.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when the key or the value contains a NUL byte; NVS errors passed through.

### set_bytes

```
obj set_bytes key value
```

Writes `value` (bytes, any content) as a blob under `key`.

**Returns:** nothing.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when the key contains a NUL byte; NVS errors passed through.

### erase

```
obj erase key
```

Removes `key`. A missing key is not an error.

**Returns:** nothing.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when the key contains a NUL byte; other NVS errors passed through.

### commit

```
obj commit
```

Calls `nvs_commit()` for the namespace.

**Returns:** nothing.
**Waits:** no.
**Errors:** NVS errors passed through.

## buffer

A block of bytes allocated outside the interpreter's memory, in internal RAM or in PSRAM. The bytes are zeroed on creation and freed by `destroy`.

Always built.

### Constructor

```
buffer create name -size integer ?-memory internal|psram?
buffer new -size integer ?-memory internal|psram?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-size` | integer | required | The size in bytes, 1 or more. The default 0 is rejected. |
| `-memory` | one of `internal`, `psram` | `internal` | Where to allocate: internal 8-bit capable RAM or PSRAM. |

Errors:

- `ESP_ERR_INVALID_ARG` when `-size` is 0 or negative.
- `ESP_ERR_NO_MEM` when the memory cannot be allocated, including `-memory psram` on a chip or build without PSRAM.

In the methods below, `offset` is a byte position from 0 to the size, and every range must lie inside the buffer.

### size

```
obj size
```

**Returns:** integer, the size in bytes.
**Waits:** no.

### read

```
obj read offset count
```

Reads `count` bytes starting at `offset`. `count` must be 0 or more.

**Returns:** bytes, exactly `count` of them; empty for 0.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when `count` is negative or the range does not fit in the buffer.

### write

```
obj write offset data
```

Copies `data` (bytes) into the buffer at `offset`.

**Returns:** nothing.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when the data does not fit between `offset` and the end of the buffer.

### fill

```
obj fill data ?-offset integer? ?-count integer?
```

Repeats the pattern `data` (bytes) over `count` bytes starting at `offset`. The last copy of the pattern is cut short if `count` is not a multiple of its length. `-offset` defaults to 0. `-count` defaults to -1, which means "to the end of the buffer"; 0 fills nothing.

**Returns:** nothing.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when `-offset` is outside the buffer, `-count` is below -1, the range does not fit, or `data` is empty and the count is not 0.

### sum

```
obj sum ?-offset integer? ?-count integer?
```

Adds the bytes of the range as unsigned values, modulo 2³². `-offset` defaults to 0; `-count` defaults to -1, "to the end of the buffer".

**Returns:** integer. The 32-bit sum is returned as a signed 32-bit value, so a sum of 2³¹ or more comes out negative.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when `-offset` is outside the buffer, `-count` is below -1, or the range does not fit.

## ds18b20

DS18B20 thermometers on a 1-Wire line: one or many on one GPIO. The DS1822 and DS28EA00 are read the same way.

Option: `CONFIG_DGX_TCL_EXTRA_DS18B20`.

The sensors need three wires, the supply included: power taken from the data line is not supported. The line needs a pull-up resistor, 4.7 kΩ as a rule. The object works in the task shared by the buses, and interrupts of its core are off for up to 70 µs at a time while it does.

On the `linux` target the environment variable `DGX_DS18B20` gives the temperatures of the sensors, `"21.5 -10.125"` for two of them; without it there are none.

### Constructor

```
ds18b20 create name ?-option value? ...
ds18b20 new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | GPIO of the line. |
| `-resolution` | integer | 12 | Bits of a measurement, 9 to 12: steps of 0.5, 0.25, 0.125 and 0.0625 °C. |
| `-pullup` | boolean | 1 | Turn on the internal pull-up resistor. It is weak and does for one sensor on a short wire at most. |

Errors: `ESP_ERR_INVALID_ARG` for a pin that is not an output or a resolution out of range; `ESP_ERR_NO_MEM`.

### search

```
obj search
```

**Returns:** a list of the addresses of all devices on the line, each 16 hexadecimal digits beginning with the family: `28` for a DS18B20. Empty when nobody answers.
**Waits:** yes, about 15 ms for each device. Not allowed in a light context.
**Errors:**
- `ESP_ERR_INVALID_STATE` when the line stays low, being shorted or without a pull-up; while another call of the object runs; or when the object is destroyed.
- `ESP_ERR_INVALID_CRC` or `ESP_ERR_INVALID_RESPONSE` for three spoilt attempts in a row.
- `ESP_ERR_INVALID_SIZE` for more than 64 devices.
- `ESP_ERR_NO_MEM`.

### read

```
obj read ?address?
```

Measures the temperature by the sensor with this address, or by the only sensor of the line when there is no address.

**Returns:** a float, in degrees Celsius. 85.0 is also what a sensor holds after its power is turned on: it means that the supply was lost during the measurement.
**Waits:** yes, for the measurement: 0.1 s at 9 bits and 0.2, 0.4 and 0.8 s at 10, 11 and 12. Not allowed in a light context.
**Errors:** `ESP_ERR_NOT_FOUND` when no sensor answers; `ESP_ERR_INVALID_ARG` for an address with a wrong length or checksum; `ESP_ERR_NOT_SUPPORTED` for an address of another kind of device; `ESP_ERR_INVALID_CRC` for three spoilt readings in a row, or when several sensors answer a call without an address; `ESP_ERR_INVALID_STATE` as for `search`; `ESP_ERR_NO_MEM`.

### read_all

```
obj read_all
```

Finds the thermometers of the line and measures by all of them at once.

**Returns:** a dictionary from the addresses to the temperatures. Empty when there are none.
**Waits:** as `search` and `read` together, once for all the sensors.
**Errors:** those of `search`; `ESP_ERR_NOT_FOUND` or `ESP_ERR_INVALID_CRC` when a sensor found does not answer.

## adc

One analog input read through the ESP-IDF oneshot ADC driver. All `adc` objects on one ADC unit share that unit's driver; each configures its own channel.

Always built on chips with an ADC driver (`CONFIG_SOC_ADC_SUPPORTED`). The ESP32-H21 has none, so it has no `adc`.

On the `linux` target every input reads 0, and `millivolts` returns 0.

### Constructor

```
adc create name -pin integer ?-atten number?
adc new -pin integer ?-atten number?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | The GPIO number of an ADC input. The default -1 is rejected. |
| `-atten` | number | 12.0 | The input attenuation in dB: exactly 0, 2.5, 6 or 12. |

The channel is configured at the chip's default bit width.

Errors:

- `ESP_ERR_INVALID_ARG` when `-pin` is not a valid GPIO.
- A plain error (without the `ESP_ERR` code) `attenuation must be 0, 2.5, 6 or 12 dB` for any other attenuation.
- `ESP_ERR_INVALID_STATE` when another `adc` object already uses the same channel.
- `ESP_ERR_NO_MEM`.
- Errors of the driver passed through: from `adc_oneshot_io_to_channel()` when the pin is not an ADC input, and from creating the unit or configuring the channel.

### read

```
obj read
```

Takes one raw sample.

**Returns:** integer, the raw conversion result.
**Waits:** no.
**Errors:** errors of `adc_oneshot_read()` passed through.

### millivolts

```
obj millivolts
```

Takes one sample and converts it to millivolts with the ESP-IDF calibration. The calibration is created on the first call and kept: curve fitting where the chip supports it, otherwise line fitting. On the ESP32, line fitting uses a reference of 1100 mV when eFuse holds no calibration values.

**Returns:** integer, millivolts.
**Waits:** no.
**Errors:** `ESP_ERR_NOT_SUPPORTED` when the chip has no calibration scheme; errors of creating the calibration, of `adc_oneshot_read()` and of `adc_cali_raw_to_voltage()` passed through.

## pwm

One PWM output on an LEDC channel in the low-speed group. Channels with the same frequency and resolution share an LEDC timer.

Always built.

On the `linux` target the signal goes nowhere; the frequency and the duty are checked as on a chip with an 80 MHz clock of LEDC.

### Constructor

```
pwm create name -pin integer ?-channel integer? ?-timer integer? ?-frequency integer? ?-resolution integer? ?-duty number?
pwm new -pin integer ?-channel integer? ?-timer integer? ?-frequency integer? ?-resolution integer? ?-duty number?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | An output-capable GPIO. The default -1 is rejected. |
| `-channel` | integer | -1 | The LEDC channel, from 0 to the chip's channel count minus 1. -1 picks the first channel not taken by another `pwm` object. |
| `-timer` | integer | -1 | The LEDC timer, from 0 to the chip's timer count minus 1. -1 picks a timer already running at the same frequency and resolution, otherwise a free one. A given timer is accepted if it is free or runs at the same frequency and resolution. |
| `-frequency` | integer | 1000 | The frequency in Hz, above 0. |
| `-resolution` | integer | 10 | The duty resolution in bits, from 1 to the chip's LEDC timer width. |
| `-duty` | number | 0.0 | The initial duty cycle in percent, 0 to 100. |

Automatic picking only knows the channels and timers taken by `pwm` objects (and the classes built on them). If other code uses LEDC too, give `-channel` and `-timer` explicitly.

Errors:

- `ESP_ERR_INVALID_ARG` when an option is outside its range.
- `ESP_ERR_INVALID_STATE` when the pin is already used by another `pwm` object, the given channel is taken, no channel is free, the given timer runs at another frequency or resolution, or no suitable timer is free.
- `ESP_ERR_NO_MEM`.
- Errors of `ledc_timer_config()` and `ledc_channel_config()` passed through, for example when the frequency cannot be reached at the resolution.

`destroy` stops the output at low level, resets the pin, and pauses the timer when no other object uses it.

### duty

```
obj duty percent
```

Sets the duty cycle, `percent` from 0 to 100 (number). The value is rounded to the nearest step of (2^resolution − 1). 100 holds the output high constantly. The call also restarts an output halted by `stop`.

**Returns:** nothing.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when `percent` is outside 0 to 100; LEDC errors passed through.

### frequency

```
obj frequency
```

**Returns:** integer, the frequency of the channel's timer in Hz as reported by `ledc_get_freq()`. It can differ slightly from the requested value.
**Waits:** no.

### stop

```
obj stop ?-level bool?
```

Halts the PWM signal and holds the output at `-level` (default 0, low). `duty` starts it again.

**Returns:** nothing.
**Waits:** no.
**Errors:** LEDC errors passed through.

## servo

A hobby servo driven by PWM. `servo` is a Tcl class (`tcl/servo.tcl`) that inherits from `pwm`. It runs at 50 Hz with 14-bit resolution and starts with duty 0, so the output has no pulses until the first `angle`. All methods of `pwm` (`duty`, `frequency`, `stop`) are available.

Always available with `pwm`. The file is not loaded by the interpreter: it is compiled into the same module as the script that uses it, by naming both files in `dgx_tcl_need()`:

```cmake
idf_component_get_property(extra_dir jef-sure__dgx-tcl-extra COMPONENT_DIR)
dgx_tcl_need(app.tcl "${extra_dir}/tcl/servo.tcl")
```

### Constructor

```
servo create name -pin integer ?-channel integer? ?-timer integer? ?-min_us integer? ?-max_us integer?
servo new -pin integer ?-channel integer? ?-timer integer? ?-min_us integer? ?-max_us integer?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | Passed to `pwm`. The default -1 is rejected there. |
| `-channel` | integer | -1 | Passed to `pwm`. |
| `-timer` | integer | -1 | Passed to `pwm`. |
| `-min_us` | integer | 1000 | The pulse width at 0 degrees, in microseconds. |
| `-max_us` | integer | 2000 | The pulse width at 180 degrees, in microseconds. |

The pulse limits must satisfy 0 < `-min_us` < `-max_us` < 20000. The constructor accepts no other options; `-frequency`, `-resolution` and `-duty` of `pwm` are fixed.

Errors (plain Tcl errors, without the `ESP_ERR` code):

- `servo options must be option-value pairs` for an odd number of arguments.
- `unknown servo option: <option>` for any other option.
- `servo pulse limits must satisfy 0 < min_us < max_us < 20000` when a limit is not an integer or the limits are out of order.

Errors of the `pwm` constructor come through unchanged.

### angle

```
obj angle degrees
```

Sets the position, `degrees` a number from 0 to 180. The pulse width is `min_us + (max_us − min_us) × degrees / 180` microseconds, set as a duty of `pulse / 200` percent of the 20 ms period.

**Returns:** nothing.
**Waits:** no.
**Errors:** the plain error `servo angle must be between 0 and 180 degrees` when `degrees` is not a number or is outside the range; errors of `pwm duty` passed through.

## i2c_bus

An I²C master bus on the ESP-IDF `i2c_master` driver. Devices on the bus are `i2c_device` objects. Transfers run in a task of the component shared with SPI and other peripherals; the calling script pauses until the transfer ends.

Always built.

On the `linux` target the bus has no devices: `probe` returns 0 for every address.

### Constructor

```
i2c_bus create name -sda integer -scl integer ?-port integer? ?-pullup bool?
i2c_bus new -sda integer -scl integer ?-port integer? ?-pullup bool?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-sda` | integer | required | The SDA pin, an output-capable GPIO. The default -1 is rejected. |
| `-scl` | integer | required | The SCL pin, an output-capable GPIO different from `-sda`. The default -1 is rejected. |
| `-port` | integer | -1 | The I²C port, from 0 to the chip's port count minus 1. -1 lets the driver pick a free port. |
| `-pullup` | boolean | 1 | Enable the internal pull-ups on both lines. |

Errors:

- `ESP_ERR_INVALID_ARG` when a pin is invalid, the pins are equal, or `-port` is out of range.
- `ESP_ERR_NO_MEM`.
- Errors of `i2c_new_master_bus()` passed through, for example when the port is busy or no port is free.

`destroy` removes the object, but the driver is deleted only after every `i2c_device` on the bus is destroyed and every started transfer has finished.

### probe

```
obj probe address ?-timeout ms?
```

Checks whether a device acknowledges `address` (integer, 0 to 0x7f). `-timeout` (default 100 ms) is passed to the driver and must be 0 or more; -1 is not accepted.

**Returns:** boolean, 1 if the device answers, 0 if it does not.
**Waits:** yes, until the probe ends.
**Errors:** `ESP_ERR_INVALID_ARG` for an address out of range or a negative timeout; `ESP_ERR_NO_MEM`; driver errors other than "not found" passed through, for example `ESP_ERR_TIMEOUT`. Called where the script cannot pause (a light context), it fails with the plain error `I2C transactions require a script that can wait`.

## i2c_device

A device with a 7-bit address on an `i2c_bus`. The device keeps its bus alive until the device is destroyed.

Always built.

On the `linux` target nobody answers, and every transfer raises the error of a missing device, `ESP_ERR_INVALID_STATE`.

### Constructor

```
i2c_device create name -bus i2c_bus -address integer ?-frequency integer?
i2c_device new -bus i2c_bus -address integer ?-frequency integer?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-bus` | object of class `i2c_bus` | required | The bus the device is on. |
| `-address` | integer | required | The 7-bit address, 0 to 0x7f. The default -1 is rejected. |
| `-frequency` | integer | 100000 | The SCL frequency for this device in Hz, above 0. |

Errors:

- `ESP_ERR_INVALID_ARG` when `-bus` is missing or an option is out of range.
- `ESP_ERR_INVALID_STATE` when a transfer is running on the bus at that moment. Retry after it ends.
- `ESP_ERR_NO_MEM`.
- Errors of `i2c_master_bus_add_device()` passed through.

If `destroy` comes while a transfer runs on the bus, the device is removed from the driver after the transfer.

In all three methods below, `-timeout` (default 100 ms) is the driver timeout of the transaction and must be 0 or more; -1 is not accepted. The time spent waiting in the queue behind other transfers does not count. If the waiting script is ended before the transfer starts, the transfer does not run.

### read

```
obj read count ?-timeout ms?
```

Reads `count` bytes, 1 or more.

**Returns:** bytes, exactly `count` of them.
**Waits:** yes, until the transfer ends.
**Errors:** `ESP_ERR_INVALID_ARG` when `count` is 0 or negative or the timeout is negative; `ESP_ERR_NO_MEM`; driver errors passed through, for example `ESP_ERR_TIMEOUT`. In a light context: the plain error `I2C transactions require a script that can wait`.

### write

```
obj write data ?-timeout ms?
```

Writes `data` (bytes, not empty).

**Returns:** nothing.
**Waits:** yes, until the transfer ends.
**Errors:** `ESP_ERR_INVALID_ARG` when `data` is empty or the timeout is negative; `ESP_ERR_NO_MEM`; driver errors passed through. In a light context: the plain error `I2C transactions require a script that can wait`.

### transfer

```
obj transfer data count ?-timeout ms?
```

Writes `data` (bytes), then, after a repeated start, reads `count` bytes. With empty `data` it only reads; with `count` 0 it only writes. Both empty is an error.

**Returns:** bytes, exactly `count` of them; nothing when `count` is 0.
**Waits:** yes, until the transfer ends.
**Errors:** `ESP_ERR_INVALID_ARG` when `count` is negative, both `data` and `count` are empty, or the timeout is negative; `ESP_ERR_NO_MEM`; driver errors passed through. In a light context: the plain error `I2C transactions require a script that can wait`.

## spi_bus

An SPI master bus on the ESP-IDF `spi_master` driver, with DMA channel chosen automatically. Devices on the bus are `spi_device` objects. The class has no methods besides `destroy`.

Always built.

### Constructor

```
spi_bus create name -sclk integer ?-host integer? ?-mosi integer? ?-miso integer? ?-max_transfer integer?
spi_bus new -sclk integer ?-host integer? ?-mosi integer? ?-miso integer? ?-max_transfer integer?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-host` | integer | 2 | The SPI peripheral number: 2 for SPI2, 3 for SPI3 where the chip has it. |
| `-mosi` | integer | -1 | The MOSI pin, an output-capable GPIO; -1 when the bus only reads. |
| `-miso` | integer | -1 | The MISO pin, a valid GPIO; -1 when the bus only writes. |
| `-sclk` | integer | required | The clock pin, an output-capable GPIO. The default -1 is rejected. |
| `-max_transfer` | integer | 4092 | The largest transfer in bytes, above 0. Longer transfers on the bus's devices are rejected. |

At least one of `-mosi` and `-miso` must be given, and the pins must be different.

Errors:

- `ESP_ERR_INVALID_ARG` when `-host` is out of range, a pin is invalid, both data lines are -1, pins coincide, or `-max_transfer` is 0 or negative.
- `ESP_ERR_NO_MEM`.
- Errors of `spi_bus_initialize()` passed through, for example `ESP_ERR_INVALID_STATE` when the host is already in use.

`destroy` removes the object, but the driver is freed only after every `spi_device` on the bus is destroyed and every started transfer has finished.

## spi_device

A device on an `spi_bus`. The device keeps its bus alive until it is destroyed. Transfers run in the shared peripheral task; the calling script pauses until the transfer ends. There is no timeout.

Always built.

On the `linux` target what is written goes nowhere, and what is read is zeros.

### Constructor

```
spi_device create name -bus spi_bus ?-cs integer? ?-frequency integer? ?-mode integer?
spi_device new -bus spi_bus ?-cs integer? ?-frequency integer? ?-mode integer?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-bus` | object of class `spi_bus` | required | The bus the device is on. |
| `-cs` | integer | -1 | The chip select pin, an output-capable GPIO. -1 when the program drives chip select itself. |
| `-frequency` | integer | 1000000 | The clock frequency in Hz, above 0. |
| `-mode` | integer | 0 | The SPI mode, 0 to 3. |

Errors:

- `ESP_ERR_INVALID_ARG` when `-bus` is missing or an option is out of range.
- `ESP_ERR_NO_MEM`.
- Errors of `spi_bus_add_device()` passed through, for example when the bus has no free chip select slot.

If the waiting script is ended before a transfer starts, the transfer does not run.

### read

```
obj read count
```

Reads `count` bytes (0 to the bus's `-max_transfer`) while sending zero bytes.

**Returns:** bytes, exactly `count` of them; empty for 0.
**Waits:** yes, until the transfer ends; `count` 0 returns at once.
**Errors:** `ESP_ERR_INVALID_ARG` when `count` is negative or above `-max_transfer`; `ESP_ERR_NO_MEM`; driver errors passed through. In a light context: the plain error `SPI transactions require a script that can wait`.

### write

```
obj write data
```

Sends `data` (bytes, up to `-max_transfer`) and ignores what comes back.

**Returns:** nothing.
**Waits:** yes, until the transfer ends; empty `data` returns at once.
**Errors:** `ESP_ERR_INVALID_ARG` when `data` is longer than `-max_transfer`; `ESP_ERR_NO_MEM`; driver errors passed through. In a light context: the plain error `SPI transactions require a script that can wait`.

### transfer

```
obj transfer data
```

Sends `data` (bytes, up to `-max_transfer`) and receives the same number of bytes at the same time (full duplex).

**Returns:** bytes, as many as `data` has; empty for empty `data`.
**Waits:** yes, until the transfer ends; empty `data` returns at once.
**Errors:** as for `write`.

## uart

A UART port on the ESP-IDF UART driver. Received bytes go to a driver buffer; transmitted bytes go straight to the hardware FIFO (there is no transmit buffer). A port can have one read and one write in progress at the same time. Reads and writes that wait poll the driver every millisecond from the paused script; no extra task is involved.

Always built.

On the `linux` target the serial port is the one `DGX_UART<n>` names in the environment, and the pins are only checked; the constructor raises `ESP_ERR_NOT_FOUND`, `ESP_ERR_NOT_ALLOWED`, `ESP_ERR_INVALID_ARG` (not a serial port) or `ESP_FAIL` when it does not open.

### Constructor

```
uart create name -port integer ?-tx integer? ?-rx integer? ?-baud integer? ?-bits integer? ?-parity none|even|odd? ?-stop one|two? ?-rx_buffer integer? ?-notify?
uart new -port integer ?-tx integer? ?-rx integer? ?-baud integer? ?-bits integer? ?-parity none|even|odd? ?-stop one|two? ?-rx_buffer integer? ?-notify?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-port` | integer | required | The UART port, from 0 to the chip's port count minus 1. The default -1 is rejected. |
| `-tx` | integer | -1 | The TX pin, an output-capable GPIO. -1 leaves the TX pin routing unchanged. |
| `-rx` | integer | -1 | The RX pin, a valid GPIO. -1 leaves the RX pin routing unchanged. |
| `-baud` | integer | 115200 | The baud rate, above 0. |
| `-bits` | integer | 8 | Data bits, 5 to 8. |
| `-parity` | one of `none`, `even`, `odd` | `none` | Parity. |
| `-stop` | one of `one`, `two` | `one` | Stop bits. |
| `-rx_buffer` | integer | 1024 | The receive buffer in bytes. Must be larger than the port's hardware FIFO. |
| `-notify` | flag | off | Call `on_data` when bytes arrive. Needs a message ring in the interpreter's configuration. |

At least one of `-tx` and `-rx` must be given, and they must be different. There is no hardware flow control.

Errors:

- `ESP_ERR_INVALID_ARG` when an option is out of range, both pins are -1, or the pins are equal.
- `ESP_ERR_INVALID_STATE` when a UART driver is already installed on the port (by another object, `uart_rs485`, or the program).
- A plain error `UART notifications need a Tcl message ring` for `-notify` without a ring.
- `ESP_ERR_NO_MEM`.
- Errors of the UART driver passed through.

On `destroy`, the driver is deleted once no read or write of the object is in progress. A read or write still waiting when its object is destroyed fails with `ESP_ERR_INVALID_STATE`.

### available

```
obj available
```

**Returns:** integer, the number of received bytes waiting in the buffer.
**Waits:** no.
**Errors:** driver errors passed through.

### read

```
obj read count ?-timeout ms?
```

Reads up to `count` bytes (0 or more). It returns when `count` bytes have arrived or the timeout expires, whichever is first.

**Returns:** bytes, between 0 and `count` of them; empty for `count` 0.
**Waits:** `-timeout` defaults to 0: take what is in the buffer and return at once. A positive value waits up to that many ms; -1 waits until `count` bytes arrive.
**Errors:** `ESP_ERR_INVALID_ARG` when `count` is negative or the timeout is below -1; `ESP_ERR_INVALID_STATE` when another read on the object is in progress, or the object is destroyed while waiting; `ESP_ERR_NO_MEM`; `ESP_FAIL` when the driver read fails. With a non-zero timeout in a light context: the plain error `UART reads with a timeout require a script that can wait`.

### write

```
obj write data ?-timeout ms?
```

Puts `data` (bytes) into the transmit FIFO as space frees up. It returns when all bytes are in the FIFO or the timeout expires; the last bytes may still be on the wire.

**Returns:** integer, the number of bytes placed in the FIFO; 0 for empty `data`.
**Waits:** `-timeout` defaults to 1000 ms. 0 places what fits now and returns; -1 waits until all bytes are placed.
**Errors:** `ESP_ERR_INVALID_ARG` when the timeout is below -1; `ESP_ERR_INVALID_STATE` when another write on the object is in progress, or the object is destroyed while waiting; `ESP_ERR_NO_MEM`; `ESP_FAIL` when the driver write fails. With a non-zero timeout in a light context: the plain error `UART writes with a timeout require a script that can wait`.

### flush

```
obj flush
```

Discards the received bytes in the buffer.

**Returns:** nothing.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_STATE` while a read is in progress; driver errors passed through.

### on_data (callback)

```
method on_data {count} { ... }
```

Defined by a subclass of `uart`. Called when the driver reports received data and the buffer is not empty. `count` is the number of bytes in the buffer at that moment, as decimal text; the method reads them itself, for example with `my read $count`.

Needs `-notify` and a message ring in the interpreter's configuration. The call is posted to the ring and runs as a new script at global level on the interpreter's next step. If the ring is full the notification is lost. An object whose class has no `on_data` is skipped.

## uart_rs485

A UART in RS-485 half-duplex mode: the RTS pin switches the direction of an external transceiver, and the receiver ignores the bytes the port sends. The object does one operation at a time: a read, a write or a flush. Writes run in the shared peripheral task; reads poll the receive buffer from the paused script every millisecond.

Option: `CONFIG_DGX_TCL_EXTRA_RS485`.

On the `linux` target the port is chosen as for `uart`, and the adapter switches the direction of the line.

### Constructor

```
uart_rs485 create name -port integer -tx integer -rx integer -rts integer ?-baud integer? ?-bits integer? ?-parity none|even|odd? ?-stop one|two? ?-rx_buffer integer? ?-tx_buffer integer? ?-invert_rts?
uart_rs485 new -port integer -tx integer -rx integer -rts integer ?-baud integer? ?-bits integer? ?-parity none|even|odd? ?-stop one|two? ?-rx_buffer integer? ?-tx_buffer integer? ?-invert_rts?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-port` | integer | required | The UART port, from 0 to the chip's port count minus 1. The default -1 is rejected. |
| `-tx` | integer | required | The TX pin, an output-capable GPIO. The default -1 is rejected. |
| `-rx` | integer | required | The RX pin, a valid GPIO. The default -1 is rejected. |
| `-rts` | integer | required | The direction pin, an output-capable GPIO. The default -1 is rejected. |
| `-baud` | integer | 115200 | The baud rate, above 0. |
| `-bits` | integer | 8 | Data bits, 5 to 8. |
| `-parity` | one of `none`, `even`, `odd` | `none` | Parity. |
| `-stop` | one of `one`, `two` | `one` | Stop bits. |
| `-rx_buffer` | integer | 1024 | The receive buffer in bytes. Must be larger than the port's hardware FIFO. |
| `-tx_buffer` | integer | 1024 | The transmit buffer in bytes. Must be larger than the port's hardware FIFO. |
| `-invert_rts` | flag | off | Invert the RTS signal, for a transceiver whose driver enable is active low. |

The four pins must all be different.

Errors:

- `ESP_ERR_INVALID_ARG` when an option is out of range or pins coincide.
- `ESP_ERR_INVALID_STATE` when a UART driver is already installed on the port.
- `ESP_ERR_NO_MEM`.
- Errors of the UART driver passed through. On failure the driver is not left installed.

On `destroy`, the driver is deleted once no operation of the object is in progress. A read still waiting when its object is destroyed fails with `ESP_ERR_INVALID_STATE`.

### write

```
obj write data ?-timeout ms?
```

Sends `data` (bytes) and returns after the last stop bit has left the line and the direction is switched back to receive.

**Returns:** integer, the number of bytes sent (all of `data`); 0 for empty `data`.
**Waits:** yes. `-timeout` defaults to 1000 ms and counts from the start of transmission. The frame is always sent to the end: if the timeout expires in the middle, the error comes after the frame. -1 means no limit; 0 is rejected.
**Errors:** `ESP_ERR_INVALID_ARG` when the timeout is 0 or below -1; `ESP_ERR_INVALID_STATE` when another operation is in progress, or the script or the object ended before or during the write; `ESP_ERR_TIMEOUT` when the frame finished after the deadline; `ESP_ERR_NO_MEM`; `ESP_FAIL` and driver errors passed through. In a light context: the plain error `RS-485 write requires a script that can wait`.

### read

```
obj read count ?-timeout ms?
```

Reads up to `count` bytes (0 or more). It returns when `count` bytes have arrived or the timeout expires, whichever is first.

**Returns:** bytes, between 0 and `count` of them; empty for `count` 0.
**Waits:** `-timeout` defaults to 0: take what is in the buffer and return at once. A positive value waits up to that many ms; -1 waits until `count` bytes arrive.
**Errors:** `ESP_ERR_INVALID_ARG` when `count` is negative or the timeout is below -1; `ESP_ERR_INVALID_STATE` when another operation is in progress, or the object is destroyed while waiting; `ESP_ERR_NO_MEM`; `ESP_FAIL` when the driver read fails. With a non-zero timeout in a light context: the plain error `RS-485 read requires a script that can wait`.

### available

```
obj available
```

**Returns:** integer, the number of received bytes waiting in the buffer.
**Waits:** no.
**Errors:** driver errors passed through.

### flush

```
obj flush
```

Discards the received bytes in the buffer.

**Returns:** nothing.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_STATE` while a read or a write is in progress; driver errors passed through.

## led_strip

An addressable RGB or RGBW LED strip driven by the Espressif `led_strip` driver on one RMT channel. The object keeps a frame buffer: `set` and `fill` change it, `show` sends it to the strip.

Option: `CONFIG_DGX_TCL_EXTRA_LED_STRIP`. Chips with RMT (`SOC_RMT_SUPPORTED`). Needs the `espressif/led_strip` component, which the component manager adds when the option is enabled.

On the `linux` target the commands work and light nothing.

### Constructor

```
led_strip create name ?-option value? ...
led_strip new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | Data GPIO. Must be an output-capable GPIO. One strip per pin. |
| `-count` | integer | 1 | Number of LEDs, at least 1. |
| `-model` | one of `ws2812`, `sk6812`, `ws2811` | `ws2812` | LED chip timing. |
| `-order` | one of `grb`, `rgb`, `grbw`, `rgbw` | `grb` | Order of color components on the wire. `grbw` and `rgbw` make an RGBW strip. |
| `-dma` | flag | off | Use DMA for the RMT channel. Not every chip has DMA for RMT. |

Errors:
- `ESP_ERR_INVALID_ARG` when `-pin` is not an output-capable GPIO or `-count` is less than 1.
- `ESP_ERR_INVALID_STATE` when another `led_strip` object already uses the pin.
- `ESP_ERR_NO_MEM` when the frame buffer (`-count` times 3 or 4 bytes) is larger than the largest free heap block, or an allocation fails.
- Errors of `led_strip_new_rmt_device()` are passed through (for example when no RMT channel is free, or `-dma` on a chip without RMT DMA).

### count

```
obj count
```

**Returns:** the number of LEDs, an integer. **Waits:** no.

### set

```
obj set index red green blue ?-white value?
```

Sets one LED in the frame buffer. The strip changes only at the next `show`. `index` is 0 to `count` - 1. Each component is 0 to 255. `-white` (default 0) must be 0 on an RGB strip.

**Returns:** empty. **Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when `index` or a component is out of range, or `-white` is not 0 on an RGB strip; `ESP_ERR_INVALID_STATE` while `show` or `clear` is sending a frame (from another script).

### fill

```
obj fill red green blue ?-white value?
```

Sets every LED in the frame buffer to one color. Ranges and errors as for `set`.

**Returns:** empty. **Waits:** no.

### show

```
obj show
```

Sends the frame buffer to the strip.

**Returns:** empty. **Waits:** yes, until the frame is sent; there is no timeout. The transfer runs in the shared peripheral task.
**Errors:** `ESP_ERR_INVALID_STATE` when a `show` or `clear` of this object is already in progress; `ESP_ERR_NO_MEM`; driver errors of `led_strip_refresh()`. In a context that cannot wait (a light context of the DGX C API) the method fails with the message `LED strip refresh requires a script that can wait`.

### clear

```
obj clear
```

Sets every LED in the buffer to 0 and sends the frame, turning the strip off.

**Returns:** empty. **Waits:** as `show`. **Errors:** as `show`, with driver errors of `led_strip_clear()`.

## touch

A capacitive touch pin of the chip itself, read through the ESP-IDF `touch_sens` driver. This is not a touch panel of a display.

Option: `CONFIG_DGX_TCL_EXTRA_TOUCH`. Chips with touch sensor channels (`SOC_TOUCH_SENSOR_SUPPORTED`). Requires ESP-IDF 5.5 or later; on an older ESP-IDF the build stops with an error.

All `touch` objects share one touch controller. The controller scans every open channel continuously; creating or destroying an object stops the scan briefly to add or remove its channel. Sensors of the first and third generation (ESP32, ESP32-P4) use the driver's filter.

On the `linux` target nobody touches the pin: `read` always returns 1000.

### Constructor

```
touch create name ?-option value? ...
touch new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | GPIO of a touch channel of the chip. |

Errors:
- `ESP_ERR_INVALID_ARG` when `-pin` is negative or is not connected to a touch channel.
- `ESP_ERR_INVALID_STATE` when another `touch` object already uses the channel.
- `ESP_ERR_NO_MEM`.
- Driver errors of creating the controller or the channel, or of starting the scan, are passed through.

### read

```
obj read
```

Reads the latest value of the channel from the continuous scan. The value is the filtered (smooth) value on sensors of the first and third generation and the raw value on the second generation (ESP32-S2, ESP32-S3). The class has no threshold: the script compares the value with one it recorded without a touch.

**Returns:** an integer. **Waits:** no.
**Errors:** driver errors of `touch_channel_read_data()` or of restarting the scan.

## pcnt

A pulse counter unit (PCNT) with one or more channels. Each channel counts edges on one GPIO, optionally controlled by the level of a second GPIO, which makes quadrature decoding possible.

Option: `CONFIG_DGX_TCL_EXTRA_PCNT`. Chips with PCNT (`SOC_PCNT_SUPPORTED`).

On the `linux` target no pulses come, and `count` stays 0.

### Constructor

```
pcnt create name ?-option value? ...
pcnt new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-low` | integer | -30000 | Lower limit of the hardware counter, -32768 to -1. |
| `-high` | integer | 30000 | Upper limit of the hardware counter, 1 to 32767. |
| `-accumulate` | boolean | true | Keep counting past the limits: the driver adds the limit to an accumulated value each time the hardware counter reaches it. With false, the hardware counter returns to 0 at a limit. |
| `-filter` | integer | 0 | Glitch filter in nanoseconds: pulses shorter than this are ignored. 0 turns the filter off. Must not be negative. |

Errors:
- `ESP_ERR_INVALID_ARG` when a limit or `-filter` is out of range.
- `ESP_ERR_NO_MEM`.
- Driver errors are passed through (for example when no PCNT unit is free, or the filter is longer than the hardware allows).

### channel

```
obj channel -edge pin ?-level pin? ?-positive action? ?-negative action? ?-level_high action? ?-level_low action?
```

Adds a channel to the unit. Allowed only while the counter is stopped (before the first `start` or after `stop`).

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-edge` | integer | required | GPIO whose edges are counted. |
| `-level` | integer | -1 | GPIO whose level controls the edge actions. -1: no level GPIO; the level is then taken as high, so `-level_high` applies. |
| `-positive` | one of `hold`, `increase`, `decrease` | `increase` | Action on a rising edge. |
| `-negative` | one of `hold`, `increase`, `decrease` | `hold` | Action on a falling edge. |
| `-level_high` | one of `keep`, `inverse`, `hold` | `keep` | How the level GPIO at high changes the edge actions: keep them, invert them, or stop counting. |
| `-level_low` | one of `keep`, `inverse`, `hold` | `keep` | The same for the level GPIO at low. |

**Returns:** the number of the channel in this object, an integer counting from 0. **Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when `-edge` is not a valid GPIO, or `-level` is neither -1 nor a valid GPIO; `ESP_ERR_INVALID_STATE` while the counter is enabled; `ESP_ERR_NO_MEM`; driver errors (for example when the unit has no free channel).

### start

```
obj start
```

Enables the unit if needed and starts counting.

**Returns:** empty. **Waits:** no.
**Errors:** `ESP_ERR_INVALID_STATE` when the counter is already running or has no channels; driver errors.

### stop

```
obj stop
```

Stops counting and disables the unit. The count is kept. Channels can be added again after `stop`.

**Returns:** empty. **Waits:** no.
**Errors:** `ESP_ERR_INVALID_STATE` when the counter was not started; driver errors.

### count

```
obj count
```

**Returns:** the current count, an integer. With `-accumulate true` it includes the accumulated overflows. **Waits:** no. **Errors:** driver errors.

### clear

```
obj clear
```

Sets the count to 0, accumulated value included.

**Returns:** empty. **Waits:** no. **Errors:** driver errors.

## rmt_tx

An RMT transmit channel that sends a sequence of pulses, each given as a duration in ticks and a level.

Option: `CONFIG_DGX_TCL_EXTRA_RMT_TX`. Chips with RMT (`SOC_RMT_SUPPORTED`).

On the `linux` target the pulses go nowhere, and `send` lasts as long as they would.

### Constructor

```
rmt_tx create name ?-option value? ...
rmt_tx new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | Output GPIO. Must be output-capable. |
| `-resolution` | integer | 1000000 | Tick frequency in Hz; one tick is the unit of a pulse duration. Must be positive. |
| `-invert` | flag | off | Invert the output signal. |
| `-idle` | boolean | false | Level of the output after the last pulse (false: low, true: high). |

The channel uses one RMT memory block (64 symbols) and is enabled only while it sends.

Errors:
- `ESP_ERR_INVALID_ARG` when `-pin` is not an output-capable GPIO or `-resolution` is not positive.
- `ESP_ERR_NO_MEM`.
- Driver errors are passed through (for example when no RMT TX channel is free, or the resolution cannot be made from the clock).

### send

```
obj send pulses ?-timeout ms?
```

Sends `pulses`, a flat list `duration level duration level ...`. Each duration is 1 to 32767 ticks, each level is 0 or 1. The list must have an even number of elements. An empty list returns 0 at once.

**Returns:** the number of pulses sent (half the list length), an integer.
**Waits:** yes, until the transmission ends, in the shared peripheral task. `-timeout` defaults to 1000 ms; -1 waits without a limit; 0 is not allowed.
**Errors:** `ESP_ERR_INVALID_ARG` when the list length is odd, a duration or level is out of range, or `-timeout` is 0 or less than -1; a Tcl error when a list element is not an integer; `ESP_ERR_INVALID_STATE` when a `send` of this object is in progress, or the object is destroyed during the transmission; `ESP_ERR_TIMEOUT` when the transmission does not end in time; `ESP_ERR_NO_MEM`; driver errors. In a light context the method fails with the message `RMT transmission requires a script that can wait`.

### busy

```
obj busy
```

**Returns:** a boolean, true while a `send` is queued or in progress. **Waits:** no.

## rmt_rx

An RMT receive channel that captures one frame of pulses as durations and levels.

Option: `CONFIG_DGX_TCL_EXTRA_RMT_RX`. Chips with RMT (`SOC_RMT_SUPPORTED`).

On the `linux` target no pulses come, and `receive` waits for its timeout.

### Constructor

```
rmt_rx create name ?-option value? ...
rmt_rx new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | Input GPIO. |
| `-resolution` | integer | 1000000 | Tick frequency in Hz. Must be positive. |
| `-invert` | flag | off | Invert the input signal. |
| `-symbols` | integer | 256 | Size of the receive buffer in RMT symbols, at least 1. A symbol holds two pulses, and the end of a frame takes one pulse place, so a frame of up to 2 × `-symbols` - 1 pulses fits. |

On chips without RX ping-pong (ESP32, ESP32-S2) the whole frame must fit in RMT memory: the channel reserves one 64-symbol block for every 64 symbols of `-symbols`, and `-symbols` cannot exceed 64 × the number of channels (512 on the ESP32, 256 on the ESP32-S2). Other chips receive through one block in ping-pong mode for any `-symbols`.

Errors:
- `ESP_ERR_INVALID_ARG` when `-pin` is not a valid GPIO, `-resolution` or `-symbols` is not positive, or `-symbols` exceeds the limit above.
- `ESP_ERR_NO_MEM` when the buffer (4 bytes per symbol, internal memory) cannot be allocated.
- Driver errors are passed through (for example when no RMT RX channel or memory block is free).

### receive

```
obj receive ?-min_ns ns? ?-max_ns ns? ?-timeout ms?
```

Starts reception and waits for one complete frame.

- `-min_ns` (default 1000): pulses shorter than this are ignored as glitches. Must not be negative.
- `-max_ns` (default 20000000): a pause longer than this ends the frame. Must be greater than `-min_ns`. The receiver's idle counter holds 65535 ticks on the ESP32 and ESP32-S2 and 32767 ticks on other chips, so `-max_ns` times `-resolution` must stay within that; the driver rejects larger values.

**Returns:** a flat list `duration level duration level ...` in ticks; pulses of zero duration are left out. An empty list when no frame arrived before the timeout.
**Waits:** yes. `-timeout` defaults to 1000 ms; -1 waits without a limit; 0 starts reception, checks once and returns an empty list unless a frame is already complete.
**Errors:** `ESP_ERR_INVALID_ARG` when `-min_ns` is negative, `-max_ns` is not greater than `-min_ns`, or `-timeout` is less than -1; `ESP_ERR_INVALID_STATE` when a `receive` of this object is in progress, or the object is destroyed during reception; `ESP_ERR_INVALID_SIZE` when the frame did not fit in the buffer or the channel memory (it has no end marker); `ESP_ERR_NO_MEM`; driver errors. In a light context the method fails with the message `RMT reception requires a script that can wait`.

### busy

```
obj busy
```

**Returns:** a boolean, true while a `receive` is in progress. **Waits:** no.

## mcpwm

One MCPWM timer with one operator and one or two PWM outputs. The outputs share the period and have separate duty cycles.

Option: `CONFIG_DGX_TCL_EXTRA_MCPWM`. Chips with MCPWM (`SOC_MCPWM_SUPPORTED`).

On the `linux` target the signals go nowhere.

### Constructor

```
mcpwm create name ?-option value? ...
mcpwm new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | GPIO of output A. Must be output-capable. |
| `-pin_b` | integer | -1 | GPIO of output B, different from `-pin`. -1: no output B. |
| `-group` | integer | 0 | MCPWM group. Must not be negative; the driver rejects a group the chip does not have. |
| `-frequency` | integer | 1000 | PWM frequency in Hz. Must be positive. |
| `-resolution` | integer | 1000000 | Counter clock in Hz. Must be positive. |
| `-center` | flag | off | Symmetric up-down counting instead of counting up. |
| `-duty` | number | 0.0 | Duty cycle of output A in percent, 0 to 100. |
| `-duty_b` | number | 0.0 | Duty cycle of output B in percent, 0 to 100. |

The period is `-resolution` / `-frequency` rounded to whole ticks (to an even number with `-center`). It must give at least 2 ticks between zero and peak: 2 ticks of period when counting up, 4 with `-center`. After creation the timer is enabled but stopped, and the outputs are held low until `start`.

Errors:
- `ESP_ERR_INVALID_ARG` when a pin is not output-capable, `-pin_b` equals `-pin`, `-group` is negative, `-frequency` or `-resolution` is not positive, a duty is outside 0 to 100, or the period is too short.
- `ESP_ERR_NO_MEM`.
- Driver errors are passed through (for example when the group has no free timer, operator, comparator or generator).

### start

```
obj start
```

Starts the timer and releases the outputs. A duty of 0 or 100 is held as a constant low or high level. Does nothing when the timer already runs.

**Returns:** empty. **Waits:** no. **Errors:** driver errors.

### stop

```
obj stop
```

Drives both outputs low and stops the timer when its counter reaches zero.

**Returns:** empty. **Waits:** no. **Errors:** driver errors.

### duty

```
obj duty percent ?-output a|b?
```

Sets the duty cycle of output `a` (default) or `b`, 0 to 100 percent, rounded to whole ticks. A new value takes effect when the counter next passes zero; 0 and 100 take effect at once.

**Returns:** empty. **Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when `percent` is outside 0 to 100 or not finite, or `-output b` is given without `-pin_b`; driver errors.

### frequency

```
obj frequency
```

**Returns:** the actual frequency in Hz, an integer: `-resolution` divided by the period in ticks, truncated. It may differ from the requested `-frequency`. **Waits:** no.

### running

```
obj running
```

**Returns:** a boolean, true while the timer runs. **Waits:** no.

## twai

A CAN 2.0 controller on the classic ESP-IDF TWAI driver. A CAN transceiver connects it to the bus. All frames are accepted (no acceptance filter).

Option: `CONFIG_DGX_TCL_EXTRA_TWAI`. Chips with TWAI (`SOC_TWAI_SUPPORTED`) whose controllers do not support CAN FD; chips with a CAN FD controller, such as the ESP32-C5, do not have the option.

On the `linux` target the controller is alone on its bus. `receive` waits for its timeout. In the mode `normal` nobody acknowledges a frame, so frames stay in the queue until it is full; in the mode `noack` they are sent.

### Constructor

```
twai create name ?-option value? ...
twai new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-tx` | integer | required | TX GPIO, output-capable. |
| `-rx` | integer | required | RX GPIO, different from `-tx`. |
| `-port` | integer | 0 | TWAI controller number. Must not be negative; the driver rejects a controller the chip does not have. |
| `-baud` | integer | 500000 | Bit rate: 50000, 100000, 125000, 250000, 500000 or 1000000. |
| `-mode` | one of `normal`, `noack`, `listen` | `normal` | `noack`: frames need no acknowledgement (self-test); `listen`: listen only, never transmits. |
| `-tx_queue` | integer | 8 | Length of the driver's transmit queue in frames, at least 1. |
| `-rx_queue` | integer | 8 | Length of the driver's receive queue in frames, at least 1. |

The driver is installed in the stopped state; call `start` to join the bus.

Errors:
- `ESP_ERR_INVALID_ARG` when a pin is invalid, `-tx` equals `-rx`, `-port` is negative, a queue length is less than 1, or `-baud` is not one of the listed rates.
- `ESP_ERR_NO_MEM`.
- Errors of `twai_driver_install_v2()` are passed through (for example `ESP_ERR_INVALID_STATE` when the controller is already in use).

On `destroy` a running controller is stopped. If a bus-off recovery is in progress, `destroy` waits for it up to 100 ms; if the driver still refuses to uninstall, the controller stays in use until reset.

### start

```
obj start
```

Starts the controller. **Returns:** empty. **Waits:** no. **Errors:** driver errors, for example `ESP_ERR_INVALID_STATE` when it is not stopped.

### stop

```
obj stop
```

Stops the controller. **Returns:** empty. **Waits:** no. **Errors:** driver errors, for example `ESP_ERR_INVALID_STATE` when it is not running.

### recover

```
obj recover
```

Starts bus-off recovery. When recovery ends the controller is stopped and needs `start`. **Returns:** empty. **Waits:** no. **Errors:** driver errors, for example `ESP_ERR_INVALID_STATE` when the controller is not in the bus-off state.

### send

```
obj send id data ?-extended? ?-remote? ?-dlc n? ?-timeout ms?
```

Puts a frame in the transmit queue.

- `id`: 0 to 0x7FF, or 0 to 0x1FFFFFFF with `-extended`.
- `data`: bytes, at most 8.
- `-extended`: 29-bit identifier.
- `-remote`: remote frame; `data` must then be empty.
- `-dlc` (default -1): data length code, 0 to 8. -1 takes the length of `data`. For a data frame it must equal the length of `data`; for a remote frame it gives the requested length.

**Returns:** empty.
**Waits:** for room in the transmit queue, not for the frame to go out. `-timeout` defaults to 1000 ms; 0 tries once; -1 waits without a limit.
**Errors:** `ESP_ERR_INVALID_ARG` when `id`, the data length or `-dlc` is out of range, they do not agree, or `-timeout` is less than -1; `ESP_ERR_TIMEOUT` when the queue stays full; `ESP_ERR_INVALID_STATE` when the controller is not running, or the object is destroyed while waiting; `ESP_ERR_NO_MEM`; other driver errors. In a light context a non-zero timeout fails with the message `TWAI wait requires a script that can wait`.

### receive

```
obj receive ?-timeout ms?
```

Takes the next frame from the receive queue.

**Returns:** a dictionary with `id` (integer), `extended` (0 or 1), `remote` (0 or 1), `dlc` (integer) and `data` (bytes; empty for a remote frame, at most 8 bytes). An empty value when no frame arrived before the timeout.
**Waits:** `-timeout` defaults to 0, which checks the queue once and returns at once; -1 waits without a limit.
**Errors:** `ESP_ERR_INVALID_ARG` when `-timeout` is less than -1; `ESP_ERR_INVALID_STATE` when the controller is not running, or the object is destroyed while waiting; `ESP_ERR_NO_MEM`; other driver errors. In a light context a non-zero timeout fails with the message `TWAI wait requires a script that can wait`.

### status

```
obj status
```

**Returns:** a dictionary: `state` (`stopped`, `running`, `bus_off` or `recovering`), `tx_pending` and `rx_pending` (frames in the queues), `tx_errors` and `rx_errors` (the controller's error counters). **Waits:** no. **Errors:** driver errors.

## PCM resources

A PCM resource is a sound in the program's memory, usually embedded in flash, that the program lends to the scripts under a reference name. `i2s_tx play` and `pwm_audio play` take such a reference, so the sound is played from where it lies and is not copied into the interpreter.

Available when `CONFIG_DGX_TCL_EXTRA_I2S_TX` or `CONFIG_DGX_TCL_EXTRA_PWM_AUDIO` is enabled. Declared in `dgx_tcl_extra.h`.

### dgx_tcl_pcm_t

```c
typedef struct {
    const uint8_t *data;
    size_t size;
    uint32_t rate;
    uint8_t bits;
    uint8_t channels;
} dgx_tcl_pcm_t;
```

| Field | Meaning |
| --- | --- |
| `data` | The samples. May be NULL only when `size` is 0. |
| `size` | Size of `data` in bytes, a multiple of `channels` × `bits` / 8. |
| `rate` | Sample rate in Hz, not 0. |
| `bits` | 8: unsigned 8-bit samples; 16: signed 16-bit little-endian samples. |
| `channels` | 1 (mono) or 2 (stereo, samples interleaved left, right). |

The resource is immutable: nothing writes to the descriptor or the data.

### dgx_tcl_extra_pcm_add()

```c
dgx_tcl_status_t dgx_tcl_extra_pcm_add(dgx_tcl_t *tcl, const char *name, const dgx_tcl_pcm_t *pcm);
```

Checks the descriptor and adds it to the interpreter as a named reference of type `pcm`, with `dgx_tcl_ref_add()`. `name` follows the rules of reference names: `&` and parts of letters, digits and `_` joined by dots, for example `&voice`. The interpreter keeps the pointer, not a copy: the descriptor and the data must stay valid for the lifetime of the interpreter and of any playback still in progress.

```c
static const dgx_tcl_pcm_t voice = {voice_start, voice_size, 16000, 16, 1};
dgx_tcl_extra_pcm_add(&tcl, "&voice", &voice);
```

**Returns:** `DGX_TCL_OK`, or `DGX_TCL_ERROR` when `pcm` is NULL or its fields break the rules above, or when `dgx_tcl_ref_add()` fails (for example a name that is invalid or already taken, or a call from inside the interpreter's own callbacks).

## i2s_tx

An I2S output in the standard (Philips) format, 16-bit stereo, master role. It plays PCM from Tcl bytes (`write`) or from a PCM resource or a WAV file (`play`). Mono input goes to both channels; 8-bit input is widened to 16 bits.

Option: `CONFIG_DGX_TCL_EXTRA_I2S_TX`. Chips with I2S (`SOC_I2S_SUPPORTED`).

Playback runs in the sound task, which `i2s_tx` and `pwm_audio` objects share: a playback on another object waits in its queue until the current one ends. While a [`mixer`](#mixer) holds the object, `busy` is true and `write` and `play` fail with `ESP_ERR_INVALID_STATE`.

On the `linux` target the sound comes out of the computer, through the default audio device of SDL, and the pins are only checked. Without an audio device it is silent and lasts as long.

### Constructor

```
i2s_tx create name ?-option value? ...
i2s_tx new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-bclk` | integer | required | Bit clock GPIO, output-capable. |
| `-ws` | integer | required | Word select GPIO, output-capable. |
| `-dout` | integer | required | Data output GPIO, output-capable. |
| `-mclk` | integer | -1 | Master clock GPIO, output-capable. -1: no MCLK output. |
| `-port` | integer | -1 | I2S controller number. -1: the first free controller. |
| `-rate` | integer | 16000 | Sample rate in Hz, 8000 to 192000. |

All pins must be different.

Errors:
- `ESP_ERR_INVALID_ARG` when a pin is not output-capable, two pins are equal, `-port` is less than -1 or not a controller of the chip, or `-rate` is out of range.
- `ESP_ERR_NO_MEM`.
- Driver errors are passed through (for example `ESP_ERR_NOT_FOUND` when no controller is free).

### write

```
obj write data ?-bits 8|16? ?-channels 1|2?
```

Plays `data` at the object's `-rate`. `-bits` (default 16) and `-channels` (default 1) give the format of `data`: 8-bit unsigned or 16-bit signed little-endian samples, stereo interleaved. The length of `data` must be a whole number of frames. The bytes are copied, so the script may change the variable while the sound plays. Empty `data` returns 0 at once.

**Returns:** the number of input frames played, an integer.
**Waits:** yes, until the last sample has left DMA; there is no timeout.
**Errors:** `ESP_ERR_INVALID_ARG` when `-bits` or `-channels` is not allowed or the length is not a whole number of frames; `ESP_ERR_INVALID_STATE` when this object is already playing, or the playback is cut off by `stop` or `destroy`; `ESP_ERR_NO_MEM`; driver errors. In a light context the method fails with the message `I2S playback requires a script that can wait`.

### play

```
obj play sample
obj play pack path
```

Plays a PCM resource or a WAV file. `sample` is the reference name of the resource, for example `&voice`. The rate of the resource or of the file must equal the object's `-rate`. A sound with no samples returns 0 at once.

`path` names a WAV file in a pack of files that the program lends to the scripts, for example `obj play &res sounds/bell.wav`; how a pack is made and lent is told in [the romfs set of DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-en.md#the-romfs-set). The file is PCM, 8-bit unsigned or 16-bit signed, mono or stereo. It is played where it lies in flash. From a pack that is not mapped into memory, such as a file on an SD card, the whole file is first read into the heap.

**Returns:** the number of frames played, an integer.
**Waits:** as `write`.
**Errors:** a Tcl error when `sample` is not a PCM resource or `pack` is not a pack; `ESP_ERR_INVALID_ARG` with both rates in the message when the rate differs from `-rate`; with `path`, `ESP_ERR_NOT_FOUND` when the pack has no such file, `ESP_ERR_NOT_SUPPORTED` when it is not a WAV file of the formats above, and `ESP_ERR_INVALID_ARG` when it is a directory; otherwise as `write`.

### busy

```
obj busy
```

**Returns:** a boolean, true while a `write` or `play` of this object is queued or playing. **Waits:** no.

### stop

```
obj stop
```

Cuts off the current playback. The `write` or `play` that was waiting fails with `ESP_ERR_INVALID_STATE`. When nothing plays, it has no effect on the next playback. When a `mixer` holds the object, its sounds and music are cut off; the mixer remains usable.

**Returns:** empty. **Waits:** no.

## es8311

The ES8311 codec, which many boards put between I2S and the amplifier of the speaker. `es8311` is a Tcl class (`tcl/es8311.tcl`) that inherits from `i2c_device`: it sets the codec up over I2C, and the sound goes through an [`i2s_tx`](#i2s_tx). It sets up playing; the microphone input of the codec stays off.

Always available with `i2c_device`. The file is compiled into the same module as the script that uses it, by naming both files in `dgx_tcl_need()`:

```cmake
idf_component_get_property(extra_dir jef-sure__dgx-tcl-extra COMPONENT_DIR)
dgx_tcl_need(app.tcl "${extra_dir}/tcl/es8311.tcl")
```

Many boards have a pin that turns the amplifier on. The class does not touch it: set it with `gpio set` once the codec is created.

### Constructor

```
es8311 create name -bus i2c_bus ?-option value? ...
es8311 new -bus i2c_bus ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-bus` | object of class `i2c_bus` | required | The bus the codec is on. |
| `-address` | integer | 0x18 | The 7-bit address. |
| `-frequency` | integer | 100000 | The SCL frequency in Hz. |
| `-rate` | integer | 16000 | The sample rate, the same as `-rate` of the `i2s_tx`: 8000 to 64000 Hz, or 32000 to 64000 Hz with `-mclk false`. |
| `-mclk` | boolean | true | True when the `i2s_tx` gives the codec its MCLK, by `-mclk`. False: the codec makes its clock from BCLK, for boards without that line. |
| `-gain` | number | 0 | See `gain`. |

The constructor waits about 35 ms for the I2C transfers, so it needs a script that can wait.

Errors:

- Plain Tcl errors: `es8311 options must be option-value pairs`; `unknown es8311 option: <option>`; `es8311 -rate must be between <least> and 64000 Hz`; `es8311 -mclk must be a boolean`; the error of `gain`; `the device at this address is not an ES8311`.
- Errors of the `i2c_device` constructor and of its transfers, passed through, for example when nothing answers at the address.

### gain

```
obj gain decibels
```

Sets the gain of the codec, -95.5 to 32 dB, in steps of 0.5 dB. At 0 the samples play as they are; above 0 loud sound is clipped.

**Returns:** nothing.
**Waits:** yes, for an I2C transfer.
**Errors:** the plain error `es8311 gain must be between -95.5 and 32 dB`; errors of `i2c_device write` passed through.

### mute

```
obj mute boolean
```

Silences the codec, or lets it sound again at the same gain.

**Returns:** nothing.
**Waits:** yes, for an I2C transfer.
**Errors:** the plain error `es8311 mute takes a boolean`; errors of `i2c_device write` passed through.

## pwm_audio

Sound output without a codec: an LEDC channel makes an 8-bit PWM carrier on a GPIO, and a GPTimer changes its duty at the output sample rate. The GPIO carries PWM, so a speaker needs a low-pass filter and an amplifier. Stereo is mixed to mono. Between samples of the input the output can be interpolated.

Option: `CONFIG_DGX_TCL_EXTRA_PWM_AUDIO`. Chips with GPTimer and LEDC (`SOC_GPTIMER_SUPPORTED`, `SOC_LEDC_SUPPORTED`).

The LEDC channel and timer come from the same pool as those of the `pwm` class. Playback runs in the sound task shared with `i2s_tx`. While a [`mixer`](#mixer) holds the object, `busy` is true and `write` and `play` fail with `ESP_ERR_INVALID_STATE`.

On the `linux` target the sound comes out of the computer as for `i2s_tx`.

### Constructor

```
pwm_audio create name ?-option value? ...
pwm_audio new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-pin` | integer | required | Output GPIO, output-capable. |
| `-carrier` | integer | 250000 | PWM carrier frequency in Hz. Must be positive. |
| `-channel` | integer | -1 | LEDC channel. -1: the first free one. |
| `-timer` | integer | -1 | LEDC timer. -1: a timer already set to the same carrier and 8 bits, else the first free one. |

Errors:
- `ESP_ERR_INVALID_ARG` when `-pin` is not output-capable, `-carrier` is not positive, or `-channel` or `-timer` is outside -1 to the last of the chip.
- `ESP_ERR_INVALID_STATE` when the pin is already used by a `pwm` or `pwm_audio` object, the given channel is taken, the given timer runs at another frequency, or no channel or timer is free.
- `ESP_ERR_NO_MEM`.
- Driver errors of LEDC and GPTimer are passed through (for example a carrier the LEDC clock cannot make with 8 bits).

### write

```
obj write data ?-rate hz? ?-bits 8|16? ?-channels 1|2? ?-factor n? ?-linear bool?
```

Plays `data`. `-rate` (default 8000), `-bits` (default 8) and `-channels` (default 1) give its format: 8-bit unsigned or 16-bit signed little-endian samples, stereo interleaved. The length must be a whole number of frames. The bytes are copied. Empty `data` returns 0 at once.

- `-factor` (default 8): output samples per input sample, 1 to 8. The output rate, `-rate` × `-factor`, must be at most 64000 Hz and at most half of `-carrier`.
- `-linear` (default true): interpolate linearly between input samples; false repeats each sample.

**Returns:** the number of input frames played, an integer.
**Waits:** yes, until the last sample is out; there is no timeout. After playback the output is held low.
**Errors:** `ESP_ERR_INVALID_ARG` when `-rate` is not positive, `-bits`, `-channels` or `-factor` is not allowed, the output rate is too high, or the length is not a whole number of frames; `ESP_ERR_INVALID_STATE` when this object is already playing, or the playback is cut off by `stop` or `destroy`; `ESP_ERR_TIMEOUT` when the sample ring (2048 samples in internal memory) runs empty during playback; `ESP_ERR_NO_MEM`; driver errors. In a light context the method fails with the message `PWM audio requires a script that can wait`.

### play

```
obj play sample ?-factor n? ?-linear bool?
obj play pack path ?-factor n? ?-linear bool?
```

Plays a PCM resource, `sample` being its reference name, or a WAV file. The format and rate come from the resource or from the file; `-factor` and `-linear` work as in `write`, with the same limits on the output rate. A sound with no samples returns 0 at once.

`path` names a WAV file in a pack of files that the program lends to the scripts, for example `obj play &res sounds/bell.wav`; how a pack is made and lent is told in [the romfs set of DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-en.md#the-romfs-set). The file is PCM, 8-bit unsigned or 16-bit signed, mono or stereo. It is played where it lies in flash. From a pack that is not mapped into memory, such as a file on an SD card, the whole file is first read into the heap.

**Returns:** the number of frames played, an integer.
**Waits:** as `write`.
**Errors:** a Tcl error when `sample` is not a PCM resource or `pack` is not a pack; with `path`, `ESP_ERR_NOT_FOUND` when the pack has no such file, `ESP_ERR_NOT_SUPPORTED` when it is not a WAV file of the formats above, and `ESP_ERR_INVALID_ARG` when it is a directory; otherwise as `write`.

### busy

```
obj busy
```

**Returns:** a boolean, true while a `write` or `play` of this object is queued or playing. **Waits:** no.

### stop

```
obj stop
```

Cuts off the current playback; the waiting `write` or `play` fails with `ESP_ERR_INVALID_STATE`. When nothing plays, it has no effect on the next playback. When a `mixer` holds the object, its sounds and music are cut off; the mixer remains usable.

**Returns:** empty. **Waits:** no.

## sounds

A file of recorded sounds and songs made by [jef-sure/fm-synthesizer](https://github.com/jef-sure/esp32-component-fm-synthesizer) from a folder: `*.wav` are sounds, `*.mml` are songs written as notes. A [`mixer`](#mixer) plays them.

Option: `CONFIG_DGX_TCL_EXTRA_SYNTH`, available when `CONFIG_DGX_TCL_EXTRA_I2S_TX` or `CONFIG_DGX_TCL_EXTRA_PWM_AUDIO` is enabled.

### dgx_tcl_extra_sounds_add()

```c
typedef struct {
    const void *data;
    size_t size;
} dgx_tcl_sounds_blob_t;

dgx_tcl_status_t dgx_tcl_extra_sounds_add(dgx_tcl_t *tcl, const char *name, const dgx_tcl_sounds_blob_t *blob);
```

Lends a file built into the firmware to the scripts as a named reference. The CMake function `fm_synth_sounds(sounds PREFIX CLOCK)` of fm-synthesizer makes the file and the header `clock_sounds.h`, which declares it. The interpreter keeps the pointer, so the structure and the file must stay valid as long as the interpreter lives. Declared in `dgx_tcl_extra.h`.

```c
static const dgx_tcl_sounds_blob_t clock_blob = {clock_sounds, clock_sounds_size};
dgx_tcl_extra_sounds_add(&tcl, "&clock", &clock_blob);
```

**Returns:** `DGX_TCL_OK`, or `DGX_TCL_ERROR` when `blob` is NULL, the file is damaged or not a file of sounds, or `dgx_tcl_ref_add()` fails.

### Constructor

```
sounds create name source
sounds create name pack path
sounds new source
sounds new pack path
```

Opens a file lent by the program, `source` being its reference name, for example `&clock`, or the file `path` of a pack of files. A file in a mapped pack is read where it lies in flash; from a pack that is not mapped, or whose files are aligned to less than 4 bytes, the file is copied to the heap.

Errors:
- A Tcl error when `source` is not a file of sounds lent by the program or `pack` is not a pack.
- `ESP_ERR_NOT_FOUND` when the pack has no such file, `ESP_ERR_INVALID_ARG` when it is a directory.
- `ESP_ERR_NOT_SUPPORTED` when the file is damaged or not a file of sounds.
- `ESP_ERR_NO_MEM`.
- Errors of reading the pack are passed through.

`destroy` releases the object. A mixer that uses the sounds keeps them until it is destroyed too.

### sounds

```
obj sounds
```

**Returns:** a list of the names of the recorded sounds, in the order of their numbers. The names are those of the files without the extension. For a file made by fm-synthesizer before 0.1.1, which has no names, the numbers themselves. **Waits:** no.

### musics

```
obj musics
```

**Returns:** the same list for the songs, which are numbered separately. **Waits:** no.

## mixer

Plays several sounds at once and a song under them through one `i2s_tx` or `pwm_audio` object. Sounds occupy voices; the song has a place of its own, and no sound displaces it. The commands return at once, and the sound is made in a task of the mixer.

Option: `CONFIG_DGX_TCL_EXTRA_SYNTH`, as for [`sounds`](#sounds). The synthesizers built into the firmware are chosen by the CMake function `fm_synth_use()` of fm-synthesizer; without it only `fm` is built.

The mixer holds its output from `create` to `destroy`: `write` and `play` of the output fail with `ESP_ERR_INVALID_STATE`, and `stop` of the output silences the mixer. After about 100 ms of silence the output stops, and the next sound or song starts it again. When the output is destroyed, `play` and `music` fail with `ESP_ERR_INVALID_STATE`. After `destroy` of the mixer its task gives the output back a moment later; `busy` of the output then becomes false.

### Constructor

```
mixer create name -sounds object -output object ?-option value? ...
mixer new -sounds object -output object ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-sounds` | object of class `sounds` | required | The sounds and songs to play. |
| `-output` | object of class `i2s_tx` or `pwm_audio` | required | Where to play them. |
| `-voices` | integer | 4 | How many sounds can play at once, 1 to 32. |
| `-rate` | integer | 16000 | Sample rate of the mixer in Hz for a `pwm_audio`, at least 8000. An `i2s_tx` plays at its own `-rate`, and this option is ignored. |
| `-factor` | integer | 4 | For a `pwm_audio`: output samples per sample of the mixer, 1 to 8. `-rate` × `-factor` must be at most 64000 Hz and at most half of the carrier. |
| `-linear` | boolean | true | For a `pwm_audio`: interpolate linearly between samples; false repeats each sample. |

The mixer is stereo on an `i2s_tx` and mono on a `pwm_audio`.

Errors:
- `ESP_ERR_INVALID_ARG` when `-sounds` is missing, `-output` is not an `i2s_tx` or a `pwm_audio`, or another option is out of range.
- `ESP_ERR_INVALID_STATE` when the output is playing or another mixer holds it.
- `ESP_ERR_NO_MEM`.

### play

```
obj play sound ?-volume n? ?-pan n?
```

Starts a sound, given by its name or number, in addition to those already playing. When every voice is taken, the oldest sound gives way. `-volume` (default 255) is 0 to 255, 255 being as recorded. `-pan` (default 0) is -127 (left) to 127 (right); it has no effect on a `pwm_audio`.

**Returns:** the number of the voice, or -1 when the sound has no samples. **Waits:** no.
**Errors:** `ESP_ERR_NOT_FOUND` when there is no such sound; `ESP_ERR_INVALID_ARG` when an option is out of range; `ESP_ERR_INVALID_STATE` when the output is destroyed.

### stop

```
obj stop ?sound?
```

Stops every voice that plays `sound`, or all sounds without the argument. The song goes on.

**Returns:** empty. **Waits:** no.
**Errors:** `ESP_ERR_NOT_FOUND` when there is no such sound.

### music

```
obj music song ?-fade ms?
```

Starts a song, given by its name or number, in place of the one playing; an empty `song` ends the music. With `-fade` (default 0, up to 65535) the current song first fades out over that time, then the new one fades in over the same time. The song that is already playing goes on as it is. A song with a loop point repeats without end, another plays once.

**Returns:** a boolean, true when a song plays once the fades are over. **Waits:** no. A song whose synthesizer is not in the firmware does not play, and the log says which one is missing.
**Errors:** `ESP_ERR_NOT_FOUND` when there is no such song; `ESP_ERR_INVALID_ARG` when `-fade` is out of range; `ESP_ERR_INVALID_STATE` when the output is destroyed.

### playing

```
obj playing
```

**Returns:** the name of the song that sounds now, its number when the file has no names, or empty. During a fade it is the song fading out. **Waits:** no.

### busy

```
obj busy
```

**Returns:** a boolean, true while a sound plays. The song does not count. **Waits:** no.

### volume

```
obj volume value
```

Sets the volume of everything, 0 to 255; it is 255 at first.

**Returns:** empty. **Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when `value` is out of range.

### effects_volume

```
obj effects_volume value
```

Sets the volume of the sounds, 0 to 255, under the common `volume`; it is 255 at first. Returns and fails as `volume`.

### music_volume

```
obj music_volume value
```

Sets the volume of the music, 0 to 255, under the common `volume`; it is 255 at first. Returns and fails as `volume`.

### music_level

```
obj music_level percent ?-time ms?
```

Moves the music to `percent` (0 to 100) of its `music_volume` over `-time` ms (default 0, at once; up to 65535), for example to make it quieter under speech and to bring it back. The level stays for the songs that follow.

**Returns:** empty. **Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when an argument is out of range.

### wait

```
obj wait ?-timeout ms?
```

Waits until everything the mixer was asked to play has left the output. A song that repeats never ends by itself, so give a timeout or stop it first.

**Returns:** a boolean, true when the mixer is silent, false when the timeout has passed.
**Waits:** `-timeout` (-1): -1 waits without a limit, 0 checks and returns at once.
**Errors:** `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_NO_MEM`. In a light context, a non-zero timeout fails with the message `mixer wait requires a script that can wait`.

## mp3_player

Plays MP3 from a pack of files or from the network, including internet radio, through an `i2s_tx`, a `pwm_audio` or a [`mixer`](#mixer). One object plays one thing at a time.

Options: `CONFIG_DGX_TCL_EXTRA_MP3`, and `CONFIG_DGX_TCL_EXTRA_MP3_HTTP` (on by default) for addresses. At least one of the options of `i2s_tx` and `pwm_audio` must be on. The decoder is the component `esphome/micro-mp3`; the component manager adds it when the option is on.

The player holds its output from `create` to `destroy`: `write` and `play` of the output fail with `ESP_ERR_INVALID_STATE`, and `stop` of the output ends what the player plays. A `mixer` as the output goes on with its own sounds and songs, and the player sounds together with them, under the `volume` of the mixer; `effects_volume`, `music_volume` and `music_level` do not change it. After `destroy` the task of the player gives the output back a moment later.

The sound is converted to the sample rate of the output, and stereo to mono where the output is mono.

### Constructor

```
mp3_player create name -output object ?-option value? ...
mp3_player new -output object ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-output` | object of class `i2s_tx`, `pwm_audio` or `mixer` | required | Where to play. |
| `-rate` | integer | 16000 | For a `pwm_audio`: the sample rate of the sound in Hz, at least 8000. An `i2s_tx` and a `mixer` play at their own rate, and this option is ignored. |
| `-factor` | integer | 4 | For a `pwm_audio`: output samples per sample of the sound, 1 to 8. `-rate` × `-factor` must be at most 64000 Hz and at most half of the carrier. |
| `-linear` | boolean | true | For a `pwm_audio`: interpolate linearly between samples; false repeats each sample. |
| `-buffer` | integer | 16384 | Bytes received ahead from the network, 4096 to 4194304. At 128 kbit/s 16 KB are one second. They lie in PSRAM when there is some. |
| `-ca` | text | empty | CA certificate in PEM for HTTPS. Empty: the ESP certificate bundle if `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE` is enabled. |
| `-notify` | flag | off | Call `on_title`. |

Errors:
- `ESP_ERR_INVALID_ARG` when `-output` is not an `i2s_tx`, a `pwm_audio` or a `mixer`, or another option is out of range.
- `ESP_ERR_INVALID_STATE` when the output is playing, is destroyed, or another player or mixer holds it.
- `ESP_ERR_NO_MEM`.

### play

```
obj play pack path ?-timeout ms?
obj play url ?-timeout ms?
```

Plays a file of a pack or what an address gives, in place of what plays now. `url` begins with `http://` or `https://`. It may be an MP3 file, a radio station, or a playlist `.m3u` or `.pls`, of which the first address is taken; redirections are followed, up to six steps in all. AAC, Ogg and HLS (`.m3u8`) are not supported.

A file plays once. A station that breaks off, or sends nothing for 10 seconds, is connected to again until `stop`, after 1 second, then 2, then every 4; the output plays silence meanwhile.

A pack mapped into memory is read where it lies. From a pack that is not mapped the file is copied into memory whole.

**Returns:** empty, once the sound has begun.
**Waits:** `-timeout` (10000): -1 waits without a limit; 0 returns at once, and `wait` then reports the errors. After the timeout nothing plays.
**Errors:** `ESP_ERR_INVALID_ARG` for another kind of address, a directory of a pack, or `-timeout` below -1; `ESP_ERR_NOT_FOUND` when the pack has no such file; `ESP_ERR_NOT_SUPPORTED` when it is not MP3, or for an address in a build without `CONFIG_DGX_TCL_EXTRA_MP3_HTTP`; `ESP_ERR_INVALID_RESPONSE` with the message `the server answered with status N` for a status other than 200, or after too many redirections; `ESP_ERR_TIMEOUT`; `ESP_ERR_INVALID_STATE` when the output is destroyed, or `stop` or another `play` came before the sound; `ESP_ERR_NO_MEM`; errors of `esp_http_client`, passed through. In a light context, a non-zero timeout fails with the message `mp3_player play requires a script that can wait, or -timeout 0`.

### stop

```
obj stop
```

Ends what plays. The output falls silent a moment later; `wait` waits for that.

**Returns:** empty. **Waits:** no.

### state

```
obj state
```

**Returns:** `idle`, `waiting` or `playing`. `waiting` is before the first sound and while the network falls behind. **Waits:** no.

### station

```
obj station
```

**Returns:** the name the radio station gives itself, up to 255 bytes, or empty. **Waits:** no.

### title

```
obj title
```

**Returns:** the title the station sends with what sounds now, usually the artist and the song, up to 255 bytes, or empty. **Waits:** no.

### volume

```
obj volume value
```

Sets the volume, 0 to 255; it is 255 at first and stays for what is played next.

**Returns:** empty. **Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when `value` is out of range.

### wait

```
obj wait ?-timeout ms?
```

Waits for the end of what plays. A station does not end by itself.

**Returns:** a boolean, true when nothing plays any more, false when the timeout has passed.
**Waits:** `-timeout` (-1): -1 waits without a limit, 0 checks and returns at once.
**Errors:** the error that ended the sound, as in `play`; `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_NO_MEM`. In a light context, a non-zero timeout fails with the message `mp3_player wait requires a script that can wait`.

### on_title

```
method on_title {title} {...}
```

Called with `-notify` when a title that came with the stream begins to sound.

## i2s_rx

An I2S input in the standard (Philips) format, for example from a digital microphone. The controller receives stereo frames; the object returns both slots or one of them.

Option: `CONFIG_DGX_TCL_EXTRA_I2S_RX`. Chips with I2S (`SOC_I2S_SUPPORTED`).

Each `i2s_rx` object reads in a task of its own, so receivers do not wait for each other or for playback.

On the `linux` target the input is silent: a master gets zeros at the rate of the samples, a slave has no clock and waits for its timeout.

### Constructor

```
i2s_rx create name ?-option value? ...
i2s_rx new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-bclk` | integer | required | Bit clock GPIO. Output-capable in the master role. |
| `-ws` | integer | required | Word select GPIO. Output-capable in the master role. |
| `-din` | integer | required | Data input GPIO. |
| `-mclk` | integer | -1 | Master clock GPIO, output-capable. -1: no MCLK. |
| `-port` | integer | -1 | I2S controller number. -1: the first free controller. |
| `-rate` | integer | 16000 | Sample rate in Hz, 8000 to 192000. |
| `-bits` | integer | 16 | Slot width, 16 or 32. A 24-bit microphone in a 32-bit slot needs 32. |
| `-slot` | one of `stereo`, `left`, `right` | `stereo` | Which slots `read` returns. |
| `-role` | one of `master`, `slave` | `master` | `master` drives BCLK and WS; `slave` takes them from the other device. |

All pins must be different.

Errors:
- `ESP_ERR_INVALID_ARG` when a pin is invalid for its use, two pins are equal, `-port` is less than -1 or not a controller of the chip, `-rate` is out of range, or `-bits` is not 16 or 32.
- `ESP_ERR_NO_MEM`, also when the reading task cannot be created.
- Driver errors are passed through (for example `ESP_ERR_NOT_FOUND` when no controller is free).

### read

```
obj read frames ?-timeout ms?
```

Receives `frames` frames. The controller is enabled only during the read.

**Returns:** bytes: signed little-endian samples of 2 bytes (`-bits 16`) or 4 bytes (`-bits 32`). With `-slot stereo` each frame holds left then right; with `left` or `right`, one sample per frame. On timeout or after `stop`, the whole frames received so far.
**Waits:** yes, in the object's own task. `-timeout` defaults to 1000 ms; -1 waits until all frames have arrived; 0 returns empty bytes without starting reception. `frames` 0 also returns empty bytes at once.
**Errors:** `ESP_ERR_INVALID_ARG` when `frames` is negative or the result would exceed 2^31 - 1 bytes, or `-timeout` is less than -1; `ESP_ERR_INVALID_STATE` when a `read` of this object is in progress, or the object is destroyed during the read; `ESP_ERR_NO_MEM`; driver errors. In a light context the method fails with the message `I2S capture requires a script that can wait`.

### busy

```
obj busy
```

**Returns:** a boolean, true while a `read` is in progress. **Waits:** no.

### stop

```
obj stop
```

Ends the current `read`, which returns the whole frames received so far, empty when there are none. When nothing is read, it has no effect on the next `read`.

**Returns:** empty. **Waits:** no.

## camera

JPEG pictures from a sensor on the parallel (DVP) camera port of the chip. There can be one object at a time.

Option: `CONFIG_DGX_TCL_EXTRA_CAMERA`. ESP32, ESP32-S2 and ESP32-S3 with PSRAM turned on (`CONFIG_SPIRAM`). The driver is the component `espressif/esp32-camera`; the component manager adds it when the option is on. It finds the sensor by itself, and the sensor must give JPEG: OV2640, OV3640, OV3660, OV5640, NT99141 or the Mega CCM. The options of the driver in menuconfig leave out the sensors the program does not need.

The driver controls the sensor over an I2C controller of its own, number 1 unless menuconfig says otherwise, so an `i2c_bus` takes another one. XCLK takes a channel and a timer of `pwm`.

On the `linux` target a picture is eight color bars with a white strip that moves down, 25 pictures a second; `-quality` and `adjust` do not change it, and `sensor` returns `color bars`.

### Constructor

```
camera create name -data pins -vsync pin -href pin -pclk pin -sda pin -scl pin ?-option value? ...
camera new -data pins -vsync pin -href pin -pclk pin -sda pin -scl pin ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-data` | list | required | GPIO of the data lines D0 to D7, eight numbers. Boards that name them Y2 to Y9 give Y2 first. |
| `-vsync` | integer | required | GPIO of VSYNC. |
| `-href` | integer | required | GPIO of HREF. |
| `-pclk` | integer | required | GPIO of the pixel clock PCLK. |
| `-sda` | integer | required | SDA of the control bus (SCCB) of the sensor. |
| `-scl` | integer | required | SCL of the control bus. |
| `-xclk` | integer | -1 | GPIO of the clock XCLK that the chip gives to the sensor. -1: the sensor has a clock of its own. |
| `-pwdn` | integer | -1 | Power-down line of the sensor. -1: not connected. |
| `-reset` | integer | -1 | Reset line of the sensor. -1: not connected. |
| `-frequency` | integer | 20000000 | Frequency of XCLK in Hz. |
| `-size` | one of `96x96`, `160x120`, `240x240`, `320x240`, `400x296`, `480x320`, `640x480`, `800x600`, `1024x768`, `1280x720`, `1280x1024`, `1600x1200`, `1920x1080`, `2048x1536`, `2560x1440`, `2560x1920` | `640x480` | Width and height of the picture. |
| `-quality` | integer | 12 | 1 to 63 on the scale of the sensor: the smaller the number, the finer and larger the picture. |
| `-frames` | integer | 2 | Frame buffers in PSRAM, 1 to 4. With 2 or more the camera works all the time, and `capture` returns its last picture. With 1 `capture` waits for a picture begun after the call. |
| `-mirror` | flag | off | Mirror the picture left to right. |
| `-flip` | flag | off | Turn the picture upside down. With `-mirror` it is a turn by 180 degrees. |

All pins must be different. A frame buffer is a fifth of the number of pixels in bytes, and half of it with `-quality` below 10: 61 KB or 154 KB at 640x480.

The constructor takes about half a second, and the program waits for it. The sensor adjusts exposure and colors over its first pictures, so the first second of them may be dark or tinted.

Errors:
- `ESP_ERR_INVALID_ARG` when `-data` does not have eight elements, a pin is invalid for its use or named twice, or a number is out of its range; a Tcl error when an element of `-data` is not an integer.
- `ESP_ERR_INVALID_STATE` when another `camera` object exists, or no channel or timer of `pwm` is free.
- `ESP_ERR_NOT_SUPPORTED` when no sensor that the driver knows answers, or the sensor gives no JPEG, no picture of this size, or cannot mirror or flip.
- `ESP_ERR_NO_MEM`; `ESP_FAIL`, also when there is no memory for the frame buffers; other errors of the driver, passed through.

### capture

```
obj capture ?-timeout ms?
```

Takes a picture.

**Returns:** bytes: a JPEG file. It is a value of the script, so the memory of the interpreter must have room for it: 5 to 20 KB at 640x480 and 60 KB at 1600x1200 with the default quality, up to ten times more with the finest. Give the interpreter memory in PSRAM.
**Waits:** yes. `-timeout` defaults to 2000 ms; -1 waits without a limit; 0 returns a picture that is ready or ends with `ESP_ERR_TIMEOUT`.
**Errors:** `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_TIMEOUT`, also when the pictures do not fit in the frame buffer: the driver then drops them; `ESP_ERR_INVALID_STATE` when a `capture` of this object is in progress, or the object is destroyed during it; `ESP_ERR_NO_MEM`. In a light context the method fails with the message `a camera capture requires a script that can wait`.

### quality

```
obj quality value
```

Sets the quality of the next pictures, 1 to 63 as `-quality`. The frame buffers keep their size: for a value below 10, create the camera with one.

**Returns:** empty. **Waits:** no. **Errors:** `ESP_ERR_INVALID_ARG` for a value out of range; `ESP_ERR_NOT_SUPPORTED` when the sensor refuses it.

### adjust

```
obj adjust what level
```

Sets one property of the next pictures. `what` is one of `brightness`, `contrast`, `saturation`, `exposure`; `level` is -2 to 2, and 0 is the usual one. `exposure` shifts the target of the automatic exposure.

**Returns:** empty. **Waits:** no. **Errors:** `ESP_ERR_INVALID_ARG` for a level out of range; `ESP_ERR_NOT_SUPPORTED` when the sensor does not have the property.

### sensor

```
obj sensor
```

**Returns:** the name of the sensor, for example `OV2640`. **Waits:** no. **Errors:** `ESP_ERR_NOT_FOUND`.

### size

```
obj size
```

**Returns:** a list of the width and the height of the pictures. **Waits:** no.

## usb_hid_keyboard

The chip as a USB keyboard (boot protocol) through TinyUSB. Only one object can exist, and only when the program has not started TinyUSB itself.

Option: `CONFIG_DGX_TCL_EXTRA_USB_HID`. Chips with USB OTG (`SOC_USB_OTG_SUPPORTED`). Needs `CONFIG_TINYUSB_HID_COUNT=1`; any other value stops the build. The `espressif/esp_tinyusb` component is added by the component manager when the option is enabled.

Key codes and the modifier mask are those of the USB HID specification (usage page 7). The modifier bits are: 0x01 left Ctrl, 0x02 left Shift, 0x04 left Alt, 0x08 left GUI, 0x10 right Ctrl, 0x20 right Shift, 0x40 right Alt, 0x80 right GUI.

On the `linux` target no computer is connected to the keyboard: `ready` is false, and every send ends with `ESP_ERR_TIMEOUT`. `CONFIG_TINYUSB_HID_COUNT` is not needed there.

### Constructor

```
usb_hid_keyboard create name
usb_hid_keyboard new
```

The constructor has no options. It installs the TinyUSB driver; `destroy` sends a report with all keys released, if the host is ready for it, and uninstalls the driver.

Errors:
- `ESP_ERR_INVALID_STATE` when a keyboard object exists or TinyUSB is already initialized.
- `ESP_ERR_NO_MEM`.
- Errors of `tinyusb_driver_install()` are passed through.

### ready

```
obj ready
```

**Returns:** a boolean, true when the host has configured the device, no send of this object is in progress, and a report can be sent now. **Waits:** no.

### report

```
obj report keys ?-modifiers mask? ?-timeout ms?
```

Sends one keyboard report: the keys in `keys` (a list of up to 6 key codes, each 0 to 255) held down together with the modifiers in `-modifiers` (0 to 255, default 0). The keys stay pressed until the next report. An empty list with no modifiers releases all keys.

**Returns:** empty.
**Waits:** until the host has taken the report. `-timeout` defaults to 1000 ms and must be positive: 0 and -1 are not allowed.
**Errors:** `ESP_ERR_INVALID_ARG` when there are more than 6 keys, a key code or the mask is out of range, or `-timeout` is not positive; a Tcl error when a list element is not an integer; `ESP_ERR_INVALID_STATE` when a send of this object is in progress, or the object is destroyed while waiting; `ESP_ERR_TIMEOUT` when the host does not take the report in time (a release of all keys is then sent as soon as the host is ready); `ESP_ERR_NO_MEM`. In a light context the method fails with the message `USB keyboard reports require a script that can wait`.

### tap

```
obj tap key ?-modifiers mask? ?-timeout ms?
```

Presses `key` (1 to 255) with `-modifiers` (0 to 255, default 0) and releases it: two reports.

**Returns:** empty. **Waits:** until both reports are taken; `-timeout` (default 1000 ms, must be positive) covers both. **Errors:** as `report`.

### text

```
obj text text ?-timeout ms?
```

Types `text` as on a US layout keyboard: for each character, a press (with left Shift where needed) and a release. Allowed are printable ASCII (0x20 to 0x7E) and the control characters backspace (`\b`), tab (`\t`), line feed (`\n`) and carriage return (`\r`), both typed as Enter, and escape (0x1B); DEL (0x7F) types Delete. An empty string returns at once.

**Returns:** empty.
**Waits:** until all reports are taken. `-timeout` defaults to 10000 ms for the whole string and must be positive. Each character takes two reports at the 10 ms polling interval, so a string of more than a few hundred characters needs a larger timeout.
**Errors:** `ESP_ERR_INVALID_ARG` when a character is outside the allowed set or `-timeout` is not positive; `ESP_ERR_INVALID_SIZE` for a string too long to hold its reports in memory; otherwise as `report`.

### release

```
obj release ?-timeout ms?
```

Sends a report with all keys and modifiers released.

**Returns:** empty. **Waits:** until the host takes it; `-timeout` (default 1000 ms) must be positive. **Errors:** as `report`.

## wifi_station

The Wi-Fi station of the chip: scanning, connecting to a network and reading the IPv4 address. There can be one object at a time.

Option: `CONFIG_DGX_TCL_EXTRA_WIFI`. On chips with a Wi-Fi radio (`SOC_WIFI_SUPPORTED`), on a chip without one through a second chip, as on the ESP32-P4 (`ESP_WIFI_REMOTE_ENABLED`; [what the program needs for it](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README.md#wi-fi-on-the-esp32-p4)), and on the `linux` target.

On the `linux` target the network of the computer stands for the Wi-Fi one. `connect` checks its arguments and succeeds at once with any name and password; `ip` is the address the computer reaches other networks from, or `127.0.0.1` when it reaches none; `scan` returns an empty list and `reason` 0. An object made with `-attach` is connected from the start.

### Constructor

```
wifi_station create name ?-attach?
wifi_station new ?-attach?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-attach` | flag | off | Without it the object initializes NVS, the network interface, the default event loop and the Wi-Fi driver, creates the station interface, sets station mode with storage in RAM and starts the driver, or joins `wifi_ap` in the one it has started; the program must not have initialized Wi-Fi. With it the object uses the station interface `WIFI_STA_DEF` that the program has already created; the driver must be in station or station plus access point mode. |

Errors:
- `ESP_ERR_INVALID_STATE` when another `wifi_station` object exists; without `-attach`, when the program has initialized Wi-Fi, or `esp_now` has started it without a station; with `-attach`, when the driver is in another mode or is started by another class of this component.
- `ESP_ERR_WIFI_NOT_INIT` with `-attach` when the program has not initialized Wi-Fi.
- `ESP_ERR_NOT_FOUND` with `-attach` when there is no `WIFI_STA_DEF` interface.
- `ESP_ERR_TIMEOUT` when the driver does not report the station start within 1 s.
- `ESP_ERR_NO_MEM`.
- Errors of `nvs_flash_init`, `esp_netif_init`, the event loop and the Wi-Fi driver, passed through.

`destroy` disconnects the station; the driver is stopped and deinitialized, and its interfaces destroyed, with the last of `wifi_station`, `wifi_ap` and `esp_now`. With the radio on a second chip the driver is only stopped, and it and the interfaces stay for the next object. An attached object leaves the driver and the interface to the program.

### scan

```
obj scan ?-hidden? ?-limit count?
```

Runs a blocking scan of all channels. `-hidden` includes networks with a hidden SSID. `-limit` (64), 1 to 65535, is the most networks returned.

**Returns:** a flat list of four items per network: SSID (text), RSSI in dBm (integer), primary channel (integer), security (one of `open`, `wep`, `wpa`, `wpa2`, `wpa_wpa2`, `enterprise`, `wpa3`, `wpa2_wpa3`, `owe`, `other`). An empty list when nothing is found.
**Waits:** yes, for the scan to finish, in a network task. There is no timeout option. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for `-limit` out of range; `ESP_ERR_INVALID_STATE` while `connect` or another `scan` of this object runs; `ESP_ERR_NO_MEM`; driver errors passed through (`ESP_ERR_WIFI_TIMEOUT` among them). Works on an attached object too.

### connect

```
obj connect -ssid name ?-password text? ?-timeout ms?
```

Connects to the network `-ssid` (1 to 32 bytes, required) with `-password` (up to 64 bytes, empty for an open network). The driver scans all channels, tries access points by signal strength and retries each once. `-timeout` (15000) is how long to wait for an IPv4 address; it must be above 0.

**Returns:** empty, once the station has an IPv4 address.
**Waits:** yes, up to `-timeout`, in a network task. On timeout the station disconnects. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for an empty or too long SSID, a too long password, a NUL byte in either, or `-timeout` 0 or below; `ESP_ERR_INVALID_STATE` on an attached object, while `scan` or `connect` runs, or when the station is already associated (call `disconnect` first); `ESP_ERR_TIMEOUT`; `ESP_ERR_NO_MEM`; driver errors passed through.

### disconnect

```
obj disconnect
```

Disconnects from the access point.

**Returns:** empty.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_STATE` on an attached object or while `scan` or `connect` runs; driver errors passed through.

### connected

```
obj connected
```

**Returns:** boolean: true when the station is associated, its interface is up and it has a non-zero IPv4 address (on an owned object, also after the "got IP" event).
**Waits:** no.

### ip

```
obj ip
```

**Returns:** the IPv4 address of the station as dotted text.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_STATE` when the station has no address; errors of `esp_wifi_sta_get_ap_info` (for example `ESP_ERR_WIFI_NOT_CONNECT`) passed through.

### reason

```
obj reason
```

**Returns:** integer: the reason code (`wifi_err_reason_t`) of the last disconnection from the access point; 0 when there was none since the object was created or since the last `connect` started. On an attached object, the disconnection events are not tracked and the result stays 0.
**Waits:** no.


## wifi_ap

The chip as a Wi-Fi access point with a DHCP server: phones and other boards join it and reach the servers of the program without a router. There can be one object at a time.

Option: `CONFIG_DGX_TCL_EXTRA_WIFI_AP`. On the same chips as `wifi_station`, with `CONFIG_ESP_WIFI_SOFTAP_SUPPORT` on, as it is by default, and on the `linux` target.

It works alone or beside `wifi_station` and `esp_now`; they may be created and destroyed in any order, with the one exception that [`esp_now`](#esp_now) tells of. The radio has one channel. When the station is connected to a network, the access point works on the channel of that network, and it moves, with its clients, when the station connects to one on another channel. While the station scans, the clients wait. Packets are not passed between the two networks.

On the `linux` target the network of the computer stands for that of the access point: the options are checked as on a chip, `ip` is the address the computer reaches other networks from, as for `wifi_station`, and nobody joins.

### Constructor

```
wifi_ap create name -ssid name ?-password text? ?-channel number? ?-address address? ?-max_clients count? ?-hidden? ?-notify?
wifi_ap create name -attach ?-notify?
wifi_ap new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-ssid` | text | required | The name of the network, 1 to 32 bytes. Not with `-attach`. |
| `-password` | text | empty | 8 to 63 bytes, for WPA2. Empty: an open network. A shorter one is an error, not an open network. |
| `-channel` | integer | 0 | The Wi-Fi channel, 1 to 14 as the country allows; 0: the one the radio is on, which is 1 when nothing else uses it. |
| `-address` | text | `192.168.4.1` | The IPv4 address of the chip, four numbers. Clients get addresses of the same 255.255.255.0 network, and that of the chip as their router and DNS server. |
| `-max_clients` | integer | 4 | How many clients can be joined at a time: up to 15 on ESP32, ESP32-S2 and ESP32-S3, 4 on ESP32-C2, 10 on the other chips. |
| `-hidden` | flag | off | Do not announce the name. |
| `-attach` | flag | off | Use the access point that the program has started, with the interface `WIFI_AP_DEF`. Not with `-ssid` or `-password`; the other options of the network are ignored. |
| `-notify` | flag | off | Call `on_join` and `on_leave`. |

Errors:
- `ESP_ERR_INVALID_ARG` for an option out of its range.
- `ESP_ERR_INVALID_STATE` when another `wifi_ap` object exists; without `-attach`, when the program has initialized Wi-Fi; with `-attach`, when the driver has no access point or is started by another class of this component.
- `ESP_ERR_WIFI_NOT_INIT` with `-attach` when the program has not initialized Wi-Fi; `ESP_ERR_NOT_FOUND` when there is no `WIFI_AP_DEF` interface.
- `ESP_ERR_TIMEOUT` when the driver does not report the start within 1 s.
- `ESP_ERR_NO_MEM`; errors of NVS, of the network interface and of the Wi-Fi driver, passed through.

`destroy` ends the access point and disconnects its clients. An attached object leaves it to the program.

### ip

```
obj ip
```

**Returns:** the IPv4 address of the chip in the network of the access point, as dotted text.
**Waits:** no.

### channel

```
obj channel
```

**Returns:** integer: the channel the radio is on.
**Waits:** no.

### clients

```
obj clients
```

**Returns:** a flat list of three items per client: its MAC address (`a0:b7:65:00:00:01`), its IPv4 address, empty until the DHCP server has given one, and its RSSI in dBm (integer).
**Waits:** no.
**Errors:** `ESP_ERR_NO_MEM`; errors of the driver passed through.

### on_join, on_leave (callbacks)

```
method on_join mac
method on_leave mac
```

Called in the task of the interpreter when a client has joined the access point or left it, when the object was created with `-notify`. `mac` is the address of the client; it has no IPv4 address yet when it joins. A subclass defines the methods. If the message ring of the interpreter is full, the notification is lost.

## captive_dns

A DNS server that gives one address, that of the board, for every name. A phone that joins an access point asks for a page of its maker to see whether there is an internet; with this server it gets the page of the board and offers to open it. `captive_dns` is a Tcl class (`tcl/captive_dns.tcl`) that inherits from `udp_socket`.

Available with `CONFIG_DGX_TCL_EXTRA_UDP_SOCKET`. The interpreter does not load the file: it is compiled into the same module as the script that uses it, by naming both files in `dgx_tcl_need()`:

```cmake
idf_component_get_property(extra_dir jef-sure__dgx-tcl-extra COMPONENT_DIR)
dgx_tcl_need(app.tcl "${extra_dir}/tcl/captive_dns.tcl")
```

### Constructor

```
captive_dns create name -address address ?-port port?
captive_dns new -address address ?-port port?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-address` | text | required | The IPv4 address to answer with, four numbers. The server listens on it too. |
| `-port` | integer | 53 | The UDP port. |

The server works by itself, in a script of its own, until `destroy`. A question of an IPv4 address is answered with `-address`, to be kept for 10 seconds; any other question, such as one of an IPv6 address, gets an answer without records. What is not a question is ignored.

Errors: plain Tcl errors without the `ESP_ERR` code for an unknown option, an option without a value or an address that is not four numbers; errors of the constructor of `udp_socket`. On the `linux` target an ordinary user may not open port 53: give another one.

## esp_now

ESP-NOW: packets of up to 250 bytes between chips with a Wi-Fi radio, without an access point.

Option: `CONFIG_DGX_TCL_EXTRA_ESP_NOW`. Chips with Wi-Fi (`SOC_WIFI_SUPPORTED`).

There can be one object. If the Wi-Fi driver is already started, by `wifi_station`, `wifi_ap` or the program, the object uses it; otherwise it starts the driver itself. A script that needs `wifi_station` too creates it before `esp_now`, which starts the radio without the network interface of a station. Apart from that the three classes may be created and destroyed in any order, and the driver works until the last of them is destroyed.

Both sides must be on one channel. The radio has a single channel, and once a station is connected it is that of the access point; beside `wifi_ap` it is the channel of that access point. While the object exists, the radio of a connected station listens all the time, as ESP-NOW does by default, and does not sleep between the beacons; with Bluetooth in the same program it shares the time with it.

On the `linux` target programs of one computer hear each other when the environment variable `DGX_ESP_NOW` gives them the same UDP port. Without it nobody hears: a broadcast succeeds, and a packet to an address is not delivered. The channel is always 1.

### Constructor

```
esp_now create name ?-option value? ...
esp_now new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-channel` | integer | 0 | Wi-Fi channel; 0: the current one, which is 1 when the object starts the driver. |
| `-queue` | integer | 8 | Packets that wait for `receive`, 1 to 256. |
| `-notify` | flag | off | Call `on_packet` for each packet. |

Errors:
- `ESP_ERR_INVALID_ARG` for a channel or a queue out of range.
- `ESP_ERR_INVALID_STATE` when there is another `esp_now` object, or when a channel is asked for other than that of the access point the station is connected to, or of the access point of this chip.
- `ESP_ERR_NO_MEM`; errors of the Wi-Fi driver, of ESP-NOW and of NVS, passed through.

### mac

```
obj mac
```

**Returns:** the address of this chip that the others send to, as `aa:bb:cc:dd:ee:ff`.
**Waits:** no.

### channel

```
obj channel
```

**Returns:** integer: the channel the radio is on.
**Waits:** no.

### add_peer

```
obj add_peer mac ?-key bytes?
```

Adds a chip to send to; there can be 19. Packets are received from any chip, added or not. With `-key`, 16 bytes, packets to this chip are encrypted, and both sides add each other with the same key. The broadcast address `ff:ff:ff:ff:ff:ff` is there from the start.

**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for a wrong address or length of the key; `ESP_ERR_ESPNOW_EXIST` for an address already added; `ESP_ERR_ESPNOW_FULL`.

### remove_peer

```
obj remove_peer mac
```

**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for a wrong address; `ESP_ERR_ESPNOW_NOT_FOUND`.

### send

```
obj send mac data ?-timeout ms?
```

Sends `data`, 1 to 250 bytes, to an address that has been added. `-timeout` (1000) is above 0. Calls from several scripts go out one after another.

**Returns:** boolean, whether the radio of the other side confirmed the packet. It says nothing of the script there: it may have no `esp_now` object yet, a full queue or another key. A broadcast is confirmed by nobody, so for it 1 means only that it was sent.
**Waits:** yes, for the confirmation. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for a wrong address, size or timeout; `ESP_ERR_ESPNOW_NOT_FOUND` for an address not added; `ESP_ERR_TIMEOUT`; `ESP_ERR_INVALID_STATE` when the object is destroyed during the wait; `ESP_ERR_NO_MEM` and other errors of `esp_now_send()`.

### receive

```
obj receive ?-timeout ms?
```

Takes one packet from the queue.

**Returns:** a dictionary with keys `from` (the address of the sender), `broadcast` (1 for a packet to everyone, 0 for one to this chip), `rssi` (dBm) and `data` (bytes). Empty when no packet comes before the timeout.
**Waits:** `-timeout` (0): 0 checks once, -1 waits without a limit. A non-zero timeout is not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_INVALID_STATE` when the object is destroyed during the wait; `ESP_ERR_NO_MEM`.

### lost

```
obj lost
```

**Returns:** integer: the packets received and dropped since the object was created, for a full queue or a lack of memory.
**Waits:** no.

### on_packet (callback)

```
method on_packet count
```

Called in the task of the interpreter for each packet put in the queue, when the object was created with `-notify`. `count` is the number of packets that wait. The callback takes them with `my receive`. A subclass defines the method. If the message ring of the interpreter is full, the notification is lost and the packet stays in the queue.

## http_server

An HTTP server on `esp_http_server` that passes every request to the script, which does its own routing. One request is handled at a time: the server task holds a request until the script answers it or `-request_timeout` expires. With WebSocket support the same server also accepts WebSocket connections on one path.

Option: `CONFIG_DGX_TCL_EXTRA_HTTP_SERVER`. The WebSocket methods and the `-ws_path` and `-ws_queue` options need `CONFIG_DGX_TCL_EXTRA_HTTP_WS` as well, which turns on `CONFIG_HTTPD_WS_SUPPORT` and `CONFIG_HTTPD_WS_POST_HANDSHAKE_CB_SUPPORT`.

### Constructor

```
http_server create name ?-port port? ?-control_port port? ?-max_body bytes? ?-request_timeout ms? ?-ws_path path? ?-ws_queue count?
http_server new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-port` | integer | 80 | TCP port, 1 to 65535. |
| `-control_port` | integer | 32768 | UDP control port of `esp_http_server`, 1 to 65535. Two servers need different control ports. |
| `-max_body` | integer | 4096 | Largest request body in bytes, 0 or more. Also the largest WebSocket message, received or sent. |
| `-request_timeout` | integer | 10000 | Milliseconds the script has to answer a request, above 0. An unanswered request gets 408. |
| `-ws_path` | text | empty | Path of the WebSocket endpoint, for example `/ws`. Must start with `/` and contain no `*`, `?` or NUL. Empty: no WebSocket endpoint. |
| `-ws_queue` | integer | 8 | Length of the WebSocket event queue, above 0. Checked even without `-ws_path`. |

Every path and method other than the WebSocket endpoint goes to the script. A request whose body exceeds `-max_body` gets 413 and does not reach the script. A body that stops arriving gets 408.

Errors:
- `ESP_ERR_INVALID_ARG` for a value out of range, an invalid `-ws_path`, or a `-request_timeout` too large for the tick counter.
- `ESP_ERR_NOT_SUPPORTED` for a non-empty `-ws_path` in a build without WebSocket support.
- `ESP_ERR_NO_MEM`.
- Errors of `esp_netif_init`, `httpd_start` and `httpd_register_uri_handler` passed through (a port in use among them).

### wait

```
obj wait ?-timeout ms?
```

Takes the request that the server holds and that has not been returned yet.

**Returns:** a dict with keys `id` (integer, the number to pass to `respond`), `method` (text, upper case, for example `GET`), `path` (text, without the query, not URL-decoded), `query` (text after `?`, not URL-decoded, empty when absent), `body` (bytes). Empty when no request comes before the timeout.
**Waits:** `-timeout` (-1): -1 waits without a limit, 0 checks and returns at once, a positive value waits up to that many milliseconds. A non-zero timeout is not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_INVALID_STATE` when the object is destroyed during the wait; `ESP_ERR_NO_MEM`.

### respond

```
obj respond id ?-status code? ?-type mime? ?-body bytes?
obj respond id -pack pack -file path ?-status code? ?-type mime?
```

Answers the request `id`. `-status` (200), 200 to 599; the reason phrase is filled in for 200, 201, 204, 400, 401, 403, 404, 405, 408, 500 and 503 and left empty for other codes. `-type` is the Content-Type, without CR, LF or NUL; when it is empty or omitted, the type is `text/plain` for `-body` and is chosen by the file name for `-file`. `-body` (empty) is the response body. A HEAD request is answered with the head alone: its Content-Length is the length of the body, and the body is not sent.

`-file` sends a file of the pack `-pack`, which the program lends to the scripts, for example `obj respond $id -pack &res -file www/index.html`. The file is sent from flash without a copy in memory, and from a pack that is not mapped in pieces of 1024 bytes. The type is known for the extensions `.html`, `.htm`, `.css`, `.js`, `.json`, `.txt`, `.svg`, `.png`, `.jpg`, `.jpeg`, `.gif`, `.ico`, `.wav` and `.gz`; other files are `application/octet-stream`. `-file` cannot be given with `-body` or with the status 204 or 304, which have no body.

**Returns:** empty, once the server task has sent the response.
**Waits:** yes, until the response is sent. No timeout option. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for a status or type out of range, `-pack` without `-file`, `-file` with `-body` or with the status 204 or 304, or a `-file` that is a directory; `ESP_ERR_NOT_FOUND` when the pack has no such file, and the request then still waits for an answer; `ESP_ERR_INVALID_STATE` when `id` is not the request the server holds, has not been returned by `wait`, was already answered, or has expired; `ESP_ERR_NO_MEM`; send errors of `esp_http_server` passed through.

### ws_wait

```
obj ws_wait ?-timeout ms?
```

Takes the next WebSocket event from the queue.

**Returns:** a dict with keys `event` (one of `open`, `message`, `close`) and `client` (integer id of the connection). A `message` also has `type` (`text` or `binary`) and `data` (text for `text`, bytes for `binary`). Empty when no event comes before the timeout.
Events: `open` when a handshake completes; `message` for each complete message (fragments are reassembled); `close` when the connection closes for any reason. A plain GET of the path without an upgrade gets 400 and makes no event. The server answers PING itself and closes the connection on a CLOSE frame, on a message over `-max_body`, on text that is not valid UTF-8, or on a protocol error.
**Waits:** `-timeout` (0): 0 checks and returns at once, -1 waits without a limit, a positive value waits up to that many milliseconds. A non-zero timeout is not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_STATE` without `-ws_path` or when the object is destroyed during the wait; `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_NO_MEM`; `ESP_ERR_NOT_SUPPORTED` in a build without WebSocket support.

### ws_send

```
obj ws_send client data ?-type text|binary?
```

Sends one unfragmented message to the connection `client`. `-type` (`text`) takes `data` as text, `binary` as bytes. The size must not exceed `-max_body`.

**Returns:** empty, once the frame is sent.
**Waits:** yes, until the server task has sent the frame. The task also sends it while an HTTP request waits for its answer; while the body of a request is arriving, the frame waits for the end of the body. No timeout option. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_STATE` without `-ws_path`, for an unknown or closed `client`, or while the server stops; `ESP_ERR_INVALID_SIZE` over `-max_body`; `ESP_ERR_NO_MEM`; errors of `httpd_queue_work` and `httpd_ws_send_frame_async` passed through; `ESP_ERR_NOT_SUPPORTED` in a build without WebSocket support.

### ws_clients

```
obj ws_clients
```

**Returns:** a list of the integer ids of the open WebSocket connections, empty when there are none or without `-ws_path`.
**Waits:** no.
**Errors:** `ESP_ERR_NOT_SUPPORTED` in a build without WebSocket support.

### ws_lost

```
obj ws_lost
```

**Returns:** integer: the number of WebSocket events lost because the queue was full or memory ran out, since the object was created. 0 without `-ws_path`.
**Waits:** no.
**Errors:** `ESP_ERR_NOT_SUPPORTED` in a build without WebSocket support.


## mdns

The mDNS responder of the Espressif mDNS component: announces the host name and services on the local network. There can be one object, and the program must not have started mDNS itself.

Option: `CONFIG_DGX_TCL_EXTRA_MDNS`. The component manager adds `espressif/mdns` when the option is on, and always on ESP-IDF 5.4.

On the `linux` target the arguments are checked and nothing is announced: other computers do not find the program by this name.

### Constructor

```
mdns create name -hostname host
mdns new -hostname host
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-hostname` | text | required | Host name without `.local`: 1 to 63 ASCII letters, digits and `-`, starting and ending with a letter or digit. |

Errors:
- `ESP_ERR_INVALID_ARG` for an invalid host name.
- `ESP_ERR_INVALID_STATE` when another `mdns` object exists or mDNS already has a host name.
- `ESP_ERR_NO_MEM`.
- Errors of `esp_netif_init`, the default event loop, `mdns_init` and `mdns_hostname_set` passed through.

`destroy` stops the responder and withdraws its services (`mdns_free`).

### add_service

```
obj add_service service port ?-protocol tcp|udp?
```

Announces a service. `service` is `_` followed by 1 to 62 characters with the same rules as the host name, for example `_http`. `port` is 1 to 65535. `-protocol` (`tcp`) gives `_tcp` or `_udp`.

**Returns:** empty.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for an invalid service name or port; errors of `mdns_service_add` passed through.

### remove_service

```
obj remove_service service ?-protocol tcp|udp?
```

Withdraws a service added before.

**Returns:** empty.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for an invalid service name; errors of `mdns_service_remove` passed through.


## clock

A command for the system time: reading it, formatting it, reading a time from text, moving it by days or months and setting the time zone. It does not set the time; `sntp` or the program does.

Option: `CONFIG_DGX_TCL_EXTRA_CLOCK` (also adds `sntp`).

### clock seconds

```
clock seconds
```

**Returns:** `int64_t`: seconds since 1970-01-01 00:00:00 UTC from the system clock.
**Waits:** no.
**Errors:** none.

The seconds are an [integer of 64 bits](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-reference-en.md#integers-of-64-bits), so the clock goes on after 19 January 2038, when 32 bits run out. The difference of two times is one too, and commands that take an integer, such as `after`, take it when it fits in 32 bits. A time that has been a text, read from a file for example, becomes a number again by `[int64_t $text]`; the commands of `clock` take it as it is.

All of `clock` works with the years 0000 to 9999; a time outside them is `ESP_ERR_INVALID_SIZE`.

### Time zones of clock

`clock tm`, `format`, `scan` and `add` count in the time zone of the program, which `clock timezone` sets. The option `-timezone zone` gives one call another: a POSIX TZ string, as for `clock timezone`, or `UTC` or `GMT`, with a colon before it or without. An empty one is the zone of the program. The time zone of the program stays as it is, for other tasks too.

```tcl
set tokyo [clock tm [clock seconds] -timezone JST-9]
puts [clock format [clock seconds] -timezone {EST5EDT,M3.2.0,M11.1.0} -format {%H:%M %Z}]
puts [clock format [clock seconds] -timezone UTC]
```

A chip has no database of time zones, so names such as `:Europe/Berlin` are refused. `ESP_ERR_INVALID_ARG` is the error for a string that is not a zone.

**Deprecated:** `-gmt boolean`, the older option of Tcl. `-gmt 1` is `-timezone GMT`, and `-gmt 0` changes nothing. It will be removed in version 1.0; until then the first call with `-gmt 1` writes a warning to the log. Both options in one call are `ESP_ERR_INVALID_ARG`.

### clock milliseconds, clock microseconds

```
clock milliseconds
clock microseconds
```

The same moment as `clock seconds` in milliseconds or in microseconds. The system clock jumps when `sntp` or the program sets it; `uptime` is for measuring how long something takes.

**Returns:** `int64_t`: milliseconds or microseconds since 1970-01-01 00:00:00 UTC.
**Waits:** no.
**Errors:** none.

### clock tm

```
clock tm seconds ?-timezone zone?
```

The date and time as a structure of numbers, `struct tm` of C with its names without `tm_`.

| Field | Meaning |
| --- | --- |
| `sec`, `min`, `hour` | seconds 0-60, minutes 0-59, hours 0-23 |
| `mday` | the day of the month, 1-31 |
| `mon` | months since January, 0-11 |
| `year` | years since 1900: 126 is 2026 |
| `wday` | days since Sunday, 0-6 |
| `yday` | days since 1 January, 0-365 |
| `isdst` | above 0 in summer time, 0 outside it, below 0 when it is not known |

```tcl
set t [clock tm [clock seconds]]
puts [format "%02d:%02d, %d.%d.%d" $t(hour) $t(min) $t(mday) [expr {$t(mon) + 1}] [expr {$t(year) + 1900}]]
```

**Returns:** structure.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_SIZE` for a time outside the years 0000 to 9999; `ESP_ERR_INVALID_ARG` for one that cannot be converted.

### clock format

```
clock format seconds ?-format pattern? ?-timezone zone?
```

Formats `seconds` (an integer, seconds since 1970) with `strftime` of ESP-IDF. `-format` (`%a %b %d %H:%M:%S %Z %Y`) takes the conversions of `strftime`; an empty pattern gives an empty result. `%Z`, `%z` and `%s` follow `-timezone`.

**Returns:** text.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for a NUL byte in the pattern or a time that cannot be converted; `ESP_ERR_INVALID_SIZE` for a time outside the years 0000 to 9999 or when the result is longer than 128 bytes per pattern byte (plus one); `ESP_ERR_NO_MEM`.

### clock scan

```
clock scan text -format pattern ?-timezone zone?
```

The reverse of `clock format`: reads `text` by `pattern` and gives the seconds since 1970. The whole text has to match the pattern.

| In the pattern | Reads |
| --- | --- |
| `%Y`, `%y` | the year, of four digits or of two: 69-99 are 1969-1999, 00-68 are 2000-2068 |
| `%m`; `%b`, `%B`, `%h` | the month, 1-12; its English name, whole or the first three letters, in any case |
| `%d`, `%e` | the day of the month |
| `%H`, `%M`, `%S` | hours 0-23, minutes, seconds |
| `%I`, `%p` | hours 1-12, `AM` or `PM` in any case |
| `%F`, `%T`, `%R` | the same as `%Y-%m-%d`, `%H:%M:%S`, `%H:%M` |
| `%a`, `%A` | the English name of the day of the week; it is not compared with the date |
| `%z` | the offset from UTC: `Z`, `+01`, `+0100` or `+01:00`; it is used instead of the time zone, that of `-timezone` too |
| `%s` | seconds since 1970; the other fields are then ignored |
| `%%` | a percent sign |
| a space | any number of spaces, tabs and line ends, none too |

Any other character stands for itself. Numbers may have fewer digits, and spaces before them.

Without a date in the pattern it is today. Without the year it is this year, and with the day alone this month; a month or a day missing after a given year or month is the first. Missing hours, minutes and seconds are 0.

When the clocks are moved back, one hour comes twice: `clock scan` gives the first one. A time that is skipped when they are moved forward is counted on from the time before the change: 02:30 becomes 03:30.

**Returns:** `int64_t`: seconds since 1970-01-01 00:00:00 UTC.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` when the text does not match the pattern or there is no such date; `ESP_ERR_NOT_SUPPORTED` for a conversion that is not in the table; `ESP_ERR_INVALID_SIZE` when the time in UTC is outside the years 0000 to 9999.

### clock add

```
clock add seconds ?count unit ...? ?-timezone zone?
```

Moves the time `seconds` by each `count` of `unit`, from left to right. `count` is an integer and may be negative; `unit` is `seconds`, `minutes`, `hours`, `days`, `weeks`, `months` or `years`, also without the `s`. The time zone matters for days, weeks, months and years.

- Seconds, minutes and hours are added as they are.
- Days, weeks, months and years move the date and keep the time of day, also when the clocks are moved in between: `1 day` may be 23 or 25 hours. A time that comes twice or is skipped on that date is taken as by `clock scan`.
- A day that the month does not have becomes the last one of it: a month after 31 January is 28 or 29 February.

```tcl
set next [clock add [clock seconds] 1 week]
set last_day [clock add [clock scan 2026-12-01 -format %F] 1 month -1 day]    ;# 2026-12-31
```

**Returns:** `int64_t`: seconds since 1970-01-01 00:00:00 UTC.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for an unknown unit or a count without one; `ESP_ERR_INVALID_SIZE` when the time, also after a part of the words, is outside the years 0000 to 9999; a count that is not an integer.

### clock timezone

```
clock timezone zone
```

Sets the `TZ` environment variable to `zone`, a POSIX TZ string such as `CET-1CEST,M3.5.0,M10.5.0/3`, and applies it. The string is not checked.

**Returns:** empty.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for a NUL byte; `ESP_ERR_NO_MEM` when `setenv` fails.


## sntp

The SNTP client of ESP-IDF (`esp_netif_sntp`): sets the system clock from a time server. There can be one object, and the program must not have started SNTP itself.

On the `linux` target the computer keeps its own time: no server is asked, and the clock is synchronized as soon as the object is made.

Option: `CONFIG_DGX_TCL_EXTRA_CLOCK`.

### Constructor

```
sntp create name ?-server host?
sntp new ?-server host?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-server` | text | `pool.ntp.org` | Name or address of the time server, non-empty, without NUL. |

The client starts at once and does not wait for synchronization.

Errors:
- `ESP_ERR_INVALID_ARG` for an empty server or a NUL byte.
- `ESP_ERR_INVALID_STATE` when another `sntp` object exists or SNTP is already running.
- `ESP_ERR_NO_MEM`.
- Errors of `esp_netif_init` and `esp_netif_sntp_init` passed through.

`destroy` stops the client; the system clock keeps running.

### wait

```
obj wait ?-timeout ms?
```

Waits for the first synchronization after the object was created.

**Returns:** empty, once the clock is synchronized.
**Waits:** `-timeout` (15000): -1 waits without a limit; 0 returns at once, with success if the clock is synchronized and `ESP_ERR_TIMEOUT` otherwise; a positive value waits up to that many milliseconds. Returns at once when already synchronized. Not allowed in a light context, unless already synchronized or with timeout 0.
**Errors:** `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_TIMEOUT`; `ESP_ERR_INVALID_STATE` when the object is destroyed during the wait; `ESP_ERR_NO_MEM`.

### synced

```
obj synced
```

**Returns:** boolean: true once the clock has been synchronized since the object was created. It stays true.
**Waits:** no.


## json

Reads JSON (RFC 8259) without making a tree of it in memory, and writes it with the types the script names.

Always built. Works the same on the `linux` target.

In the commands that read, `text` is one whole JSON value, with white space around it or not, and `path` the way to a value inside it: the key of a member for an object, the number of an element from 0 for an array. Without a path the command takes the whole value. If an object has the same key twice, the last one counts.

`text` may be the bytes a network command returned: bytes that are well-formed UTF-8 are read as UTF-8. Any other value is read as the text it is. The strings and keys the writing commands get are read the same way.

Each reading command checks the whole text first. Its errors have an `-errorcode` of their own:

- `{JSON SYNTAX n}` when the text is not JSON; `n` is the byte, from 0, where it stops being so. A text cut short gives it too.
- `{JSON DEPTH n}` when more than 64 arrays and objects are open at once.
- `{JSON NOTFOUND n}` when the path leads nowhere; `n` is the number, from 0, of the path element that was not found.

### get

```
json get text ?key ...?
```

**Returns:** the value at the path:

| JSON | Result |
| --- | --- |
| string | its text, the escapes decoded; `\u0000` becomes a NUL character, half of a surrogate pair U+FFFD |
| number | the number as it is written, no digit lost |
| `true`, `false` | 1, 0 |
| `null` | the empty string |
| object, array | its JSON text, for the commands of `json` to read |

Arithmetic takes a number as any other in Tcl: an integer outside 32 bits is the error `integer overflow`, and a float is rounded to about 7 digits.

**Waits:** no.
**Errors:** `JSON SYNTAX`, `JSON DEPTH`, `JSON NOTFOUND`; `ESP_ERR_NO_MEM`.

### items

```
json items text ?key ...?
```

**Returns:** one level of an array or an object, each value as `get` returns it: for an array the list of its elements, for an object a dictionary of its members. The empty string for an empty one.
**Waits:** no.
**Errors:** as `get`, and `{JSON TYPE 0}` when the value is neither an array nor an object.

### type

```
json type text ?key ...?
```

**Returns:** one of `object`, `array`, `string`, `number`, `bool`, `null`.
**Waits:** no.
**Errors:** `JSON SYNTAX`, `JSON DEPTH`, `JSON NOTFOUND`.

### exists

```
json exists text ?key ...?
```

**Returns:** boolean, whether the path leads to a value; a `null` is one.
**Waits:** no.
**Errors:** `JSON SYNTAX`, `JSON DEPTH`.

### value

```
json value string|number|bool|json value
```

Makes the JSON text of one value:

| Type | What `value` is |
| --- | --- |
| `string` | text |
| `number` | a number as JSON writes it: `5`, `-2.5`, `1e+20`; not `0x10`, `.5`, `Inf` or `NaN` |
| `bool` | a Tcl boolean |
| `json` | JSON text, such as `null` or the result of another command of `json`; it is checked |

**Returns:** text of ASCII characters only: the others are written as `\uXXXX`, those past U+FFFF as a surrogate pair.
**Waits:** no.
**Errors:** `{JSON NUMBER n}` for what is not a number of JSON; `JSON SYNTAX` and `JSON DEPTH` for the type `json`; the error of Tcl for what is not a boolean; `ESP_ERR_NO_MEM`.

### array

```
json array string|number|bool|json values
```

Makes an array of the elements of the list `values`, all of one type. Values of several types go in as `json`: `json array json [list [json value string a] 1]`.

**Returns:** text, as `value`.
**Waits:** no.
**Errors:** as `value`.

### object

```
json object ?key type value ...?
```

Makes an object of the members given, in their order. The types are those of `value`, written whole. Keys are not compared: a key given twice is written twice.

**Returns:** text, as `value`.
**Waits:** no.
**Errors:** as `value`; `{JSON MEMBERS n}` when the words do not come in threes, `n` being their number; `{JSON TYPE n}` for an unknown type, `n` being the number of the word from 0.

## http_client

An HTTP and HTTPS client on `esp_http_client`. Each object makes one request at a time; redirects are not followed.

Option: `CONFIG_DGX_TCL_EXTRA_HTTP_CLIENT`.

### Constructor

```
http_client create name ?-timeout ms? ?-max_body bytes? ?-max_headers bytes? ?-ca pem?
http_client new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-timeout` | integer | 10000 | Timeout of each network operation in milliseconds, above 0. |
| `-max_body` | integer | 16384 | Largest response body in bytes, 0 or more. |
| `-max_headers` | integer | 4096 | Largest size of the response headers, and of the request headers, in bytes, above 0. |
| `-ca` | text | empty | CA certificate in PEM for HTTPS. Empty: the ESP certificate bundle, when `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE` is on. Ignored for `http://`. |

Errors:
- `ESP_ERR_INVALID_ARG` for a value out of range or a NUL byte in `-ca`.
- `ESP_ERR_NO_MEM`.
- Errors of `esp_netif_init` and the default event loop passed through.

### request

```
obj request get|post|put|delete|head|patch|options url ?-body bytes? ?-headers list?
```

Sends a request and reads the whole response. `url` starts with `http://` or `https://` and has no CR, LF or NUL. `-body` (empty) is sent with a Content-Length equal to its size; `head` takes no body. `-headers` (empty) is a list of name-value pairs; names are HTTP tokens, values have no CR, LF or NUL, and `Content-Length` and `Transfer-Encoding` are refused. Each pair takes the length of name and value plus 2 bytes out of `-max_headers`. The response body may come with a length, chunked, or until the connection closes. HTTPS checks the server certificate against `-ca` or the bundle, so the clock must be set first.

**Returns:** a dict with keys `status` (integer, 100 to 599; error codes and redirects are returned, not raised), `headers` (bytes: each response header as `Name: value` followed by CRLF, in the order received, repeated names kept), `body` (bytes; empty for `head`, 1xx, 204 and 304).
**Waits:** yes, until the response is read, in a network task. No Tcl-level timeout: `-timeout` of the constructor limits each network operation. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for an invalid URL, header or body, an odd-length header list; `ESP_ERR_INVALID_SIZE` when the request headers exceed `-max_headers`, or the response headers exceed `-max_headers` or the body `-max_body`; `ESP_ERR_NOT_SUPPORTED` for `https://` without `-ca` in a build without the certificate bundle; `ESP_ERR_INVALID_STATE` while another request of the object runs, or when the object is destroyed; `ESP_ERR_TIMEOUT`; `ESP_ERR_HTTP_FETCH_HEADER` when the response headers cannot be read; `ESP_ERR_INVALID_RESPONSE` for a status out of range or a body cut short; `ESP_FAIL` for a failed write or read; `ESP_ERR_NO_MEM`; errors of `esp_http_client_open` (connection and TLS errors) passed through.


## mqtt_client

An MQTT 3.1.1 client on ESP-MQTT. Events from the broker go into a queue that the script reads with `wait`; with `-notify` a subclass is also told of each event.

Option: `CONFIG_DGX_TCL_EXTRA_MQTT`. On ESP-IDF 5 ESP-MQTT is part of the SDK; on ESP-IDF 6 the component manager adds `espressif/mqtt`.

### Constructor

```
mqtt_client create name -uri uri ?-client_id id? ?-username user? ?-password text? ?-ca pem? ?-keepalive s? ?-reconnect boolean? ?-max_message bytes? ?-queue count? ?-notify?
mqtt_client new -uri uri ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-uri` | text | required | Broker URI, `mqtt://` or `mqtts://`. |
| `-client_id` | text | empty | Client identifier. Empty: ESP-MQTT makes one from the MAC address. On the `linux` target it has no address and gives every program the same one, and a broker drops the first of two clients with one identifier: give your own there. |
| `-username` | text | empty | User name; empty for none. |
| `-password` | text | empty | Password; empty for none. |
| `-ca` | text | empty | CA certificate in PEM. Only with `mqtts://`. Empty: the ESP certificate bundle, when `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE` is on. |
| `-keepalive` | integer | 60 | Keep-alive interval in seconds, 1 to 65535. |
| `-reconnect` | boolean | 1 | Reconnect automatically after the connection is lost. Each connection starts a clean session. |
| `-max_message` | integer | 16384 | Largest received message, topic and payload together, in bytes, above 0. Also limits what `subscribe`, `unsubscribe` and `publish` accept. The outbox holds up to `-max_message` × `-queue` + 1024 bytes. |
| `-queue` | integer | 8 | Length of the event queue, above 0. |
| `-notify` | flag | off | Call `on_event` of the object for each queued event. Needs the message ring of the interpreter. |

Errors:
- `ESP_ERR_INVALID_ARG` for a URI with another scheme, a NUL byte in any text option, a value out of range, or `-ca` with `mqtt://`.
- `ESP_ERR_NOT_SUPPORTED` for `mqtts://` without `-ca` in a build without the certificate bundle.
- A Tcl error without an ESP code (`MQTT notifications need a Tcl message ring`) for `-notify` when the interpreter has no message ring.
- `ESP_ERR_NO_MEM`; `ESP_FAIL` when ESP-MQTT cannot create the client; errors of `esp_netif_init` passed through.

### connect

```
obj connect ?-timeout ms?
```

Starts the MQTT task and waits for the connection. `-timeout` (15000) must be above 0.

**Returns:** empty, once connected.
**Waits:** up to `-timeout`, in a network task. Returns early with an error if ESP-MQTT reports one. On failure the MQTT task is stopped. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for `-timeout` 0 or below; `ESP_ERR_INVALID_STATE` when the client is already started (connected, reconnecting, or lost without `-reconnect`: call `disconnect` first) or another operation of the object runs; `ESP_ERR_TIMEOUT`; the last TLS error of the failed attempt, or `ESP_FAIL` when there is none; errors of `esp_mqtt_client_start` passed through; `ESP_ERR_NO_MEM`.

### disconnect

```
obj disconnect
```

Stops the MQTT task. If the client was connected, a `disconnected` event with id 0 is queued. A message being reassembled is dropped and counted in `lost`.

**Returns:** empty.
**Waits:** yes, in a network task, until the task stops. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_STATE` when the client is not started or another operation of the object runs; errors of `esp_mqtt_client_stop` passed through.

### connected

```
obj connected
```

**Returns:** boolean: true between a `connected` event and a `disconnected` event or `disconnect`.
**Waits:** no.

### subscribe

```
obj subscribe topic ?-qos 0|1|2?
```

Sends SUBSCRIBE for `topic` (a filter; wildcards allowed) with `-qos` (0). The broker's answer comes as a `subscribed` event.

**Returns:** integer: the packet id.
**Waits:** yes, until ESP-MQTT has taken the packet, in a network task. Not for the broker's answer. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for an empty topic, a topic over 65535 bytes or over `-max_message`, a NUL byte, or `-qos` out of range; `ESP_ERR_INVALID_STATE` when not connected or another operation of the object runs; `ESP_ERR_NO_MEM` when the outbox is full or memory runs out; `ESP_FAIL` for other ESP-MQTT failures.

### unsubscribe

```
obj unsubscribe topic
```

Sends UNSUBSCRIBE for `topic`. The broker's answer comes as an `unsubscribed` event.

**Returns:** integer: the packet id.
**Waits:** as `subscribe`.
**Errors:** as `subscribe`.

### publish

```
obj publish topic payload ?-qos 0|1|2? ?-retain?
```

Publishes `payload` (bytes) to `topic` with `-qos` (0); with `-retain` the broker keeps the message for new subscribers. The topic must not contain `+` or `#`, and topic and payload together must not exceed `-max_message`. For QoS 1 and 2 the acknowledgement comes as a `published` event.

**Returns:** integer: the packet id; 0 for QoS 0.
**Waits:** as `subscribe`.
**Errors:** as `subscribe`, and `ESP_ERR_INVALID_ARG` for `+` or `#` in the topic or a payload over the limit.

### wait

```
obj wait ?-timeout ms?
```

Takes the next event from the queue.

**Returns:** a dict, or empty when no event comes before the timeout. Every event has `type` (text) and `id` (integer: the packet id the event refers to; for events without a packet its value has no meaning). By type:

| `type` | When | Other keys |
| --- | --- | --- |
| `connected` | the connection to the broker is up, after `connect` or an automatic reconnection | `session_present` (0 or 1) |
| `disconnected` | the connection is lost, or `disconnect` stopped a connected client (id 0) | none |
| `subscribed` | the broker answered SUBSCRIBE | `qos` (integer: the granted QoS, 128 when refused, -1 when the answer carried no code) |
| `unsubscribed` | the broker answered UNSUBSCRIBE | none |
| `published` | a QoS 1 or 2 publish was acknowledged | none |
| `deleted` | a QoS 1 or 2 message expired in the outbox without acknowledgement | none |
| `message` | a message arrived; fragments are reassembled first | `topic` (text), `payload` (bytes), `retain` (0 or 1), `dup` (0 or 1), `qos` (integer) |
| `error` | ESP-MQTT reported an error | `error_type` (integer, `esp_mqtt_error_type_t`), `reason` (integer, the CONNACK return code), `tls_error` (integer, the last `esp_err_t` of ESP-TLS), `socket_error` (integer, errno of the transport) |

**Waits:** `-timeout` (0): 0 checks and returns at once, -1 waits without a limit, a positive value waits up to that many milliseconds. A non-zero timeout is not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_INVALID_STATE` when the object is destroyed during the wait; `ESP_ERR_NO_MEM`.

### lost

```
obj lost
```

**Returns:** integer: the number of events lost since the object was created: messages over `-max_message`, messages cut short by a disconnection or with inconsistent fragments, events that did not fit in the queue, and events lost to a lack of memory.
**Waits:** no.

### on_event (callback)

```
method on_event type
```

Called in the task of the interpreter for each event put in the queue, when the object was created with `-notify`. The argument is the event type (`connected`, `message` and so on). The callback reads the event itself with `my wait`. A subclass defines the method. The notification goes through the message ring of the interpreter; if the ring is full, the notification is lost and the event stays in the queue.


## tcp_socket

A TCP socket: a client connection, a listening server socket, or a connection accepted by one. After `close` the same object can connect or listen again.

Option: `CONFIG_DGX_TCL_EXTRA_TCP_SOCKET`.

### Constructor

```
tcp_socket create name ?-family ipv4|ipv6?
tcp_socket new ?-family ipv4|ipv6?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-family` | one of `ipv4`, `ipv6` | `ipv4` | Address family for `connect` and `listen`. |

The constructor opens no descriptor; `connect` or `listen` does.

Errors:
- `ESP_ERR_NOT_SUPPORTED` for `ipv6` when lwIP is built without IPv6.
- `ESP_ERR_NO_MEM`.
- Errors of `esp_netif_init` passed through.

Errors of socket calls are raised with `-errorcode {POSIX message errno}`, where `message` is the `strerror` text.

### connect

```
obj connect host port ?-timeout ms?
```

Resolves `host` (a name or an address of the family) and connects to the first address that accepts. `port` is 1 to 65535. `-timeout` (15000) covers resolution and connection and must be above 0.

**Returns:** empty.
**Waits:** up to `-timeout`, in a network task. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for an empty host, a NUL byte, a port out of range, or `-timeout` 0 or below; `ESP_ERR_INVALID_STATE` when the socket is already open or connecting, or `close` or `destroy` came during the wait; `ESP_ERR_NOT_FOUND` when the name does not resolve; `ESP_ERR_TIMEOUT`; `ESP_FAIL` when every address refused; `ESP_ERR_NO_MEM`.

### listen

```
obj listen ?-address address? ?-port port? ?-backlog count?
```

Binds and listens. `-address` (empty: any address) is a numeric address of the family. `-port` (0: a free port chosen by the stack) is 0 to 65535. `-backlog` (4) is above 0. `SO_REUSEADDR` is set.

**Returns:** empty.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_ARG` for a port or backlog out of range or an address that is not numeric or not of the family; `ESP_ERR_INVALID_STATE` when the socket is already open or connecting; POSIX errors of `socket`, `bind` and `listen`.

### accept

```
obj accept client ?-timeout ms?
```

Accepts a connection on a listening socket and creates the `tcp_socket` object `client` for it, of the same family.

**Returns:** the name of the new object.
**Waits:** `-timeout` (0): 0 checks once, -1 waits without a limit, a positive value waits up to that many milliseconds. A non-zero timeout is not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_STATE` when the socket is not listening, or it is closed during the wait; `ESP_ERR_TIMEOUT` when no connection comes in time (with timeout 0, when none is waiting); `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_NO_MEM`; POSIX errors of `accept`.

### local

```
obj local
```

**Returns:** a dict with keys `address` (text) and `port` (integer) of the local end.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_STATE` when the socket is not open; POSIX errors of `getsockname`.

### peer

```
obj peer
```

**Returns:** a dict with keys `address` (text) and `port` (integer) of the remote end.
**Waits:** no.
**Errors:** `ESP_ERR_INVALID_STATE` when the socket is not open; POSIX errors of `getpeername` (`ENOTCONN` on a listening socket among them).

### read

```
obj read count ?-timeout ms?
```

Reads up to `count` bytes (0 or more). Returns as soon as `count` bytes have come, the peer has closed its side, or the timeout expires.

**Returns:** bytes, possibly fewer than `count` and possibly empty. `count` 0 returns empty bytes at once.
**Waits:** `-timeout` (0): 0 takes what is already received, -1 waits without a limit, a positive value waits up to that many milliseconds. A timeout is not an error. A non-zero timeout is not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for a negative `count` or `-timeout` below -1; `ESP_ERR_INVALID_STATE` on a listening or unopened socket, or when it is closed during the wait; `ESP_ERR_NO_MEM`; POSIX errors of `recv`. When an error comes after some bytes have been read, `read` returns those bytes, and the next `read` or `write` raises the error.

### write

```
obj write data ?-timeout ms?
```

Writes the bytes `data`.

**Returns:** integer: the number of bytes written, fewer than the size of `data` if the timeout expired or the connection broke. Empty `data` returns 0 at once.
**Waits:** `-timeout` (1000): 0 writes what fits at once, -1 waits without a limit, a positive value waits up to that many milliseconds. A timeout is not an error. A non-zero timeout is not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_INVALID_STATE` on a listening or unopened socket, or when it is closed during the wait; `ESP_ERR_NO_MEM`; POSIX errors of `send`. When an error comes after some bytes have been written, `write` returns their number, and the next `read` or `write` raises the error.

### eof

```
obj eof
```

**Returns:** boolean: true once `read` has seen the peer close its side. `close` resets it.
**Waits:** no.

### close

```
obj close
```

Closes the descriptor and cancels a `connect` in progress. Waits of other calls on the socket end with `ESP_ERR_INVALID_STATE`. Closing a closed socket does nothing.

**Returns:** empty.
**Waits:** no.


## udp_socket

A UDP socket, bound when it is created. It sends datagrams to any host and receives them from any sender, broadcast included.

Option: `CONFIG_DGX_TCL_EXTRA_UDP_SOCKET`.

### Constructor

```
udp_socket create name ?-family ipv4|ipv6? ?-address address? ?-port port? ?-broadcast?
udp_socket new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-family` | one of `ipv4`, `ipv6` | `ipv4` | Address family. |
| `-address` | text | empty | Numeric local address to bind; empty: any address. |
| `-port` | integer | 0 | Local port, 0 to 65535; 0: a free port chosen by the stack. |
| `-broadcast` | flag | off | Allow sending to broadcast addresses. Only with `ipv4`. |

Errors:
- `ESP_ERR_INVALID_ARG` for a port out of range, `-broadcast` with `ipv6`, an address that is not numeric or not of the family, or `ipv6` when lwIP is built without IPv6.
- POSIX errors of `socket`, `setsockopt` and `bind` (`-errorcode {POSIX message errno}`).
- `ESP_ERR_NO_MEM`; errors of `esp_netif_init` passed through.

### local

```
obj local
```

**Returns:** a dict with keys `address` (text) and `port` (integer) of the bound socket.
**Waits:** no.
**Errors:** POSIX errors of `getsockname`.

### send

```
obj send host port data ?-timeout ms?
```

Resolves `host` (a name or an address of the family) and sends `data` (bytes, 0 to 65507) as one datagram to the first address that takes it. `port` is 1 to 65535. `-timeout` (1000) limits how long a full send buffer is retried: -1 without a limit, 0 a single attempt.

**Returns:** integer: the size of the datagram.
**Waits:** yes, in a network task, for resolution and sending. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for an empty host, a NUL byte, a port or size out of range, or `-timeout` below -1; `ESP_ERR_INVALID_STATE` while another `send` of the object runs, or when the object is destroyed; `ESP_ERR_NOT_FOUND` when the name does not resolve; `ESP_ERR_TIMEOUT`; `ESP_ERR_INVALID_SIZE` when only part of the datagram was sent; `ESP_FAIL` when every address failed; `ESP_ERR_NO_MEM`.

### receive

```
obj receive ?-max_size bytes? ?-timeout ms?
```

Receives one datagram of up to `-max_size` (2048) bytes, 1 to 65507.

**Returns:** a dict with keys `address` (text), `port` (integer) of the sender and `data` (bytes; empty for an empty datagram). Empty when no datagram comes before the timeout.
**Waits:** `-timeout` (0): 0 checks once, -1 waits without a limit, a positive value waits up to that many milliseconds. A non-zero timeout is not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for `-max_size` out of range or `-timeout` below -1; `ESP_ERR_INVALID_SIZE` for a datagram larger than `-max_size` (the datagram is discarded); `ESP_ERR_INVALID_STATE` when the object is destroyed during the wait; `ESP_ERR_NO_MEM`; POSIX errors of `recvmsg`.


## websocket_client

A WebSocket client for `ws://` and `wss://` servers. A task of the object receives frames, reassembles fragmented messages, answers PING and CLOSE, and puts events in a queue that the script reads with `wait`. After the connection closes, `connect` can be called again.

Option: `CONFIG_DGX_TCL_EXTRA_WEBSOCKET_CLIENT`.

### Constructor

```
websocket_client create name -uri uri ?-ca pem? ?-max_message bytes? ?-queue count? ?-timeout ms?
websocket_client new -uri uri ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-uri` | text | required | `ws://host[:port]/path?query` or `wss://...`, up to 4096 bytes, without spaces or control characters, user info or fragment. The default port is 80 for `ws://` and 443 for `wss://`; port 0 is refused. The path and query are sent in the request line; `/` when absent. |
| `-ca` | text | empty | CA certificate in PEM for `wss://`. Empty: the ESP certificate bundle, when `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE` is on. |
| `-max_message` | integer | 4096 | Largest message in bytes, received or sent, above 0. |
| `-queue` | integer | 8 | Length of the event queue, above 0. |
| `-timeout` | integer | 10000 | Milliseconds, above 0, for each of: the TCP or TLS connection, the opening handshake, the rest of a frame once it has started arriving, and each sent frame. |

The opening handshake sends no subprotocol or extension and refuses a response that names one.

Errors:
- `ESP_ERR_INVALID_ARG` for an invalid URI, a value out of range, a NUL byte in `-ca`, or `wss://` without `-ca` in a build without the certificate bundle.
- `ESP_ERR_NO_MEM` (the receiving task included).
- Errors of `esp_netif_init` passed through.

### connect

```
obj connect
```

Connects and performs the opening handshake. An `open` event is queued on success.

**Returns:** empty.
**Waits:** yes, in a network task, up to `-timeout` for the connection and again up to `-timeout` for the handshake. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_STATE` when already connected, while another operation of the object runs, or when the object is destroyed; `ESP_FAIL` when the TCP or TLS connection fails; `ESP_ERR_TIMEOUT`; `ESP_ERR_INVALID_RESPONSE` for a handshake response that is not a valid 101 upgrade; `ESP_ERR_NO_MEM`.

### disconnect

```
obj disconnect
```

Sends a CLOSE frame without a status code and closes the connection at once, without waiting for the server's CLOSE. A `close` event is queued if the client was connected. Does nothing when not connected.

**Returns:** empty.
**Waits:** yes, in a network task, for the CLOSE frame to be sent. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_STATE` while another operation of the object runs.

### connected

```
obj connected
```

**Returns:** boolean: true between `open` and `close`.
**Waits:** no.

### send

```
obj send data ?-type text|binary?
```

Sends `data` as one unfragmented, masked message. `-type` (`text`) takes `data` as text, which must be valid UTF-8; `binary` takes bytes. The size must not exceed `-max_message`. A failed send closes the connection.

**Returns:** empty.
**Waits:** yes, in a network task, up to `-timeout`. Not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_SIZE` over `-max_message`; `ESP_ERR_INVALID_ARG` for text that is not valid UTF-8; `ESP_ERR_INVALID_STATE` when not connected, while another operation of the object runs, or when the object is destroyed; `ESP_ERR_TIMEOUT`; `ESP_FAIL` for a write error; `ESP_ERR_NO_MEM`.

### wait

```
obj wait ?-timeout ms?
```

Takes the next event from the queue.

**Returns:** a dict, or empty when no event comes before the timeout. Key `event` is one of:
- `open`: the connection is up.
- `message`: a complete message, with `type` (`text` or `binary`) and `data` (text for `text`, bytes for `binary`).
- `error`: the receiving task failed, with `code` (integer `esp_err_t`): `ESP_ERR_INVALID_RESPONSE` (264) for a protocol violation or invalid UTF-8 in text, `ESP_ERR_INVALID_SIZE` (260) for a message over `-max_message`, `ESP_ERR_TIMEOUT` (263) for a frame cut short, `ESP_ERR_NO_MEM` (257), `ESP_FAIL` (-1) for a read or socket error. For the first two the client sends CLOSE with status 1002 or 1009. A `close` event follows.
- `close`: the connection closed: by the server's CLOSE, by `disconnect`, after an error, or after a failed `send`.

**Waits:** `-timeout` (0): 0 checks and returns at once, -1 waits without a limit, a positive value waits up to that many milliseconds. A non-zero timeout is not allowed in a light context.
**Errors:** `ESP_ERR_INVALID_ARG` for `-timeout` below -1; `ESP_ERR_INVALID_STATE` when the object is destroyed during the wait; `ESP_ERR_NO_MEM`.

### lost

```
obj lost
```

**Returns:** integer: the number of events lost because the queue was full or memory ran out, since the object was created.
**Waits:** no.

## modbus_rtu_client

A Modbus RTU client (master) on an RS-485 half-duplex UART. The object owns the UART port and switches the direction of an external transceiver by the RTS pin.

Option: `CONFIG_DGX_TCL_EXTRA_MODBUS_RTU`. No chip requirements.

### Constructor

```
modbus_rtu_client create name ?-option value? ...
modbus_rtu_client new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-port` | integer | required | UART port, 0 to the last port of the chip. The port must not have a driver installed. |
| `-tx` | integer | required | Transmit pin, a GPIO that can be an output. |
| `-rx` | integer | required | Receive pin, a valid GPIO. |
| `-rts` | integer | required | Direction pin of the transceiver, a GPIO that can be an output. |
| `-baud` | integer | 19200 | Baud rate, greater than 0. |
| `-bits` | integer | 8 | Data bits, 5 to 8. |
| `-parity` | one of `none`, `even`, `odd` | `even` | Parity. |
| `-stop` | one of `one`, `two` | `one` | Stop bits. |
| `-invert_rts` | flag | off | Inverts the RTS signal, for a transceiver that transmits on a low level. |
| `-turnaround` | integer | 100 | Milliseconds of silence kept on the line after a broadcast and after a request that timed out, 0 or more. |

`-tx`, `-rx` and `-rts` must be three different pins. The UART driver gets a 512-byte receive buffer and a 512-byte transmit buffer.

Timing derived from the options:

- A character is `1 + bits + parity bit + stop bits` long.
- The gap between frames is 3.5 characters at 19200 baud and below, and a fixed 1750 µs above 19200 baud. A request is sent no earlier than one gap after the previous answer.
- The silence that ends an answer is 12 characters plus 2 ms, and never shorter than the gap.

Errors:

- `ESP_ERR_INVALID_ARG` when `-turnaround` is negative, the port or a pin is out of range or not usable, two pins are the same, `-baud` is 0 or less, or `-bits` is outside 5 to 8.
- `ESP_ERR_INVALID_STATE` when the port already has a UART driver (another object or the program holds it).
- `ESP_ERR_NO_MEM`.
- Errors of the ESP-IDF UART driver, passed through.

### Common rules of requests

The methods `read_coils`, `read_discrete_inputs`, `read_holding_registers`, `read_input_registers`, `write_coil`, `write_register`, `write_coils`, `write_registers` and `request` send one request and wait for its answer.

- `unit` is the server address, 1 to 247, or 0 for a broadcast. A broadcast is accepted only by the write methods and `request`; a read method with unit 0 fails with `ESP_ERR_INVALID_ARG`.
- `address` is 0 to 65535, and `address + count` must not exceed 65536.
- `-timeout` is in milliseconds. The default is 1000, -1 waits without a limit, 0 and values below -1 fail with `ESP_ERR_INVALID_ARG`.
- One request at a time per object. A request started while another is in progress fails with `ESP_ERR_INVALID_STATE`.
- The command must run in a script that can wait. Called from a light context or a call from C, it raises a Tcl error with the message `Modbus requests require a script that can wait` (no `-errorcode` of `ESP_ERR`).

**Waits:** the script pauses until the answer arrives; other scripts and the program keep running. The line is polled from the waiting script itself, with no extra task. Before sending, the request waits for the line to be free (the gap after the previous frame, or the turnaround after a broadcast or a timeout); this wait is not counted in the timeout. The timeout runs from the moment the frame is handed to the UART driver. Pending input is flushed before each frame is sent, so a late answer to an earlier request is dropped.

**End of the answer:** for function codes 1 to 6, 15 and 16, and for exception answers, the length of the answer follows from its first bytes. The answer is accepted after the silence that ends it (see the constructor). If the whole answer was read before the timeout, the request completes after that silence even when the timeout passes during it. Bytes before the first byte equal to the unit address are discarded as line noise.

**Broadcast (unit 0):** no server answers. The command returns as soon as the frame has left the UART, with an empty result. The next request waits `-turnaround` ms after it.

**After a timeout:** the line stays silent for `-turnaround` ms (or one gap, if the frame was not yet sent), and input received in that time is flushed before the next request. An answer that comes later than that, with the same unit, function and length, is taken as the answer to the next request; set `-turnaround` to at least the longest answer delay of the slowest server.

**Errors common to all requests:**

- Device exception: a Tcl error with the message `Modbus exception N` and `-errorcode {MODBUS name N}`, where N is the exception code. Names: 1 `ILLEGAL_FUNCTION`, 2 `ILLEGAL_DATA_ADDRESS`, 3 `ILLEGAL_DATA_VALUE`, 4 `SERVER_DEVICE_FAILURE`, 5 `ACKNOWLEDGE`, 6 `SERVER_DEVICE_BUSY`, 8 `MEMORY_PARITY_ERROR`, 10 `GATEWAY_PATH_UNAVAILABLE`, 11 `GATEWAY_TARGET_DEVICE_FAILED_TO_RESPOND`; any other code, `EXCEPTION`. Example: `MODBUS ILLEGAL_DATA_ADDRESS 2`.
- `ESP_ERR_INVALID_ARG`: an argument out of range (see each method), a bad unit or timeout.
- `ESP_ERR_INVALID_STATE`: another request is in progress, or the object was destroyed while the request waited.
- `ESP_ERR_NO_MEM`.
- `ESP_ERR_TIMEOUT`: no complete answer within the timeout.
- `ESP_ERR_INVALID_CRC`: the CRC of the answer frame is wrong.
- `ESP_ERR_INVALID_RESPONSE`: the answer is for another function, an exception answer has a wrong length, the byte count or the echo does not match the request, or the byte count of a read answer makes the frame longer than 256 bytes.
- `ESP_ERR_INVALID_SIZE`: more bytes follow a complete answer without the ending silence, or an answer of unknown length (`request` with another function code) exceeds 256 bytes.
- `ESP_FAIL` and UART driver errors, passed through.

A cancelled script stops the request; the line then keeps the turnaround silence as after a timeout.

### read_coils

```
obj read_coils unit address count ?-timeout ms?
```

Reads coils, function 1. `count` is 1 to 2000.

**Returns:** a list of `count` integers, each 0 or 1, the first for `address`.

**Waits:** see the common rules. **Errors:** see the common rules.

### read_discrete_inputs

```
obj read_discrete_inputs unit address count ?-timeout ms?
```

Reads discrete inputs, function 2. `count` is 1 to 2000.

**Returns:** a list of `count` integers, each 0 or 1.

**Waits:** see the common rules. **Errors:** see the common rules.

### read_holding_registers

```
obj read_holding_registers unit address count ?-timeout ms?
```

Reads holding registers, function 3. `count` is 1 to 125.

**Returns:** a list of `count` integers, each 0 to 65535 (unsigned).

**Waits:** see the common rules. **Errors:** see the common rules.

### read_input_registers

```
obj read_input_registers unit address count ?-timeout ms?
```

Reads input registers, function 4. `count` is 1 to 125.

**Returns:** a list of `count` integers, each 0 to 65535.

**Waits:** see the common rules. **Errors:** see the common rules.

### write_coil

```
obj write_coil unit address value ?-timeout ms?
```

Writes one coil, function 5. `value` is a boolean; true is sent as `0xFF00`, false as `0x0000`.

**Returns:** an empty result. The answer must echo the request, otherwise `ESP_ERR_INVALID_RESPONSE`.

**Waits:** see the common rules. **Errors:** see the common rules.

### write_register

```
obj write_register unit address value ?-timeout ms?
```

Writes one holding register, function 6. `value` is -32768 to 65535; the low 16 bits are sent, so -1 and 65535 write the same register value.

**Returns:** an empty result. The answer must echo the request.

**Waits:** see the common rules. **Errors:** `ESP_ERR_INVALID_ARG` for `value` out of range; otherwise see the common rules.

### write_coils

```
obj write_coils unit address values ?-timeout ms?
```

Writes consecutive coils, function 15. `values` is a list of 1 to 1968 booleans, the first for `address`.

**Returns:** an empty result. The answer must repeat the address and the quantity.

**Waits:** see the common rules. **Errors:** `ESP_ERR_INVALID_ARG` for an empty or too long list; a Tcl error for an element that is not a boolean; otherwise see the common rules.

### write_registers

```
obj write_registers unit address values ?-timeout ms?
```

Writes consecutive holding registers, function 16. `values` is a list of 1 to 123 integers, each -32768 to 65535; the low 16 bits are sent.

**Returns:** an empty result. The answer must repeat the address and the quantity.

**Waits:** see the common rules. **Errors:** `ESP_ERR_INVALID_ARG` for an empty or too long list or a value out of range; a Tcl error for an element that is not an integer; otherwise see the common rules.

### request

```
obj request unit function data ?-timeout ms?
```

Sends any function. `function` is 1 to 127; `data` is the bytes of the request after the function code, up to 252 bytes. With unit 0 it is a broadcast.

**Returns:** bytes, the answer after the function code. The content is not checked against the request; only the function code of the answer is. A broadcast returns an empty result.

**End of the answer:** for function codes 1 to 6, 15 and 16 the length is known as for the methods above. For any other function the answer ends with the ending silence (12 characters plus 2 ms, not shorter than the gap) and must be at least 4 bytes long with its address and CRC.

**Waits:** see the common rules. **Errors:** `ESP_ERR_INVALID_ARG` for `function` out of range or `data` longer than 252 bytes; `ESP_ERR_INVALID_SIZE` when an answer of unknown length exceeds 256 bytes; otherwise see the common rules.

### busy

```
obj busy
```

**Returns:** boolean, true while a request of this object is in progress. Does not wait.

## modbus_tcp_client

A Modbus TCP client (master). It keeps one TCP connection and sends the same requests as `modbus_rtu_client`.

Option: `CONFIG_DGX_TCL_EXTRA_MODBUS_TCP`. No chip requirements; the network must be up before `connect`.

### Constructor

```
modbus_tcp_client create name ?-option value? ...
modbus_tcp_client new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-family` | one of `ipv4`, `ipv6` | `ipv4` | Address family used by `connect`. |

The constructor does not connect.

Errors:

- `ESP_ERR_NOT_SUPPORTED` for `-family ipv6` when lwIP is built without IPv6.
- `ESP_ERR_NO_MEM`.
- Errors of `esp_netif_init()`, passed through.

### connect

```
obj connect host ?-port port? ?-timeout ms?
```

Resolves `host` (a name or an address of the chosen family) and connects to it, trying each resolved address in turn. `-port` is 1 to 65535, default 502. The connection uses `TCP_NODELAY`.

**Returns:** an empty result.

**Waits:** the script pauses while a network worker task connects. `-timeout` is in milliseconds, default 5000, and must be greater than 0 (0 and -1 are rejected). It limits the connection attempts; name resolution is not bounded by it. The command must run in a script that can wait; from a light context or a call from C it raises the Tcl error `Modbus TCP connection requires a script that can wait`.

**Errors:**

- `ESP_ERR_INVALID_ARG` when `host` is empty or contains a NUL byte, `-port` is out of range, or `-timeout` is 0 or less.
- `ESP_ERR_INVALID_STATE` when the object is already connected, a connect is in progress, or a request is in progress; also when `close` or the destruction of the object cancels the connect.
- `ESP_ERR_NOT_FOUND` when the name cannot be resolved.
- `ESP_ERR_TIMEOUT` when no address accepted the connection within the timeout.
- `ESP_ERR_NO_MEM`; `ESP_FAIL` when every address refused or failed.

### close

```
obj close
```

Closes the connection, or cancels a connect in progress. Closing an object that is not connected does nothing.

**Returns:** an empty result. Does not wait.

**Errors:** `ESP_ERR_INVALID_STATE` while a request is in progress.

### connected

```
obj connected
```

**Returns:** boolean, true while the connection is open. It turns false after `close` and after the client closed the connection because of an error (see below). Does not wait.

### Requests

```
obj read_coils unit address count ?-timeout ms?
obj read_discrete_inputs unit address count ?-timeout ms?
obj read_holding_registers unit address count ?-timeout ms?
obj read_input_registers unit address count ?-timeout ms?
obj write_coil unit address value ?-timeout ms?
obj write_register unit address value ?-timeout ms?
obj write_coils unit address values ?-timeout ms?
obj write_registers unit address values ?-timeout ms?
obj request unit function data ?-timeout ms?
```

The arguments, results, Modbus exceptions and the default timeout are those of `modbus_rtu_client`. The differences:

- The object must be connected; otherwise every request fails with `ESP_ERR_INVALID_STATE` before its arguments are checked.
- `unit` is 0 to 255. There is no broadcast: unit 0 is an ordinary address, read methods accept it, and every request waits for an answer.
- There is no turnaround and no silence timing. The timeout runs from the start of sending.
- Each request gets the next 16-bit transaction number. Answers with other transaction numbers, such as a late answer to a request that timed out, are read and dropped. The stream is kept across requests.
- No CRC: `ESP_ERR_INVALID_CRC` does not occur.

Connection loss and stream errors. In each case below the connection is closed and `connected` returns false; call `connect` again to continue.

- The server closed the connection: `ESP_ERR_INVALID_STATE`.
- A send or receive error, such as a reset: `ESP_FAIL`.
- The MBAP header has a protocol identifier other than 0 or a length outside 2 to 254, or the answer with our transaction number has another unit id: `ESP_ERR_INVALID_RESPONSE`.
- The timeout expired, or the script was cancelled, after part of the request was sent: the request fails with `ESP_ERR_TIMEOUT` (or ends, for a cancel), and the connection is closed because the stream is no longer in step.

**Waits:** the socket is polled from the waiting script, with no extra task, one read per resume.

### busy

```
obj busy
```

**Returns:** boolean, true while a request of this object is in progress. A `connect` in progress does not count. Does not wait.

## ble_server

A BLE GATT server on the NimBLE stack. It owns the stack: it initializes NimBLE on `start` and deinitializes it on `stop`. The stack is one per chip: a `ble_server` and a `ble_client` cannot exist at the same time, nor two of either.

Option: `CONFIG_DGX_TCL_EXTRA_BLE_GATT`. Requires a chip with BLE (`SOC_BLE_SUPPORTED`) and NimBLE enabled (`CONFIG_BT_ENABLED`, `CONFIG_BT_NIMBLE_ENABLED`).

On the `linux` target there is no radio: the server starts and `advertising` is true, but nobody sees it or connects. NimBLE is not needed there.

### Constructor

```
ble_server create name ?-option value? ...
ble_server new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-device_name` | text | `DGX` | Name in the GAP service and in the advertising data, 1 to 26 bytes, no NUL byte. |

One owner of the stack: the constructor fails while another server or a `ble_client` exists. The earlier server is released when it, and all of its services and characteristics, are destroyed, and the stop that its destruction starts in the background has finished.

Errors:

- `ESP_ERR_INVALID_ARG` for a name that is empty, longer than 26 bytes, or contains a NUL byte.
- `ESP_ERR_INVALID_STATE` when another server or a `ble_client` exists, or when an earlier stop could not deinitialize NimBLE.
- `ESP_ERR_NO_MEM`.

Destroying a started server stops it in a network worker task; `destroy` does not wait for it.

### start

```
obj start ?-timeout ms?
```

Starts the server. In a network worker task it builds the GATT table from the services and characteristics that exist now, initializes NVS (`nvs_flash_init()`) and NimBLE, registers the GAP and GATT services, sets the device name, registers the table and starts the NimBLE host task. Services and characteristics are registered only here: they must be created before `start`, and new ones can be added only after `stop`. Each service is a primary service.

Advertising is general discoverable and connectable, carries the complete device name, and has no time limit. It starts again after a client disconnects and after a failed connection.

**Returns:** an empty result.

**Waits:** until advertising has begun or a client has connected. `-timeout` is in milliseconds, default 5000, and must be greater than 0. If the timeout passes, or the host reports an error during its start, the server is stopped again before the error is returned. The command must run in a script that can wait; from a light context or a call from C it raises the Tcl error `BLE operation requires a script that can wait`.

**Errors:**

- `ESP_ERR_INVALID_ARG` when `-timeout` is 0 or less.
- `ESP_ERR_INVALID_STATE` when the server is already started, another `start` or `stop` is in progress, the object is being destroyed, or an earlier `stop` could not deinitialize NimBLE (the server cannot start again until the chip restarts).
- `ESP_ERR_TIMEOUT` when advertising did not begin within the timeout.
- `ESP_FAIL` when registering the services or the name failed, or the host reported an error while starting advertising.
- `ESP_ERR_NO_MEM`, and errors of `nvs_flash_init()` and `nimble_port_init()`, passed through.

`start` needs spare internal memory. When it is short, the initialization of the Bluetooth controller and NimBLE in some ESP-IDF versions can stop the chip instead of returning an error.

### stop

```
obj stop
```

Stops advertising and the NimBLE host, and deinitializes NimBLE. Afterwards the destroyed services and characteristics are freed, and new ones can be created.

**Returns:** an empty result.

**Waits:** the script pauses while a network worker task stops the stack. There is no timeout option. If a start is still synchronizing with the controller, the stop first waits up to 3 s for it; it retries the host stop for up to 2 s, then waits for the host task to end.

**Errors:**

- `ESP_ERR_INVALID_STATE` when the server is not started, or another `start` or `stop` is in progress.
- `ESP_FAIL` when the host did not stop, or an earlier deinitialization failed.
- Errors of `nimble_port_deinit()`, passed through. After such an error the server cannot start again, and no services or characteristics can be created for it, until the chip restarts.

### connected

```
obj connected
```

**Returns:** boolean, true while a client is connected. Does not wait.

### advertising

```
obj advertising
```

**Returns:** boolean, true while the server advertises. Does not wait.

## ble_service

A primary GATT service of a `ble_server`.

Option: `CONFIG_DGX_TCL_EXTRA_BLE_GATT`, with the requirements of `ble_server`.

### Constructor

```
ble_service create name ?-option value? ...
ble_service new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-server` | object of class `ble_server` | required | The server the service belongs to. |
| `-uuid` | text | required | UUID of the service: 4 or 6 characters for a 16-bit UUID (`180D` or `0x180D`), up to 10 for a 32-bit UUID, or the 36-character form for a 128-bit UUID (`12345678-1234-5678-1234-56789abcdef0`). It must differ from the UUIDs of the other services of the server. |

The service is registered at the next `start` of the server. A service destroyed while the server runs stays in its GATT table until `stop`, but its characteristics no longer answer.

Errors:

- `ESP_ERR_INVALID_ARG` when `-server` is not given, the UUID cannot be parsed, or another service of the server has the same UUID.
- `ESP_ERR_INVALID_STATE` when the server is started, a `start` or `stop` is in progress, the server is being destroyed, or a deinitialization of NimBLE failed earlier.
- `ESP_ERR_NO_MEM`.

The class has no methods besides those of every object.

## ble_characteristic

A characteristic of a `ble_service`. It holds a value of up to `-max_size` bytes, which clients read and write and the script reads and replaces.

Option: `CONFIG_DGX_TCL_EXTRA_BLE_GATT`, with the requirements of `ble_server`.

### Constructor

```
ble_characteristic create name ?-option value? ...
ble_characteristic new ?-option value? ...
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-service` | object of class `ble_service` | required | The service the characteristic belongs to. |
| `-uuid` | text | required | UUID of the characteristic, in the forms of `ble_service`. It must differ from the UUIDs of the other characteristics of the service. |
| `-read` | boolean | 1 | Clients can read the value. |
| `-write` | boolean | 1 | Clients can write the value, with and without response. |
| `-notify` | flag | off | Clients can subscribe to notifications. Requires `-read`. |
| `-events` | flag | off | Calls `on_write` after each client write. Requires `-write`. |
| `-max_size` | integer | 512 | Capacity of the value in bytes, 1 to 512. |
| `-value` | bytes | empty | Initial value, at most `-max_size` bytes. |

At least one of `-read` and `-write` must be true. Reads and writes use plain GATT permissions, without encryption or authentication. The characteristic is registered at the next `start` of the server.

Errors:

- `ESP_ERR_INVALID_ARG` when `-service` is not given; both `-read` and `-write` are false; `-notify` is given without `-read`, or `-events` without `-write`; `-max_size` is outside 1 to 512; `-value` is longer than `-max_size`; the UUID cannot be parsed; or another characteristic of the service has the same UUID.
- `ESP_ERR_INVALID_STATE` when the service has been destroyed, the server is started, a `start` or `stop` is in progress, the server is being destroyed, or a deinitialization of NimBLE failed earlier.
- A Tcl error `BLE write events need a Tcl message ring` when `-events` is given and the interpreter has no message ring.
- `ESP_ERR_NO_MEM`.

Client access: a read returns the current value. A write longer than `-max_size` is refused with the ATT error "invalid attribute value length"; otherwise it replaces the value. Access to a characteristic that was destroyed while the server runs, or whose service was destroyed, is refused with an ATT error.

### get

```
obj get
```

**Returns:** bytes, the current value. Does not wait.

**Errors:** `ESP_ERR_INVALID_STATE` when the service has been destroyed or the server is being destroyed.

### set

```
obj set value
```

Replaces the value with `value`. Subscribed clients are not notified; call `notify` for that.

**Returns:** an empty result. Does not wait.

**Errors:** `ESP_ERR_INVALID_SIZE` when `value` is longer than `-max_size`; `ESP_ERR_INVALID_STATE` when the service has been destroyed or the server is being destroyed.

### notify

```
obj notify
```

Sends the current value to the clients subscribed to notifications.

**Returns:** an empty result. Does not wait.

**Errors:** `ESP_ERR_INVALID_STATE` when the characteristic was created without `-notify`, the server is not started or a `start` or `stop` is in progress, the characteristic was not registered by the current start, or the characteristic or its service has been destroyed.

### on_write (callback)

```
on_write count
```

Called on the object after a client wrote the value, when the characteristic was created with `-events`. `count` is the number of bytes written, which is now the size of the value; read the value with `my get`. Define the method in a subclass. The call is posted through the interpreter's message ring (required by `-events`) and runs in the interpreter's task, after the write has been accepted.

## ble_client

A BLE GATT client on the NimBLE stack: it scans for advertising devices, connects to one, discovers its services and characteristics, reads and writes them and receives notifications and indications as events. One connection at a time.

Option: `CONFIG_DGX_TCL_EXTRA_BLE_CLIENT`. Requires a chip with BLE (`SOC_BLE_SUPPORTED`) and NimBLE with the central and observer roles (`CONFIG_BT_ENABLED`, `CONFIG_BT_NIMBLE_ENABLED`, `CONFIG_BT_NIMBLE_ROLE_CENTRAL`, `CONFIG_BT_NIMBLE_ROLE_OBSERVER`). The client owns the stack, as a `ble_server` does: the two cannot exist at the same time.

Every method that talks to the radio runs in a network worker task, pauses only its script and takes one operation at a time: a second one while the first runs fails with `ESP_ERR_INVALID_STATE`. Each fails with the plain error `BLE operation requires a script that can wait` in a light context.

A characteristic is named by two UUIDs as text: its service's and its own. A 16-bit UUID is written `0xfff0` or `fff0`, a 128-bit one `6e400001-b5a3-f393-e0a9-e50e24dcca9e`. A UUID in the results is written the same way, the 16-bit ones with `0x`.

On the `linux` target there is no radio: `scan` lasts its time and finds nobody, and `connect` ends with `ESP_ERR_TIMEOUT`. NimBLE is not needed there.

### Constructor

```
ble_client create name ?-queue n? ?-max_value bytes? ?-notify?
ble_client new ?-queue n? ?-max_value bytes? ?-notify?
```

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-queue` | integer | 16 | Events the queue holds, 1 to 256. |
| `-max_value` | integer | 512 | The largest value `read` returns and a notification carries, 1 to 512 bytes. |
| `-notify` | flag | off | Call `on_event` in a subclass for each event queued. Needs a message ring. |

The constructor claims the stack but does not start it: the first `scan` or `connect` initializes NVS and NimBLE and starts the host, and `destroy` stops it.

Errors:

- `ESP_ERR_INVALID_ARG` for `-queue` or `-max_value` out of range.
- `ESP_ERR_INVALID_STATE` when a `ble_server` or another `ble_client` exists, or an earlier stop could not deinitialize NimBLE.
- `ESP_ERR_NO_MEM`.
- With `-notify` and no message ring: the plain error `BLE client notifications need a message ring`.

Destroying the object ends the connection, stops the host in a network worker task and frees the queued events; `destroy` does not wait for it.

### scan

```
obj scan ?-duration ms? ?-name text? ?-service uuid? ?-limit n? ?-active bool?
```

Listens to advertising and returns the devices heard.

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-duration` | integer | 3000 | How long to listen, 100 to 60000 ms. |
| `-name` | text | empty | Keep only devices with exactly this name, up to 31 bytes. |
| `-service` | text | empty | Keep only devices that advertise this service UUID. |
| `-limit` | integer | 32 | Stop once this many devices match, 1 to 64. |
| `-active` | boolean | 1 | Ask devices for their scan response, where many put the name. |

**Returns:** a flat list of five items per matching device, in the order first heard: the address as `aa:bb:cc:dd:ee:ff`, its type `public` or `random`, the last RSSI in dBm, the name (empty when none was heard) and the list of service UUIDs from the advertising data (at most 4). Up to 64 devices are kept during a scan.

**Waits:** for `-duration` ms, or less when `-limit` devices match.

**Errors:** `ESP_ERR_INVALID_ARG` for an option out of range, a name with a NUL byte or a UUID that cannot be read; `ESP_ERR_INVALID_STATE` while connected or while another operation runs; `ESP_ERR_TIMEOUT` when the host does not start within 5 s; `ESP_ERR_NO_MEM`; `ESP_FAIL` and errors of NimBLE initialization.

### connect

```
obj connect address ?-type public|random? ?-timeout ms? ?-mtu n?
```

Connects to the device at `address` (`aa:bb:cc:dd:ee:ff`, as `scan` returns it) of address type `-type` (`public`), exchanges the MTU and discovers all services, characteristics and their client configuration descriptors.

| Option | Type | Default | Meaning |
| --- | --- | --- | --- |
| `-type` | one of `public`, `random` | public | The address type of the device. |
| `-timeout` | integer | 10000 | The limit for the whole of it, in ms; `-1` waits without a limit, `0` is not allowed. |
| `-mtu` | integer | 247 | The MTU to ask for, 23 to 517. A server that refuses the exchange keeps 23. |

**Returns:** an empty result once connected and discovered.

**Waits:** up to `-timeout` ms. A connection made but not discovered in time is ended, and so is one that the controller makes after the call has given up; one that cannot be ended stays, `connected` returns true and `disconnect` ends it. An attempt now and then does not connect within its timeout although the device advertises; the next one usually does.

**Errors:** `ESP_ERR_INVALID_ARG` for an address that cannot be read or an option out of range; `ESP_ERR_INVALID_STATE` when already connected or another operation runs; `ESP_ERR_TIMEOUT`; `ESP_ERR_NO_MEM`; `ESP_FAIL` when the connection or the discovery fails.

### disconnect

```
obj disconnect ?-timeout ms?
```

Ends the connection and queues a `disconnected` event. Without a connection it does nothing.

**Waits:** for the end of the connection, up to `-timeout` ms (2000; `-1` without a limit, `0` is not allowed).

**Errors:** `ESP_ERR_INVALID_ARG` for the timeout; `ESP_ERR_INVALID_STATE` while another operation runs; `ESP_ERR_TIMEOUT` when the connection did not end in time.

### connected

```
obj connected
```

**Returns:** a boolean, whether there is a connection.

### mtu

```
obj mtu
```

**Returns:** the MTU of the connection.

**Errors:** `ESP_ERR_INVALID_STATE` without a connection or while an operation runs.

### characteristics

```
obj characteristics
```

**Returns:** a flat list of three items per characteristic found by `connect`, in the server's order: the service UUID, the characteristic UUID and the list of its properties, of `broadcast`, `read`, `write_no_response`, `write`, `notify`, `indicate` and `signed_write`.

**Errors:** `ESP_ERR_INVALID_STATE` without a connection or while an operation runs.

### read

```
obj read service characteristic ?-timeout ms?
```

Reads the value, in several requests when it is longer than one packet.

**Returns:** the value as bytes.

**Waits:** up to `-timeout` ms (5000; `-1` without a limit, `0` is not allowed).

**Errors:** `ESP_ERR_INVALID_ARG` for a UUID that cannot be read or the timeout; `ESP_ERR_INVALID_STATE` without a connection, while another operation runs, or when the connection ends; `ESP_ERR_NOT_FOUND` when the server has no such characteristic; `ESP_ERR_NOT_SUPPORTED` when it cannot be read; `ESP_ERR_INVALID_SIZE` when the value is longer than `-max_value`; `ESP_ERR_TIMEOUT`; `ESP_FAIL` when the server refuses.

### write

```
obj write service characteristic data ?-response bool? ?-timeout ms?
```

Writes `data`, up to 512 bytes. With `-response true` (the default) it waits for the server's response, and a value longer than the MTU minus 3 is written in parts. With `-response false` it sends a write command, which must fit in one packet, and returns at once. A write given up by its timeout is not taken back: the server may still receive it after the next call has begun.

**Waits:** with a response, up to `-timeout` ms (5000; `-1` without a limit, `0` is not allowed).

**Errors:** `ESP_ERR_INVALID_ARG` for a UUID, the size or the timeout; `ESP_ERR_INVALID_STATE` without a connection, while another operation runs, or when the connection ends; `ESP_ERR_NOT_FOUND`; `ESP_ERR_NOT_SUPPORTED` when the characteristic has no `write` (or, for `-response false`, no `write_no_response`) property; `ESP_ERR_INVALID_SIZE` for a write without response longer than the MTU minus 3; `ESP_ERR_TIMEOUT`; `ESP_FAIL` when the server refuses.

### subscribe

```
obj subscribe service characteristic ?-indicate? ?-timeout ms?
```

Turns on notifications, or with `-indicate` indications, by writing the characteristic's client configuration descriptor. Each one that comes is queued as a `notification` event.

**Waits:** for the server's response, up to `-timeout` ms (5000; `-1` without a limit, `0` is not allowed).

**Errors:** as `write`, and `ESP_ERR_NOT_SUPPORTED` when the characteristic has no client configuration descriptor or lacks the `notify` (or `indicate`) property.

### unsubscribe

```
obj unsubscribe service characteristic ?-timeout ms?
```

Turns notifications and indications of the characteristic off. One already on its way may still be queued.

**Waits** and **Errors:** as `subscribe`.

### wait

```
obj wait ?-timeout ms?
```

**Returns:** the next event as a dictionary, or an empty value when none comes by the deadline:

- `type notification`: `service` and `characteristic` (UUIDs), `data` (bytes) and `indication` (1 for an indication, 0 for a notification).
- `type disconnected`: `reason`, the HCI reason code of NimBLE (for example 531 when the server ended the connection, 520 when it timed out).

**Waits:** up to `-timeout` ms (0: check and return at once; `-1` without a limit).

**Errors:** `ESP_ERR_INVALID_ARG` for a timeout below -1; `ESP_ERR_NO_MEM`. With a non-zero timeout in a light context: the plain error `BLE wait requires a script that can wait`.

### lost

```
obj lost
```

**Returns:** the number of events lost: to a full queue, to a lack of memory, or as a notification longer than `-max_value`.

### on_event (callback)

Called in a subclass, with the event type (`notification` or `disconnected`) as `type`, each time an event is queued, when the object was created with `-notify`. The method fetches the event with `my wait`. A notification lost to a full message ring leaves the event in the queue.
