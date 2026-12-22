# Programming an ESP32-S3 in Tcl: 18 small examples

[Русская версия](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/README-ru.md)

Each example is a short Tcl script: an LED, a button, a servo, sound, Wi-Fi, a web page, Bluetooth LE. The script is compiled to bytecode when the firmware is built and runs from flash; a C program starts it. This is the whole of `05_button`, which changes the colour of the RGB LED at each press of BOOT:

```tcl
led_strip create rgb -pin 48
gpio mode 0 pullup
set colors {{20 0 0} {0 20 0} {0 0 20} {20 12 0} {0 0 0}}
set index 0
while {1} {
    lassign [lindex $colors $index] r g b
    rgb set 0 $r $g $b
    rgb show
    # Wait for a press, then give the contacts time to settle.
    gpio wait 0 falling
    after 30
    if {![gpio get 0]} {
        set index [expr {($index + 1) % [llength $colors]}]
        while {![gpio get 0]} {after 10}
    }
}
```

While the script waits in `gpio wait` or `after`, the task that runs it is free for other work. The interpreter is part of [DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-en.md), and the commands for the hardware and the network come from [DGX Tcl Extra](https://github.com/jef-sure/esp32-component-dgx-tcl-extra). For another chip, or for a project of your own, begin with its [quick start](https://github.com/jef-sure/esp32-component-dgx-tcl-extra#quick-start).

## The examples

They are for an ESP32-S3 N16R8, a board with 16 MB of flash and 8 MB of octal PSRAM. The chip settings in `sdkconfig.defaults` come from the `esp32s3_devkit` profile of [jef-sure/boards](https://components.espressif.com/components/jef-sure/boards); the example does not need that component itself. The on-board RGB LED is on GPIO48; if the board's RGB jumper disconnects it, close the jumper. The BOOT button is on GPIO0.

| Example | What it does |
| --- | --- |
| [`01_hello`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/01_hello.tcl) | Prints a message to the serial port now and then. |
| [`02_chip`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/02_chip.tcl) | Prints information about the chip, memory and MAC address. |
| [`03_rgb`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/03_rgb.tcl) | Changes the colour of the on-board RGB LED. |
| [`04_rainbow`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/04_rainbow.tcl) | Shifts the LED's hue smoothly. |
| [`05_button`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/05_button.tcl) | Switches the colour when BOOT is pressed. |
| [`06_touch`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/06_touch.tcl) | Detects a touch on a loose wire on GPIO4. |
| [`08_psram`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/08_psram.tcl) | Allocates 4 MiB in PSRAM, fills and sums the bytes, frees the memory. |
| [`09_preferences`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/09_preferences.tcl) | Remembers the colour and counts the board's power-ups in NVS. |
| [`10_pwm`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/10_pwm.tcl) | Changes the brightness of an LED on GPIO6, through a resistor. |
| [`11_potentiometer`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/11_potentiometer.tcl) | Changes the colour by the voltage on a potentiometer's wiper (GPIO5). |
| [`13_servo`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/13_servo.tcl) | Moves a servo (GPIO7) by the voltage on GPIO5. Uses the `servo` class, derived from `pwm`; the pulse limits are set in the constructor. |
| [`14_i2s_sound`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/14_i2s_sound.tcl) | Plays a melody from flash through an I²S amplifier when BOOT is pressed. MAX98357: BCLK - GPIO1, LRC - GPIO2, DIN - GPIO39, 5 V supply. On a Guition JC3248W535 with its built-in amplifier, set BCLK 42, WS 2, DOUT 41 at the start of the script. |
| [`15_pwm_sound`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/15_pwm_sound.tcl) | Plays the same melody as PWM on GPIO17, with a 1.5 s pause. BOOT switches between stepped 8 kHz output and linear interpolation to 64 kHz; the RGB LED shows the mode (blue and green). Filter: 1 kΩ from GPIO17, 10 nF to ground, and from the capacitor through 1 µF to the amplifier input. |
| [`16_wifi_scan`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/16_wifi_scan.tcl) | Scans Wi-Fi now and then and prints SSID, RSSI, channel and security type. |
| [`17_web_rgb`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/17_web_rgb.tcl) | Sets the colour of the on-board RGB LED from a browser, at the board's IP address and at `dgx-rgb.local`. Set the Wi-Fi network in the script before building. |
| [`18_ntp_clock`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/18_ntp_clock.tcl) | Sets the system clock by SNTP and prints the local time to the serial port. Set the Wi-Fi network and the time zone in the script before building. |
| [`19_usb_keyboard`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/19_usb_keyboard.tcl) | Becomes a USB keyboard on the USB (OTG) connector: when BOOT is pressed, it types a line into the window in focus. Flashing and the console go through the COM connector. |
| [`20_ble_rgb`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/20_ble_rgb.tcl) | Sets the colour of the on-board RGB LED over Bluetooth LE: the board shows up as `DGX-RGB`, and the characteristic `6e7a1001-5d1c-4b3e-9a51-0c2f6d0a7b01` takes three RGB bytes, for example `FF0000`. A value of another length is ignored. |

The lessons with a screen, 12 (animation) and 18 (analog clock), are in the neighbouring example [s3_tutorial_screen](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/tree/main/examples/s3_tutorial_screen): there the display is set up by `jef-sure/boards`, and Wi-Fi and the time come from `jef-sure/board-setup`.

The set follows the lessons of the [ESP32-S3 N16R8 tutorial](https://duino.ru/blog/esp32-s3-n16r8-uchebnik/) (in Russian), and an example's number is the number of its lesson there.

## Building

Activate ESP-IDF and run the command in this example's directory. The build turns on the options a lesson needs: `DGX_TCL_EXTRA_LED_STRIP` for the RGB examples, `DGX_TCL_EXTRA_TOUCH` for the touch pin (ESP-IDF 5.5 or later), `DGX_TCL_EXTRA_WIFI` for the Wi-Fi scan, `DGX_TCL_EXTRA_I2S_TX` or `DGX_TCL_EXTRA_PWM_AUDIO` for sound, `DGX_TCL_EXTRA_USB_HID` for the USB keyboard, and `DGX_TCL_EXTRA_BLE_GATT` with NimBLE for Bluetooth.

```sh
idf.py -B build-rgb -D IDF_TARGET=esp32s3 -D DGX_TUTORIAL_LESSON=03_rgb build
```

For another lesson, give its name and a build directory of its own. If a checkout of DGX lies next to this repository in a directory named `esp32-component-dgx`, the build uses it instead of the component from the registry. Flash through the board's COM USB connector; the serial monitor runs at 115200 baud.

```sh
idf.py -B build-rgb -p PORT flash monitor
```

The melody of lessons 14 and 15 is made at build time by `main/make_melody.py`: four notes with decay, 2.2 s, at 16 kHz and 16 bits for I²S and at 8 kHz and 8 bits for PWM. `main.c` gives them to the interpreter as the PCM resources `&melody16` and `&melody8` in flash.

The scripts are in `main/lessons/`, the settings in `sdkconfig.defaults`. The examples were written for DGX Tcl from scratch.
