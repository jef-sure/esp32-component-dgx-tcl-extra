# Проверочная прошивка

[English version](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/test/firmware/README.md)

В обычной сборке проверяются неверные аргументы конструкторов и возможность повторной попытки создания объекта после ошибки. Проверяются буфер, `json`, `crypto`, сведения о чипе, сторожевой таймер, пока его вызывают, память RTC и запись, чтение, повторное открытие и удаление записей NVS в пространстве имён `dgx_extra_test`.

## Сборка для всех чипов

`build_all.sh` собирает прошивку для чипа из `IDF_TARGET` со всеми наборами команд, которые у чипа есть, отдельными прошивками: периферия, сеть, BLE и, на ESP32, ESP32-S2 и ESP32-S3, камера, каждая с разделом приложения 3 МБ (`partitions_ci.csv`). Предупреждение в файле компонента считается ошибкой. Так же сборку выполняет CI (`.github/workflows/check.yml`) для ESP-IDF 5.4, 5.5 и 6.1. Каталоги сборки называются `build-ci-<чип>-<часть>`.

```sh
IDF_TARGET=esp32c3 ./build_all.sh
IDF_TARGET=esp32h4 ./build_all.sh --preview
```

Проверки ADC (`adc_checks.tcl`) входят в прошивку только на чипах с АЦП.

## Отдельная проверка UART

На ESP32 соедините GPIO17 (TX) с GPIO16 (RX), если эти выводы доступны на модуле. Тест использует UART1 и выполняет проверку пересылки байтов, событий приёма, таймаута, отмены операции при уничтожении объекта, очистки буфера и повторного открытия порта. Передача проверяется при скоростях от 9600 до 921600 бод, разрядности от 5 до 8 бит, с чётностью и одним или двумя стоп-битами.

```sh
idf.py -B build-uart -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.uart -D DGX_EXTRA_UART_LOOPBACK=ON build
```

После запуска успешный тест выводит `ALL UART LOOPBACK TESTS PASSED`.

## Проверки с одной перемычкой

С теми же GPIO17 → GPIO16 можно последовательно выполнить UART, SPI, PWM и servo. Для SPI используется свободный GPIO18 в качестве выхода SCLK. Сборка также выполняет обычные проверки конструкторов, NVS и буферов.

```sh
idf.py -B build-pair -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.pair -D DGX_EXTRA_PAIR_LOOPBACK=ON build
```

Успешное завершение всех четырёх тестов обозначается строкой `ALL GPIO PAIR TESTS PASSED`.

Для I²C на той же плате добавьте GPIO18 ↔ GPIO19. SDA использует пару 16–17, SCL - пару 18–19. Прошивка определяет вторую перемычку открытым стоком и внутренними подтяжками. При её наличии запускает дополнительную проверку I²C, иначе выводит `SKIP I2C`.

Если добавить `sdkconfig.rgb.defaults` к настройкам, тест измерит цифровые кадры WS2812 через ту же перемычку GPIO17 → GPIO16. RMT-приёмник проверит порядок компонентов RGB/GRB, заполнение двух светодиодов, очистку и повторное создание объекта.

С `sdkconfig.pcnt.defaults` и `sdkconfig.rmt_tx.defaults` RMT-передатчик на GPIO17 выдаёт заданное число импульсов, а PCNT на GPIO16 считает их через пределы ±100: с накоплением вверх и вниз сразу после создания, после `clear` и без накопления. С `sdkconfig.modbus_rtu.defaults` клиент Modbus RTU передаёт на GPIO17 и принимает на GPIO19, а сервер на Tcl через UART2 принимает на GPIO16 и отвечает с GPIO18 (нужны обе перемычки, RTS - свободный GPIO21). Сервер посылает кадры с правильным CRC: регистры, ответы длиной 255, 256 и 257 байт, недопустимый счётчик байтов, шум перед адресом, исключение и тишину. Обычная проверка Modbus RTU на молчащей линии в этой сборке не выполняется: перемычка 17 → 16 возвращает клиенту его собственный запрос.

