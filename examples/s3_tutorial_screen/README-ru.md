# Уроки с экраном на ESP32-S3

[English version](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial_screen/README.md)

Экранные уроки учебника [ESP32-S3 N16R8](https://duino.ru/blog/esp32-s3-n16r8-uchebnik/) на Tcl, дополнение к примеру [s3_tutorial](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/tree/main/examples/s3_tutorial). Дисплей поднимает компонент [jef-sure/boards](https://components.espressif.com/components/jef-sure/boards) по плате, выбранной при сборке: программа на C не знает ни контроллера, ни выводов, а скрипт рисует на `&screen` командами `dgx`.

| Пример | Что делает |
| --- | --- |
| `12_animation` | Мячи с объёмной заливкой летают внутри круглого экрана, падают под действием тяжести и отскакивают от края. Кадр рисуется в памяти и выводится целиком; внизу - число кадров в секунду. |
| `18_clock` | Стрелочные часы с датой. Wi-Fi и время даёт [jef-sure/board-setup](https://components.espressif.com/components/jef-sure/board-setup): при первом включении на экране QR-код для приложения ESP BLE Provisioning, через него телефон передаёт плате сеть; дальше часы ставятся по серверу времени и идут без сети. Часовой пояс задан в начале скрипта. |

## Плата

`tutorial_st77916` - плата этой программы в `components/local-boards`: ESP32-S3 DevKit (N16R8) из каталога плат jef-sure/boards и круглый модуль 1,53″ 360×360 на ST77916, подключённый проводами по QSPI.

| Модуль | GPIO |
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

Другой дисплей подключается другой платой: платой с экраном из каталога jef-sure/boards или своей, описанной в `components/local-boards`. Скрипты при этом не меняются, они берут размер экрана из `dgx size`.

## Сборка

Примеру нужен ESP-IDF 5.5 или новее. Плата уже выбрана: `sdkconfig.defaults.tutorial_st77916`, `CMakePresets.json` и связующий код платы сделал `board_select.py` из `jef-sure/boards`. Если `jef-sure/boards` обновился, их можно сделать заново; скрипт появляется в `managed_components` после первой сборки или `idf.py reconfigure`:

```sh
python3 managed_components/jef-sure__boards/tools/board_select.py --again .
```

Урок выбирается переменной `DGX_TUTORIAL_LESSON`, у каждого урока свой каталог сборки:

```sh
idf.py -B build/clock -D SDKCONFIG=build/clock/sdkconfig -D BOARD=tutorial_st77916 -D DGX_TUTORIAL_LESSON=18_clock build flash monitor
```

Приложению с Wi-Fi, Bluetooth и рисованием не хватает 1500 КБ стандартной большой таблицы разделов, поэтому у примера своя, `partitions.csv`, с разделом приложения 3 МБ на 16 МБ flash. Сеть, полученная от телефона, хранится в NVS и переживает перепрошивку.

Источники скриптов - `main/lessons/`. Примеры составлены самостоятельно для DGX Tcl.
