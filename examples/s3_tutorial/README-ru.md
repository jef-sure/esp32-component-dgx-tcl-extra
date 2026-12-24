# ESP32-S3 на Tcl: 18 небольших примеров

[English version](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/README.md)

Каждый пример - короткий скрипт на Tcl: светодиод, кнопка, сервопривод, звук, Wi-Fi, веб-страница, Bluetooth LE. Скрипт компилируется в байт-код при сборке прошивки и выполняется из flash, а запускает его программа на C. Вот `05_button` целиком, он меняет цвет RGB-светодиода при каждом нажатии BOOT:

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

Пока скрипт ждёт в `gpio wait` или `after`, задача, в которой он работает, свободна для другого. Интерпретатор входит в [DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-ru.md), а команды для периферии и сети даёт [DGX Tcl Extra](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README-ru.md). Для другого чипа или своего проекта начать лучше с его [быстрого старта](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README-ru.md#быстрый-старт).

## Примеры

Они рассчитаны на плату ESP32-S3 N16R8, то есть 16 МБ flash и 8 МБ октальной PSRAM. Настройки чипа в `sdkconfig.defaults` взяты из профиля `esp32s3_devkit` компонента [jef-sure/boards](https://components.espressif.com/components/jef-sure/boards); сам компонент примеру не нужен. У встроенного RGB-светодиода вывод GPIO48; если светодиод на плате отключён перемычкой RGB, её нужно замкнуть. Кнопка BOOT подключена к GPIO0.

| Пример | Что делает |
| --- | --- |
| [`01_hello`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/01_hello.tcl) | Периодически выводит сообщение в последовательный порт. |
| [`02_chip`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/02_chip.tcl) | Выводит информацию о чипе, памяти и MAC-адресе. |
| [`03_rgb`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/03_rgb.tcl) | Меняет цвет встроенного RGB-светодиода. |
| [`04_rainbow`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/04_rainbow.tcl) | Плавно меняет оттенок светодиода. |
| [`05_button`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/05_button.tcl) | Переключает цвет нажатием BOOT. |
| [`06_touch`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/06_touch.tcl) | Определяет касание свободного провода на GPIO4. |
| [`08_psram`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/08_psram.tcl) | Выделяет 4 МиБ в PSRAM, заполняет и суммирует байты, возвращает память. |
| [`09_preferences`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/09_preferences.tcl) | Запоминает цвет и считает включения платы в NVS. |
| [`10_pwm`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/10_pwm.tcl) | Меняет яркость светодиода на GPIO6 через резистор. |
| [`11_potentiometer`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/11_potentiometer.tcl) | Меняет цвет по напряжению на ползунке потенциометра (GPIO5). |
| [`13_servo`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/13_servo.tcl) | Меняет положение сервопривода (GPIO7) по напряжению на GPIO5. Использует класс `servo`, наследующий `pwm`. Границы импульсов задаются в конструкторе. |
| [`14_i2s_sound`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/14_i2s_sound.tcl) | Играет по кругу мелодию, записанную нотами, через усилитель I²S; по нажатию BOOT поверх неё бьёт колокол. MAX98357: BCLK - GPIO1, LRC - GPIO2, DIN - GPIO39, питание 5 В. На Guition JC3248W535 встроенный усилитель: в начале скрипта задать BCLK 42, WS 2, DOUT 41. |
| [`15_pwm_sound`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/15_pwm_sound.tcl) | Играет мелодию из файла WAV ШИМ-сигналом на GPIO17 с паузой 1,5 с. BOOT переключает ступенчатый вывод 8 кГц и линейную интерполяцию до 64 кГц; режим показывает RGB-светодиод (синий и зелёный). Фильтр: 1 кОм от GPIO17, 10 нФ на землю, с конденсатора через 1 мкФ на вход усилителя. |
| [`16_wifi_scan`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/16_wifi_scan.tcl) | Периодически сканирует Wi-Fi и выводит SSID, RSSI, канал и тип защиты. |
| [`17_web_rgb`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/17_web_rgb.tcl) | Управляет цветом встроенного RGB-светодиода из браузера, доступен по IP-адресу и `dgx-rgb.local`. Перед сборкой задать данные Wi-Fi в скрипте. |
| [`18_ntp_clock`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/18_ntp_clock.tcl) | Синхронизирует системные часы через SNTP и выводит местное время в последовательный порт. Перед сборкой задать данные Wi-Fi и часовой пояс. |
| [`19_usb_keyboard`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/19_usb_keyboard.tcl) | Становится USB-клавиатурой на разъёме USB (OTG): по нажатию BOOT печатает строку в окно, где фокус. Прошивка и консоль - через разъём COM. |
| [`20_ble_rgb`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/20_ble_rgb.tcl) | Меняет цвет встроенного RGB-светодиода по Bluetooth LE: плата видна как `DGX-RGB`, характеристика `6e7a1001-5d1c-4b3e-9a51-0c2f6d0a7b01` принимает три байта RGB, например `FF0000`. Значение другой длины отбрасывается. |

Уроки с экраном, 12 (анимация) и 18 (стрелочные часы), - в соседнем примере [s3_tutorial_screen](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/tree/main/examples/s3_tutorial_screen): там дисплей поднимается через `jef-sure/boards`, а Wi-Fi и время даёт `jef-sure/board-setup`.

Набор повторяет уроки [учебника ESP32-S3 N16R8](https://duino.ru/blog/esp32-s3-n16r8-uchebnik/), номер примера - номер урока в нём.

## Сборка

Активировать ESP-IDF и выполнить команду из каталога этого примера. Для примеров RGB автоматически включается настройка `DGX_TCL_EXTRA_LED_STRIP`, для сенсорного входа - `DGX_TCL_EXTRA_TOUCH` (ESP-IDF 5.5 и новее), для сканирования Wi-Fi - `DGX_TCL_EXTRA_WIFI`, для звука - `DGX_TCL_EXTRA_I2S_TX` вместе с `DGX_TCL_EXTRA_SYNTH` или `DGX_TCL_EXTRA_PWM_AUDIO`, для USB-клавиатуры - `DGX_TCL_EXTRA_USB_HID`, для Bluetooth - `DGX_TCL_EXTRA_BLE_GATT` и NimBLE.

```sh
idf.py -B build-rgb -D IDF_TARGET=esp32s3 -D DGX_TUTORIAL_LESSON=03_rgb build
```

Для другого урока выбрать соответствующее имя и отдельный каталог сборки. Если рядом с этим репозиторием лежит копия DGX в каталоге `esp32-component-dgx`, сборка берёт её вместо компонента из реестра. Прошивка через USB-разъём COM платы, монитор порта - 115200 бит/с.

```sh
idf.py -B build-rgb -p PORT flash monitor
```

Звуки урока 14 лежат в папке `main/sounds`: `bell.wav` - запись, а `tune.mml` - текст с нотами, по которым [jef-sure/fm-synthesizer](https://components.espressif.com/components/jef-sure/fm-synthesizer) вычисляет звук прямо во время игры. Сборка вкладывает папку в прошивку, а скрипт называет звуки по именам файлов. Язык нот описан в статье [Музыка нотами](https://github.com/jef-sure/esp32-component-fm-synthesizer/blob/main/docs/music-ru.md).

Мелодии урока 15, `res/sounds/melody.wav`, в программе нет: папка `res` записывается в отдельный раздел flash как [пакет файлов](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-ru.md). Можно заменить файл своей записью (PCM, 8 или 16 бит, 8000 Гц) и записать только этот раздел, не трогая программу (`build-pwm-sound` - каталог сборки этого урока). Порт задаётся переменной `ESPPORT`: ключ `-p` до такой команды `idf.py` не доводит, и при нескольких подключённых платах esptool выбрал бы одну из них сам.

```sh
ESPPORT=PORT idf.py -B build-pwm-sound res-flash monitor
```

Источники скриптов - `main/lessons/`, настройки - `sdkconfig.defaults`. Примеры составлены самостоятельно для DGX Tcl.