```sh
idf.py -B build-pair -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.pair -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.rgb.defaults;sdkconfig.pcnt.defaults;sdkconfig.rmt_tx.defaults;sdkconfig.modbus_rtu.defaults' -D DGX_EXTRA_PAIR_LOOPBACK=ON build
```

## Сенсорные входы

На чипе с ёмкостными входами добавьте `sdkconfig.touch.defaults` к настройкам и укажите два свободных GPIO, поддерживающих эту периферию, в `DGX_EXTRA_TOUCH_TEST_PIN` и `DGX_EXTRA_TOUCH_TEST_SECOND_PIN`. Самопроверка читает оба канала, проверяет отказ второго объекта на занятом канале, удаление одного канала и повторное создание. Для обычной ESP32 подходят GPIO4 и GPIO27, если они свободны.

## ESP32-S3 N16R8

Сборка для платы с 16 МБ flash, 8 МБ октальной PSRAM и встроенным RGB на GPIO48 использует профиль учебных примеров. Проверяется заполнение до 4 МиБ в PSRAM, освобождение и повторное выделение буфера, ёмкостные входы GPIO4/5 и сетевые наборы. В последовательности RGB нужно визуально убедиться в появлении красного, зелёного и синего цветов и выключении светодиода.

```sh
idf.py -B build-s3 -D IDF_TARGET=esp32s3 -D SDKCONFIG=sdkconfig.s3 -D 'SDKCONFIG_DEFAULTS=../../examples/s3_tutorial/sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.network.defaults;sdkconfig.touch.defaults;sdkconfig.rgb.defaults' -D DGX_EXTRA_TOUCH_TEST_PIN=4 -D DGX_EXTRA_TOUCH_TEST_SECOND_PIN=5 -D DGX_EXTRA_LED_STRIP_TEST_PIN=48 build
```

## Аппаратная самопроверка ESP32

Для проверки UART, SPI, PWM и I²C нужен обычный ESP32 с двумя контроллерами I²C (например, ESP32-WROOM-32). На свободной плате соединить выводы:

| Выход | Вход | Что проверяется |
| --- | --- | --- |
| GPIO27 | GPIO14 | UART1 TX → RX |
| GPIO23 | GPIO19 | SPI2 MOSI → MISO |
| GPIO25 | GPIO26 | LEDC → RMT RX |
| GPIO21 | GPIO32 | I²C0 SDA ↔ I²C1 SDA |
| GPIO22 | GPIO33 | I²C0 SCL ↔ I²C1 SCL |

GPIO18 служит тактовым выходом SPI; подключать к нему ничего не нужно. Для I²C желательны два внешних резистора 4,7 кОм: от GPIO21 и GPIO22 к 3,3 В. При работе короткими проводами оба драйвера также включают внутренние подтяжки.

С ESP-IDF 5.5.4 и локальной копией DGX, лежащей рядом с репозиторием, собрать прошивку из `test/firmware`:

```sh
idf.py -B build-loopback -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.loopback -D DGX_EXTRA_LOOPBACK=ON build
```

Сборка добавляет `sdkconfig.loopback.defaults` с настройкой `CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2=y`. После подключения перемычек выбрать USB-порт свободной платы по серийному номеру и запустить:

```sh
idf.py -B build-loopback -p PORT flash monitor
```

Скрипт автоматически проверяет:

