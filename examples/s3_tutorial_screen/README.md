# Lessons with a screen on the ESP32-S3

[Русская версия](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial_screen/README-ru.md)

The screen lessons of the [ESP32-S3 N16R8 tutorial](https://duino.ru/blog/esp32-s3-n16r8-uchebnik/) (in Russian), done in Tcl, as a companion to the [s3_tutorial](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/tree/main/examples/s3_tutorial) example. The display is set up by the [jef-sure/boards](https://components.espressif.com/components/jef-sure/boards) component for the board chosen at build time: the C program knows neither the controller nor the pins, and the script draws on `&screen` with the `dgx` commands.

| Example | What it does |
| --- | --- |
| `12_animation` | Shaded balls fly inside the round screen, fall under gravity and bounce off the edge. Each frame is drawn in memory and sent whole; the frame rate is shown at the bottom. |
| `18_clock` | An analog clock with the date. Wi-Fi and the time come from [jef-sure/board-setup](https://components.espressif.com/components/jef-sure/board-setup): on the first start the screen shows a QR code for the ESP BLE Provisioning app, through which a phone gives the board the network; after that the clock is set from a time server and keeps running without the network. The time zone is set at the start of the script. |

## The board

`tutorial_st77916` is this program's board in `components/local-boards`: an ESP32-S3 DevKit (N16R8) from the board catalogue of jef-sure/boards and a round 1.53″ 360×360 module with an ST77916, wired over QSPI.

| Module | GPIO |
| --- | --- |
| SCL | 12 |
| SDA (IO0) | 11 |
| IO1 | 13 |
| IO2 | 14 |
| IO3 | 9 |
| CS | 10 |
| RST | 8 |
| BL | 18 |
| TE | 17 |

Another display means another board: a board with a screen from the jef-sure/boards catalogue, or one of your own described in `components/local-boards`. The scripts stay the same; they take the screen size from `dgx size`.

## Building

The example needs ESP-IDF 5.5 or later. The board is already chosen: `sdkconfig.defaults.tutorial_st77916`, `CMakePresets.json` and the board's glue code were made by `board_select.py` of `jef-sure/boards`. When `jef-sure/boards` is updated, they can be made again; the script appears in `managed_components` after the first build or `idf.py reconfigure`:

```sh
python3 managed_components/jef-sure__boards/tools/board_select.py --again .
```

The lesson is chosen by the `DGX_TUTORIAL_LESSON` variable, and each lesson has a build directory of its own:

```sh
idf.py -B build/clock -D SDKCONFIG=build/clock/sdkconfig -D BOARD=tutorial_st77916 -D DGX_TUTORIAL_LESSON=18_clock build flash monitor
```

An application with Wi-Fi, Bluetooth and drawing does not fit in the 1500 KB of the standard large partition table, so the example has its own, `partitions.csv`, with a 3 MB application partition on 16 MB of flash. The network received from the phone is kept in NVS and survives reflashing.

The scripts are in `main/lessons/`. The examples were written for DGX Tcl from scratch.