- UART: 259 байтов, включая 0x00 и 0xff, уведомление `on_data`, таймаут чтения, выполнение другого скрипта во время ожидания, уничтожение объекта при активном чтении и повторное открытие порта.
- SPI: дуплексную передачу 259 байтов, чтение и запись, уничтожение объекта шины при существующем устройстве и повторное открытие шины.
- I²C: ACK и NACK на двух адресах, запись, чтение и обмен с повторным стартом. Контроллер I²C1 отвечает известной последовательностью байтов; его ISR передаёт принятые данные для сравнения. Проверяется также время жизни шины и её повторное открытие.
- PWM: частоту 1 кГц и длительность импульсов при заполнении 25 и 75 процентов, уровни при заполнении 0 и 100 процентов. RMT на входе измеряет длительности высокого и низкого уровней с шагом 1 мкс, для установившихся импульсов используется медиана. Проверяется повторное создание объекта на том же канале и таймере.
- Servo: периоды 20 мс и импульсы 1000, 1500 и 2000 мкс при задании 0, 90 и 180 градусов. Используется та же перемычка GPIO25 → GPIO26; сервопривод для измерения управляющего сигнала не нужен.

В журнале будет `PASS` или `FAIL` для каждого набора, измеренные длительности PWM и строка `ALL LOOPBACK TESTS PASSED` при успехе всех проверок.

Для аналогового измерения ADC нужен известный уровень напряжения на входе. Эта проверка выполняется отдельно, в самопроверке проверяется отказ конструктора при неверном GPIO.

## Wi-Fi

Для проверки сканирования, отказа неверных аргументов и повторного открытия станции на чипах с Wi-Fi соберите отдельную прошивку. Увеличенный раздел приложения в `sdkconfig.wifi.defaults` вмещает тесты вместе с сетевым стеком.

```sh
idf.py -B build-wifi -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.wifi -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.wifi.defaults' build
```

Добавьте `sdkconfig.network.defaults` к списку настроек для проверки HTTP, mDNS и формата системных часов. Для проверки реальных HTTP-запросов и разрешения имени используется пример `17_web_rgb`, для получения времени от NTP-сервера - `18_ntp_clock` из `examples/s3_tutorial`.

В сетевой самопроверке тестовый TCP-клиент передаёт POST с двоичным телом локальному HTTP-серверу ESP32, а тестовый UDP-сервер отвечает на запрос SNTP. Проверяется также создание, публикация услуги и повторное открытие mDNS. При двух последовательных запусках обычной проверки NVS сохраняет и читает контрольные значения в пространстве имён `dgx_persist`.

На ESP32 с двумя контроллерами I²C можно включить сетевые тесты и аппаратную самопроверку в одну прошивку. Подключения те же, что в таблице выше.

```sh
idf.py -B build-all -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.all -D DGX_EXTRA_LOOPBACK=ON -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.network.defaults' build
```

С одной перемычкой GPIO17 → GPIO16 используйте `DGX_EXTRA_PAIR_LOOPBACK=ON` вместо `DGX_EXTRA_LOOPBACK=ON`.

## DS18B20

С `sdkconfig.ds18b20.defaults` проверяются аргументы конструктора. Если задать в `DGX_EXTRA_DS18B20_TEST_PIN` номер GPIO линии с одним или несколькими датчиками, проверка находит их, двадцать раз измеряет всеми сразу и по разу каждым. Успешный прогон выводит `DS18B20 hardware checks passed`.

## ESP-NOW

С `sdkconfig.esp_now.defaults` проверяются адреса, список чипов, отправка всем, пакет, который никто не подтвердил, и повторное создание объекта. Если добавить `sdkconfig.wifi.defaults`, `wifi_station` и `esp_now` удаляются в том и другом порядке.

Радио проверяют две платы с одной и той же прошивкой: они находят друг друга, одновременно обмениваются 100 пакетами по 250 байт, а затем зашифрованными. Каждая выводит `ESP-NOW pair checks passed`.

```sh
idf.py -B build-now -D IDF_TARGET=esp32 -D SDKCONFIG=build-now/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.esp_now.defaults" -D DGX_EXTRA_SCRIPT=esp_now_pair -p PORT build flash monitor
```

## Точка доступа

С `sdkconfig.wifi_ap.defaults` проверяются опции `wifi_ap` и его создание с разными адресами. Если добавить `sdkconfig.wifi.defaults` и `sdkconfig.esp_now.defaults`, три пользователя радио создаются и удаляются в разном порядке. `sdkconfig.udp_socket.defaults` добавляет проверки `captive_dns`.

В эфире её проверяют две платы. Одна - точка доступа с серверами DNS и HTTP, её запускают первой. Другая подключается к ней, сначала с неверным паролем, запрашивает страницы по несуществующему имени и, не отключаясь, сама становится точкой доступа. Они выводят `POINT CHECKS PASSED` и `CLIENT CHECKS PASSED`.

```sh
defaults="sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.wifi_ap.defaults;sdkconfig.udp_socket.defaults;sdkconfig.network.defaults;sdkconfig.http_client.defaults"
idf.py -B build-point -D IDF_TARGET=esp32s3 -D SDKCONFIG=build-point/sdkconfig -D "SDKCONFIG_DEFAULTS=$defaults" -D DGX_EXTRA_SCRIPT=wifi_ap_point -p PORT build flash monitor
idf.py -B build-client -D IDF_TARGET=esp32s3 -D SDKCONFIG=build-client/sdkconfig -D "SDKCONFIG_DEFAULTS=$defaults" -D DGX_EXTRA_SCRIPT=wifi_ap_client -p PORT build flash monitor
```

## Wi-Fi на ESP32-P4

`sdkconfig.esp_hosted.defaults` добавляет esp_hosted и задаёт выводы ESP32-C6, подключённого к ESP32-P4 по SDIO. Поставьте его последним в списке, и проверки `wifi_station` и `wifi_ap` пойдут на этом чипе, в том числе проверка на двух платах:

```sh
idf.py -B build-p4 -D IDF_TARGET=esp32p4 -D SDKCONFIG=build-p4/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.wifi_ap.defaults;sdkconfig.esp_hosted.defaults" -p PORT build flash monitor
```

## Перезапуск, сторожевой таймер и глубокий сон

Эта прошивка перезапускает плату, даёт сторожевому таймеру сработать и спит две секунды, а после каждого запуска проверяет его причину и байты в памяти RTC. Нужен чип, у которого такая память есть. Последний запуск выводит `Power cycle checks passed`.

```sh
idf.py -B build-power -D IDF_TARGET=esp32 -D SDKCONFIG=build-power/sdkconfig -D DGX_EXTRA_SCRIPT=power_cycle -p PORT build flash monitor
```

## Внешняя сеть

Файл с параметрами тестовой сети хранится отдельно от репозитория и содержит переменные `network_ssid`, `network_password` и при необходимости `network_ntp_server` (по умолчанию `pool.ntp.org`). Передайте его путь при сборке.

```sh
idf.py -B build-external -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.external -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.wifi.defaults;sdkconfig.network.defaults' -D DGX_EXTRA_WIFI_EXTERNAL_CONFIG=/path/to/wifi.tcl build
```

После подключения и повторного подключения к сети прошивка проверяет SNTP и выводит `NETWORK READY`, IP, имя `.local` и порт 8080. С компьютера в той же сети можно выполнить GET `/health`, POST `/echo`, передав двоичные данные, GET `/clock`, а затем GET `/done` для завершения теста и освобождения ресурсов.

Если компьютер одновременно подключён по Ethernet и Wi-Fi к одной подсети, при проверке доступности HTTP-сервера можно явно указать интерфейс Wi-Fi с помощью `curl --interface <interface> http://<ip>:8080/health`.

## MQTT

Добавьте `sdkconfig.mqtt.defaults` к настройкам проверочной прошивки. Тестовый брокер слушает локальный TCP-порт 18883, внешний брокер для этого сценария не требуется. Самопроверка проверяет CONNECT, SUBSCRIBE и UNSUBSCRIBE, публикации QoS 0/1/2, retain, двоичные данные, фрагментированное входящее сообщение длиной 2048 байт, уведомления TclOO, отказ брокера и повторное подключение.

## HTTP-клиент

Добавьте `sdkconfig.http_client.defaults` к настройкам проверочной прошивки. Локальный тестовый сервер проверяет POST с двоичным телом и собственными заголовками, ответы 201/404/302, chunked, HEAD, завершение соединения, ограничения размеров, таймаут и повторное использование клиента после ошибки.

## I²S

Добавьте `sdkconfig.i2s_tx.defaults`. Проверка использует BCLK GPIO4, WS GPIO18 и DOUT GPIO17, воспроизводит встроенный PCM-ресурс, стереоданные, проверяет остановку при продолжении другого скрипта и освобождение канала. Проверку сигнала на физическом выходе можно выполнить отдельно.

## Аудио через PWM

Добавьте `sdkconfig.pwm_audio.defaults`. Проверка воспроизводит PCM-ресурс и двоичные данные через GPIO17 с интерполяцией и без неё, проверяет остановку и совместное распределение ресурсов с классом `pwm`.

## Проигрыватель MP3

Добавьте `sdkconfig.romfs.defaults` и `sdkconfig.mp3.defaults`. Проверка играет из пакета секунду тона 440 Гц через I²S (BCLK GPIO4, WS GPIO18, DOUT GPIO17), через `mixer` вместе с его собственными звуками и через PWM на GPIO17. Она проверяет, сколько времени играет файл, ошибки `play` и `wait`, остановку, замену одного файла другим и удаление выхода, объектов `mixer` и `mp3_player` посреди звука и печатает свободную память до и после восьми объектов `mp3_player`. Игра из сети проверяется на компьютере, в `test/linux`.

## USB HID

Для ESP32-S3 добавьте `sdkconfig.usb_hid.defaults`. Проверка конструктора, аргументов и повторного открытия не посылает клавиши хосту. Проверка передачи отчётов требует соединения с USB OTG платы и запуска отдельного скрипта клавиатуры.

## BLE GATT

Добавьте `sdkconfig.ble_gatt.defaults`. Проверка создаёт сервис с характеристикой, проверяет двоичное значение, ограничения размера, запуск объявлений и повторный запуск. Запись с телефона и получение уведомления проверяются отдельно.

Если добавить ещё и `sdkconfig.ble_client.defaults`, следом идёт проверка клиента: аргументы, один владелец стека и сканирование.

Две платы проверяют клиент на сервере. Одна собирается с `-D DGX_EXTRA_BLE_PAIR=server` и `sdkconfig.ble_gatt.defaults` и объявляет себя как `DGX-Pair`; другая - с `-D DGX_EXTRA_BLE_PAIR=client` и `sdkconfig.ble_client.defaults`: находит её, подключается, пишет и читает обратно короткое и длинное значения и запись без ответа, подписывается на счётчик и получает десять уведомлений по порядку, отписывается, отключается и подключается снова. Успешный прогон выводит `ALL BLE CLIENT PAIR TESTS PASSED`.

```sh
idf.py -B build-ble-server -D IDF_TARGET=esp32 -D SDKCONFIG=build-ble-server/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.ble_gatt.defaults" -D DGX_EXTRA_BLE_PAIR=server -p SERVER_PORT build flash
idf.py -B build-ble-client -D IDF_TARGET=esp32 -D SDKCONFIG=build-ble-client/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.ble_client.defaults" -D DGX_EXTRA_BLE_PAIR=client -p CLIENT_PORT build flash monitor
```

## PCNT

Добавьте `sdkconfig.pcnt.defaults`. Тест проверяет настройку канала, запуск, остановку, обнуление и повторное создание счётчика; число внешних импульсов измеряется отдельным аппаратным тестом.

## RMT TX

Добавьте `sdkconfig.rmt_tx.defaults`. Проверка валидирует длительности и уровни, передаёт нечётное и чётное число импульсов, повторно создаёт передатчик. Измерение импульсов требует внешнего соединения.

При `sdkconfig.rmt_rx.defaults` проверяются ограничения параметров приёма, таймаут, уничтожение ожидающего объекта и повторное создание приёмника.

## RS-485

Добавьте `sdkconfig.rs485.defaults`. Проверка использует UART1, TX GPIO17, RX GPIO16, RTS GPIO18, передаёт двоичный кадр и проверяет освобождение порта. Обмен по линии и сигнал направления проверяются с трансивером.

## Modbus RTU

Добавьте `sdkconfig.modbus_rtu.defaults`. Проверка использует UART1, TX GPIO17, RX GPIO16, RTS GPIO18 без подключённых устройств: отказ неверных аргументов, занятость порта, таймаут без ответа, широковещательную запись, уничтожение объекта во время ожидания и повторное открытие. Обмен с устройством проверяется с трансивером RS-485.

## TWAI

Добавьте `sdkconfig.twai.defaults`. Проверка валидирует идентификаторы кадров, запускает и останавливает контроллер, читает состояние и освобождает его. Обмен кадрами проверяется с трансивером.

## TCP

Добавьте `sdkconfig.tcp_socket.defaults`. Сценарий открывает сервер и клиента на loopback, передаёт двоичные данные, проверяет EOF и повторное открытие.

При `sdkconfig.udp_socket.defaults` проверяются двоичные и пустые датаграммы, переполнение приёмного буфера и таймаут на loopback.

## Modbus TCP

Добавьте `sdkconfig.modbus_tcp.defaults`. Тестовый сервер Modbus TCP на Tcl с `tcp_socket` отвечает клиенту на loopback-адресе: чтение регистров и флагов, записи, исключения устройства, таймаут, отбрасывание опоздавшего ответа и закрытие соединения.

## WebSocket-сервер

Добавьте `sdkconfig.http_ws.defaults`. Локальный TCP-клиент проверяет рукопожатие, фрагментированное двоичное сообщение, серверную отправку, закрытие соединения и отказ при устаревшем идентификаторе.

## WebSocket-клиент

Добавьте `sdkconfig.websocket_client.defaults`. Проверка выполняет два подключения к локальному WebSocket-серверу, двоичную отправку, приём длинного и пустого сообщения, таймаут ожидания и закрытие соединения.

## MCPWM

Добавьте `sdkconfig.mcpwm.defaults`. Проверка использует GPIO17 и GPIO18, создаёт два выхода общего таймера в режимах счёта вверх и вверх-вниз, изменяет заполнение, останавливает и повторно создаёт ресурсы. Измерение формы сигналов выполняется отдельно.

## Камера

Добавьте `sdkconfig.camera.defaults`. Он включает PSRAM, а на ESP32-S3 - в восьмибитном режиме модулей с 8 МБ. Проверка рассчитана на Seeed XIAO ESP32S3 Sense. Она проверяет аргументы конструктора, делает по 21 снимку каждого из четырёх размеров и читает размер из их заголовков, печатает время на один снимок, меняет качество, яркость, контраст, насыщенность и экспозицию, удаляет камеру во время съёмки и проверяет, что камера возвращает внутреннюю память.

`camera_web.tcl` показывает камеру на странице собственной точки доступа платы, как в README. Собирайте с `-D DGX_EXTRA_SCRIPT=camera_web`, добавив `sdkconfig.wifi_ap.defaults`, `sdkconfig.udp_socket.defaults` и `sdkconfig.network.defaults`. Подключитесь телефоном к сети `Camera` с паролем `look-at-me`.

## Приём I²S

Добавьте `sdkconfig.i2s_rx.defaults`. Проверка использует BCLK GPIO4, WS GPIO18 и DIN GPIO16, проверяет размер кадра для 16- и 32-битного приёма стерео и отдельных слотов, таймаут режима slave без тактового сигнала, остановку и повторное открытие канала. Проверку содержимого PCM можно выполнить с внешним источником.
