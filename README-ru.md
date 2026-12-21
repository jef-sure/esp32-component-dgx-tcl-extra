# DGX Tcl Extra

[English version](README.md)

Наборы команд периферии и сетевых протоколов для [интерпретатора Tcl библиотеки DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-ru.md). Классы поддерживают создание объектов через `new` и `create`, наследование на Tcl и уничтожение объектов через `destroy`.

## Сборка

Добавить компонент `jef-sure/dgx-tcl-extra` в проект ESP-IDF и включить `CONFIG_DGX_ENABLE_TCL`. Компонент использует DGX начиная с 0.12.21 в серии 0.12. Скрипты компилирует `dgx_tcl_need()`, а `dgx_tcl_init()` добавляет наборы, команды которых они вызывают. Для модулей, приходящих во время работы прошивки, и имён объектов, вычисляемых скриптом, действуют обычные правила `KEEP` DGX.

Если в прошивку не вкладываются скрипты при сборке, программа может сама добавить нужные наборы после `dgx_tcl_init()` функциями `dgx_tcl_extra_*_init()` из заголовка `dgx_tcl_extra.h`.

## Сведения о чипе и адресные светодиоды

```tcl
set chip [esp info]
puts [dict get $chip chip]
puts [dict get $chip mac]
```

`esp info` возвращает словарь с моделью чипа (`chip`), его ревизией (`revision`, старший номер × 100 + младший), числом ядер (`cores`), текущей частотой процессора (`cpu_mhz`), объёмом flash и PSRAM в байтах (`flash_bytes`, `psram_bytes`), общим и свободным объёмом внутренней кучи (`heap_internal_total`, `heap_internal_free`), свободной PSRAM (`psram_free`) и заводским MAC-адресом (`mac`).

Класс `led_strip` включается настройкой `CONFIG_DGX_TCL_EXTRA_LED_STRIP` на чипах с RMT, тогда в прошивку добавляется драйвер адресных светодиодов Espressif.

```tcl
led_strip create rgb -pin 48 -count 1
rgb set 0 24 0 0
rgb show
rgb clear
rgb destroy
```

Опции конструктора — `-pin`, `-count` (1), `-model ws2812|sk6812|ws2811`, `-order grb|rgb|grbw|rgbw` и `-dma` (ложь; DMA доступен на соответствующих чипах). `set index red green blue ?-white value?` меняет цвет одного светодиода, `fill red green blue ?-white value?` — всей ленты в буфере, диапазон каждой составляющей 0–255. `count` возвращает число светодиодов. `show` передаёт цвета на ленту, `clear` гасит её, `destroy` освобождает драйвер. Во время передачи кадра скрипт стоит на паузе; буфер можно снова менять после её окончания.

В [примерах для ESP32-S3 N16R8](examples/s3_tutorial/README.md) — вывод в порт, сведения о чипе, управление цветом, радуга и кнопка BOOT.

## Сенсорные входы, постоянная память и буферы

Класс `touch` включается настройкой `CONFIG_DGX_TCL_EXTRA_TOUCH` с ESP-IDF 5.5 и новее на чипах с ёмкостными входами. Все объекты делят непрерывно сканирующий контроллер, метод `read` возвращает последний отсчёт. Для первого и третьего поколений сенсора используется фильтр драйвера. Скрипт может определить порог относительно значения в отсутствие касания.

```tcl
touch create key -pin 4
after 100
puts [key read]
key destroy
```

`nvs` открывает пространство имён в основном разделе NVS. Методы `get_int`, `get_string`, `get_bytes` принимают ключ и необязательное значение на случай отсутствия ключа (0 или пустое значение). Запись выполняют `set_int`, `set_string`, `set_bytes`, `erase` и `commit`. Опция `-readonly true` открывает хранилище для чтения. Двоичные данные, в том числе с нулевыми байтами, сохраняются через `set_bytes`. Ошибка инициализации раздела передаётся скрипту.

```tcl
nvs create settings -namespace my_app
settings set_int volume 23
settings commit
puts [settings get_int volume 10]
settings destroy
```

`buffer` выделяет и обнуляет буфер из `-size` байтов в `-memory internal` (по умолчанию) или `psram`. Методы `size`, `read offset count`, `write offset data`, `fill data ?-offset offset? ?-count count?` и `sum ?-offset offset? ?-count count?` работают с байтами. `fill` повторяет образец, `sum` считает сумму беззнаковых байтов по модулю 2³². Значение `-count -1` означает остаток буфера. Память выделяется вне границы памяти самого интерпретатора и возвращается при `destroy`.

```tcl
buffer create ram -size 4194304 -memory psram
ram fill [binary format H* 1234]
puts [ram sum]
ram destroy
```

## ADC и PWM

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

`adc` читает аналоговый вход по номеру GPIO. `-atten` принимает 0, 2.5, 6 или 12 дБ (по умолчанию 12). `read` возвращает отсчёт АЦП, `millivolts` — напряжение по калибровке ESP-IDF (на ESP32 при отсутствии заводской калибровки используется номинальное опорное напряжение 1100 мВ). Каналы одного блока АЦП делят драйвер oneshot. Второй объект на том же канале создать нельзя.

`pwm` использует низкоскоростную группу LEDC. Опции `-channel` и `-timer` задают номера канала и таймера (по умолчанию выбираются автоматически), `-frequency` — частоту в Гц (1000), `-resolution` — разрядность (10), `-duty` — начальное заполнение в процентах (0). Метод `duty` принимает 0–100 процентов, `frequency` возвращает частоту, `stop ?-level bool?` оставляет на выходе заданный уровень. Каналы с одинаковыми частотой и разрядностью могут использовать общий таймер. Если LEDC уже используется другими компонентами, укажите свободные канал и таймер явно: автоматический выбор учитывает ресурсы, занятые данным набором.

### Сервопривод

Класс [`servo`](tcl/servo.tcl) написан на Tcl и наследует `pwm`. Он настраивает частоту 50 Гц и разрядность 14 бит. Метод `angle degrees` задаёт положение от 0 до 180 градусов. Опции `-min_us` и `-max_us` задают границы длительности импульса в микросекундах (1000 и 2000 по умолчанию), `-pin`, `-channel` и `-timer` передаются базовому классу. До первого вызова `angle` заполнение равно нулю.

```tcl
servo create arm -pin 7 -min_us 1000 -max_us 2000
arm angle 90
arm angle 180
arm stop
arm destroy
```

Определение класса компилируется в один Tcl-модуль с использующим его скриптом. В `CMakeLists.txt` приложения после `idf_component_register()` укажите оба файла.

```cmake
idf_component_get_property(extra_dir jef-sure__dgx-tcl-extra COMPONENT_DIR)
dgx_tcl_need(app.tcl "${extra_dir}/tcl/servo.tcl")
```

В [уроке 13 для ESP32-S3](examples/s3_tutorial/main/lessons/13_servo.tcl) положение задаётся потенциометром через `adc`.

## I²C и SPI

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

| Класс | Опции и методы |
| --- | --- |
| `i2c_bus` | `-sda`, `-scl`, `-port` (автоматический выбор), `-pullup` (истина). `probe address ?-timeout ms?` проверяет наличие ответа по адресу. |
| `i2c_device` | `-bus`, `-address` (7-битный), `-frequency` (100000 Гц). `write data`, `read count`, `transfer data count` (запись с последующим чтением и повторным стартом), каждый с опцией `-timeout ms` (100). |
| `spi_bus` | `-host` (2 или 3 в зависимости от чипа), `-sclk`, `-mosi`, `-miso` (-1 для неиспользуемой линии данных), `-max_transfer` (4092 байта). |
| `spi_device` | `-bus`, `-cs` (-1, если выбор устройства делает программа), `-frequency` (1000000 Гц), `-mode` (0–3). `write data`, `read count` (при чтении передаёт нулевые байты), `transfer data` (дуплексный обмен). |

Методы обмена принимают и возвращают байтовые значения Tcl, например созданные через `binary format`. Объекты шин открывают драйвер ESP-IDF, на одной шине можно создать несколько устройств. Драйвер освобождается, когда удалены все устройства и закончены начатые операции обмена. Общая рабочая задача выполняет запросы I²C и SPI, пока существует хотя бы одна шина; скрипт ждёт завершения своей операции на паузе. Создание устройства I²C при выполняющемся обмене может дать `ESP_ERR_INVALID_STATE`: повторить вызов можно после завершения обмена. Программа выделяет шины и контакты для скриптов или пользуется ими после освобождения объектов Tcl.

## UART

```tcl
uart create serial -port 1 -tx 17 -rx 16 -baud 115200
serial write "hello\r\n"
set response [serial read 64 -timeout 100]
serial destroy
```

Дополнительные опции `uart` — `-bits` (5–8, по умолчанию 8), `-parity none|even|odd`, `-stop one|two`, `-rx_buffer` (1024 байта) и `-notify` (ложь). `available` возвращает количество принятых байтов в буфере, `read count ?-timeout ms?` читает до указанного количества и возвращает все байты, успевшие прийти к концу срока (по умолчанию 0, -1 — ждать без ограничения). `write data ?-timeout ms?` возвращает количество байтов, переданных в FIFO (по умолчанию срок 1000, -1 — ждать без ограничения). `flush` очищает буфер приёма. Между попытками чтения и записи скрипт стоит на паузе. У порта могут одновременно выполняться одно чтение и одна запись.

При `-notify true` наследник класса может определить метод `on_data count`, куда передаётся количество доступных байтов на момент события. Для уведомлений программа даёт интерпретатору кольцо сообщений (`dgx_tcl_ring_init`). Метод может забрать байты через `my read $count`; само уведомление из буфера ничего не читает.

## Wi-Fi

Класс `wifi_station` включается настройкой `CONFIG_DGX_TCL_EXTRA_WIFI` на чипах с Wi-Fi. Один объект управляет станцией, а при `destroy` освобождает драйвер. Если программа уже инициализировала стандартный интерфейс станции `WIFI_STA_DEF`, откройте его с `-attach true`. В этом режиме доступны сканирование и чтение состояния; соединением управляет программа. Программа и скрипт согласуют доступ к сканированию.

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

`scan ?-hidden bool? ?-limit count?` возвращает плоский список групп по четыре элемента (SSID, RSSI в дБм, канал, тип защиты), по умолчанию до 64 сетей. `connect -ssid name ?-password text? ?-timeout ms?` ищет точки доступа заданной сети на всех каналах, выбирает их по уровню сигнала и ждёт получения IPv4-адреса по DHCP. `connected` проверяет наличие соединения и адреса, `ip` возвращает адрес, `reason` — последний код причины отключения от точки доступа для управляемой станции. `connect` и `disconnect` доступны для собственного интерфейса. Пароль хранится драйвером в RAM. Сканирование и подключение приостанавливают скрипт, выполняясь в отдельной сетевой задаче; соединение перед повторным `connect` необходимо разорвать. При превышении срока подключения возвращается `ESP_ERR_TIMEOUT`.

## HTTP-сервер и mDNS

`http_server` включается настройкой `CONFIG_DGX_TCL_EXTRA_HTTP_SERVER`. Он принимает запросы на `-port` (80) с ограничением тела `-max_body` (4096 байтов), служебным UDP-портом `-control_port` (32768) и сроком ответа скрипта `-request_timeout` (10000 мс). Метод `wait ?-timeout ms?` возвращает словарь с идентификатором `id`, методом `method`, путём `path`, строкой запроса `query` в исходном кодировании URL и двоичным телом `body`. При отсутствии запроса к концу срока возвращается пустое значение (0 — проверить сразу, -1 — ждать без ограничения). Маршруты обрабатываются на Tcl. Сервер обслуживает запросы последовательно в задаче ESP-IDF.

```tcl
http_server create web -port 80
mdns create discovery -hostname dgx
discovery add_service _http 80
while {1} {
    set req [web wait]
    web respond [dict get $req id] -type text/plain -body {Hello from Tcl}
}
```

`respond id ?-status code? ?-type mime? ?-body data?` завершает запрос и ждёт окончания отправки. По умолчанию код 200, тип `text/plain`. Истёкший или уже обработанный идентификатор вызывает ошибку. Во время ожидания запроса и отправки скрипт приостанавливается.

`mdns` включается настройкой `CONFIG_DGX_TCL_EXTRA_MDNS` и использует компонент Espressif mDNS. Один объект владеет ответчиком, его `-hostname` задаётся без суффикса `.local`. Методы `add_service service port ?-protocol tcp|udp?` и `remove_service service ?-protocol tcp|udp?` публикуют и снимают службы (например `_http`). При уничтожении объекта службы и ответчик освобождаются. Приложение должно выделить этот ответчик скрипту. Оба класса работают поверх уже настроенного сетевого интерфейса.

## Системные часы

Настройка `CONFIG_DGX_TCL_EXTRA_CLOCK` добавляет `clock seconds` (секунды от начала 1970 года) и `clock format seconds ?-format pattern? ?-gmt bool?`. Форматы поддерживает `strftime` ESP-IDF. `clock timezone zone` задаёт системный часовой пояс в формате POSIX TZ. Диапазон секунд соответствует 32-битным целым Tcl.

```tcl
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
sntp create ntp -server pool.ntp.org
ntp wait -timeout 20000
puts [clock format [clock seconds] -format {%Y-%m-%d %H:%M:%S}]
```

Объект `sntp` запускает системный клиент SNTP с указанным сервером. `wait ?-timeout ms?` ждёт первой синхронизации, по умолчанию до 15000 мс; `synced` возвращает истину после неё. `destroy` останавливает клиент, установленные системные часы продолжают идти. Одновременно может существовать один клиент. Синхронизация требует настроенного сетевого интерфейса.

## MQTT-клиент

Набор `CONFIG_DGX_TCL_EXTRA_MQTT` добавляет класс `mqtt_client`. Клиент использует существующий сетевой интерфейс и MQTT 3.1.1. В ESP-IDF 5.x ESP-MQTT входит в SDK, в ESP-IDF 6.x подключается компонент `espressif/mqtt`.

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

Параметры конструктора: `-uri` (`mqtt://` или `mqtts://`), `-client_id`, `-username`, `-password`, `-ca` (сертификат удостоверяющего центра в PEM), `-keepalive` (60 секунд), `-reconnect` (true), `-max_message` (16384 байта на тему и тело вместе), `-queue` (8 событий) и `-notify` (false). При `mqtts://` клиент проверяет сертификат брокера с помощью переданного CA или набора сертификатов ESP, если он включён. Перед подключением по TLS установите системное время.

`connect ?-timeout ms?` (15000) ждёт подключения к брокеру, `connected` возвращает состояние соединения, `disconnect` останавливает задачу MQTT. При автоматическом повторном подключении создаётся чистая сессия MQTT, поэтому после события `connected` оформите подписки заново. `subscribe topic ?-qos 0|1|2?`, `unsubscribe topic` и `publish topic payload ?-qos 0|1|2? ?-retain bool?` возвращают идентификатор пакета (0 для публикации QoS 0). Публикация передаёт байты через ESP-MQTT. Операции, которые могут ждать сеть, выполняются в сетевой задаче, приостанавливая вызывающий скрипт.

`wait ?-timeout ms?` возвращает словарь очередного события (0 проверяет сразу, -1 ждёт без ограничения, по истечении времени возвращается пустое значение). Все события содержат `type` и `id`. В событии `message` также есть `topic`, двоичное `payload`, `qos`, `retain`, `dup`. В `connected` есть `session_present`, в `subscribed` — предоставленный брокером `qos` (128 означает отказ). Событие `published` подтверждает публикацию QoS 1 или 2, `unsubscribed` подтверждает отмену подписки, `disconnected` сообщает о прекращении соединения. Событие `error` содержит `error_type`, `reason`, `tls_error` и `socket_error`. Метод `lost` возвращает количество потерянных событий, включая слишком большие или незавершённые сообщения и переполнение приёмной очереди. Перед доставкой фрагменты сообщения собираются целиком.

При `-notify true` производный класс может реализовать `on_event type` и получить событие через `my wait`. Приложение должно выделить кольцо сообщений Tcl. При переполнении кольца уведомление может потеряться, событие остаётся в приёмной очереди.

## HTTP-клиент

Набор `CONFIG_DGX_TCL_EXTRA_HTTP_CLIENT` добавляет класс `http_client`. Он использует существующий сетевой интерфейс, поддерживает HTTP и HTTPS.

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

Параметры конструктора: `-timeout` (10000 мс для сетевых операций), `-max_body` (16384 байта), `-max_headers` (4096 байт), `-ca` (сертификат удостоверяющего центра в PEM). HTTPS проверяет сертификат сервера с помощью переданного CA или набора сертификатов ESP, если он включён. Перед подключением по TLS установите системное время.

`request method url ?-body bytes? ?-headers list?` поддерживает `get`, `post`, `put`, `delete`, `head`, `patch` и `options`. Заголовки запроса задаются списком пар имя–значение. Длина определяется размером двоичного тела. Метод возвращает словарь с `status` (HTTP-код), `headers` (блок заголовков ответа в байтах, каждая строка заканчивается CRLF, повторяющиеся имена сохраняются) и `body` (двоичные байты). Перенаправления и HTTP-коды ошибок возвращаются скрипту. Поддерживаются тела с указанной длиной, с передачей по частям (chunked) и с завершением соединения. При превышении заданного ограничения возвращается `ESP_ERR_INVALID_SIZE`. Сетевые операции выполняются в сетевой задаче, приостанавливая вызывающий скрипт на время запроса.

## Выход PCM через I²S

Набор `CONFIG_DGX_TCL_EXTRA_I2S_TX` добавляет класс `i2s_tx`. На выходе стандартный Philips I²S, стерео 16 бит. Моно передаётся по обоим каналам. Входные данные PCM — 8 бит без знака или 16 бит со знаком в порядке little-endian, для стерео каналы чередуются.

```tcl
i2s_tx create sound -bclk 7 -ws 8 -dout 9 -rate 16000
sound write [binary format H* 0000ff7f0080] -bits 16 -channels 1
sound play &voice
sound destroy
```

Дополнительные параметры конструктора `-mclk`, `-port` (-1 выбирает автоматически) и `-rate` (16000 Гц, диапазон 8000–192000 Гц). `write data ?-bits 8|16? ?-channels 1|2?` возвращает число воспроизведённых входных кадров. `play` принимает именованную ссылку на неизменяемый PCM-ресурс приложения. Приложение включает PCM-файл во flash, создаёт статический дескриптор `dgx_tcl_pcm_t` с данными, размером, частотой, разрядностью и числом каналов и после инициализации Tcl вызывает `dgx_tcl_extra_pcm_add(&tcl, "&voice", &descriptor)`. Дескриптор и данные должны оставаться доступны во время воспроизведения. Частота ресурса должна совпадать с частотой выхода. `busy` сообщает о воспроизведении, `stop` прерывает его. Задача аудио преобразует кадры блоками и дожидается опустошения DMA перед возвратом; вызывающий скрипт приостанавливается.

## Аудио через ШИМ

Набор `CONFIG_DGX_TCL_EXTRA_PWM_AUDIO` добавляет класс `pwm_audio`. Канал LEDC формирует восьмибитную ШИМ-несущую, аппаратный таймер GPTimer обновляет отсчёты. Используются те же неизменяемые PCM-ресурсы, что для I²S.

```tcl
pwm_audio create audio -pin 6
audio play &voice -factor 8 -linear true
audio destroy
```

Конструктор принимает `-pin`, `-carrier` (250000 Гц), `-channel` и `-timer` (автоматический выбор). `write data ?-rate hz? ?-bits 8|16? ?-channels 1|2? ?-factor n? ?-linear bool?` по умолчанию использует частоту 8000 Гц, восьмибитное моно без знака и восьмикратную линейную интерполяцию. `play` берёт формат из ресурса и принимает параметры интерполяции. Коэффициент 1–8, максимальная выходная частота отсчётов 64000 Гц. Стерео смешивается в моно. При воспроизведении используется ограниченное кольцо отсчётов во внутренней памяти, его опустошение вызывает `ESP_ERR_TIMEOUT`. Методы `busy` и `stop` работают так же, как в I²S. Выход GPIO выдаёт ШИМ-сигнал, для динамика нужны подходящий фильтр и усилитель.

## Клавиатура USB HID

На чипах с USB OTG включите `CONFIG_DGX_TCL_EXTRA_USB_HID` и задайте `CONFIG_TINYUSB_HID_COUNT=1`. Класс `usb_hid_keyboard` управляет стеком TinyUSB и предоставляет один интерфейс клавиатуры с boot-протоколом.

```tcl
usb_hid_keyboard create keyboard
keyboard tap 4
keyboard text "Hello\n"
keyboard destroy
```

`ready` проверяет готовность отправки отчёта. `report keys ?-modifiers mask? ?-timeout ms?` отправляет до шести кодов клавиш HID и битовую маску модификаторов из спецификации USB HID. `tap key` нажимает и отпускает клавишу, `release` отправляет пустой отчёт. `text` преобразует ASCII с использованием американской раскладки. При ожидании отправки отчёта скрипт приостанавливается, срок по умолчанию 1000 мс (для текста 10000 мс). Устройством может управлять один объект клавиатуры.

## Сервер BLE GATT

На чипах с BLE включите `CONFIG_DGX_TCL_EXTRA_BLE_GATT`, `CONFIG_BT_ENABLED` и `CONFIG_BT_NIMBLE_ENABLED`. Сервисы и характеристики создаются до запуска объявлений.

```tcl
ble_server create radio -device_name DGX
ble_service create service -server radio -uuid 12345678-1234-5678-1234-56789abcdef0
ble_characteristic create value -service service \
    -uuid 12345678-1234-5678-1234-56789abcdef1 -notify true -max_size 3
value set [binary format H* ff0000]
radio start
```

`ble_server start ?-timeout ms?` (5000) ждёт начала объявлений, `stop` останавливает стек, `advertising` и `connected` возвращают состояние. После отключения клиента объявления возобновляются. Стеком NimBLE управляет один сервер. Параметры характеристики `-read`, `-write`, `-notify`, `-events`, `-max_size` (512 байт) и начальное двоичное `-value`. Методы `get` и `set` читают и заменяют байты, `notify` запрашивает уведомление подписанных клиентов. При `-events true` и наличии кольца Tcl производный класс может реализовать `on_write count` и прочитать текущее значение через `my get`. Сервисы и характеристики регистрируются при запуске сервера; для добавления новых остановите сервер. Атрибуты используют обычные права GATT чтения и записи без шифрования.

## Счётчик импульсов

На чипах с PCNT включите `CONFIG_DGX_TCL_EXTRA_PCNT`. `pcnt create counter ?-low n? ?-high n? ?-accumulate bool? ?-filter ns?` создаёт счётчик с границами -30000 и 30000 и включённым накоплением при переполнении. `channel -edge pin ?-level pin? ?-positive hold|increase|decrease? ?-negative ...? ?-level_high keep|inverse|hold? ?-level_low ...?` настраивает аппаратный канал. Каналы добавляются до `start`; `stop` останавливает счёт, `count` читает, `clear` обнуляет значение. Два канала с противоположными действиями по фронтам и уровням позволяют подключить квадратурный энкодер.

## Передача импульсов RMT

Включите `CONFIG_DGX_TCL_EXTRA_RMT_TX`. `rmt_tx create tx -pin 17 ?-resolution hz? ?-invert bool? ?-idle bool?` создаёт передатчик, разрешение по умолчанию 1 МГц. `send pulses ?-timeout ms?` принимает список пар длительность в тактах и уровень (0 или 1); длительность 1–32767. Скрипт приостанавливается до завершения передачи, результатом является число импульсов. `busy` проверяет состояние передачи.

Включите `CONFIG_DGX_TCL_EXTRA_RMT_RX` для `rmt_rx create rx -pin 16 ?-resolution hz? ?-invert bool? ?-symbols count?` (1 МГц и 256 символов по умолчанию). `receive ?-min_ns ns? ?-max_ns ns? ?-timeout ms?` ждёт законченную последовательность импульсов, возвращает пары длительность в тактах и уровень или пустой список при таймауте. При -1 ожидание без ограничения срока. `busy` проверяет состояние приёма. На ESP32 и ESP32-S2 приёмник держит весь кадр в памяти RMT: каждые 64 символа `-symbols` занимают память одного канала RMT (8 каналов на ESP32, 4 на ESP32-S2), поэтому `-symbols 64` оставляет остальные каналы свободными. На чипах с приёмом ping-pong хватает одного блока при любом `-symbols`.

## RS-485

Включите `CONFIG_DGX_TCL_EXTRA_RS485` для `uart_rs485 create bus -port 1 -tx 17 -rx 16 -rts 18 -baud 115200`. Класс использует полудуплексный режим UART и автоматически управляет направлением внешнего трансивера по RTS. Дополнительные параметры `-bits`, `-parity`, `-stop`, `-rx_buffer`, `-tx_buffer`, `-invert_rts`. `write data ?-timeout ms?` передаёт двоичный кадр и ждёт физического завершения передачи, включая переключение направления. При превышении срока ошибка выдаётся после окончания кадра. `read count ?-timeout ms?` возвращает до указанного числа байтов, `available` сообщает количество принятых байтов, `flush` очищает приёмный буфер. Для подключения к линии нужен трансивер RS-485.

## TWAI (классический CAN)

Включите `CONFIG_DGX_TCL_EXTRA_TWAI`. `twai create can -tx 21 -rx 22 ?-port n? ?-baud rate? ?-mode normal|noack|listen?` создаёт контроллер CAN 2.0. Класс использует классический драйвер TWAI и недоступен на чипах с контроллером CAN FD, например ESP32-C5. Скорости 50000, 100000, 125000, 250000, 500000 (по умолчанию) и 1000000 бит/с. `start`, `stop`, `recover` управляют контроллером, `status` возвращает состояние, заполнение очередей и счётчики ошибок. `send id data ?-extended bool? ?-remote bool? ?-dlc n? ?-timeout ms?` ставит кадр (до 8 байт) в очередь; `receive` возвращает словарь с `id`, `extended`, `remote`, `dlc`, `data` или пустое значение по таймауту. `destroy` ждёт завершения начатого восстановления до 100 мс; если линия не даёт контроллеру восстановиться, он остаётся занятым до перезагрузки. Для подключения к линии нужен CAN-трансивер.

## TCP-сокеты

Включите `CONFIG_DGX_TCL_EXTRA_TCP_SOCKET`. `tcp_socket create sock ?-family ipv4|ipv6?` создаёт сокет. `connect host port ?-timeout ms?` разрешает имя и подключается; `listen ?-address address? ?-port port? ?-backlog n?` привязывает адрес и открывает порт (0 выбирает свободный). `accept client ?-timeout ms?` создаёт подключённый сокет. `local` и `peer` возвращают словари с адресом и портом. `read count` и `write data` принимают `-timeout`, передают двоичные байты и возвращают частичный результат при таймауте. `eof` сообщает о закрытии стороны собеседника, `close` освобождает дескриптор и позволяет подключиться снова.

Включите `CONFIG_DGX_TCL_EXTRA_UDP_SOCKET` для `udp_socket create sock ?-family ipv4|ipv6? ?-address address? ?-port port? ?-broadcast bool?`. Сокет сразу привязывается к адресу, `local` возвращает адрес и порт. `send host port data ?-timeout ms?` отправляет одну датаграмму и возвращает её размер. `receive ?-max_size n? ?-timeout ms?` возвращает словарь с адресом, портом и двоичными данными. Пустая датаграмма возвращается словарём с пустыми данными, таймаут — пустым результатом. Обрезанная датаграмма вызывает `ESP_ERR_INVALID_SIZE`.

## Ошибки

Известные при сборке неверные опции и типы значений проверяет компилятор `dgx_tclc`. Ошибки во время работы, в том числе ошибки драйверов ESP-IDF, передаются через исключения Tcl.

```tcl
try {
    adc create adc1 -pin 34
} trap {ESP_ERR ESP_ERR_INVALID_ARG} {message options} {
    puts $message
}
```

Проверочная прошивка `test/firmware` собирает все пять наборов с локальной копией DGX, лежащей рядом с этим репозиторием. Она проверяет отказ конструкторов при неверных аргументах, без выбора выводов платы.

### Сервер WebSocket

Включите `CONFIG_DGX_TCL_EXTRA_HTTP_WS` и создайте `http_server` с параметром `-ws_path /ws` для приёма соединений WebSocket по этому пути. `-ws_queue` ограничивает число ожидающих событий (по умолчанию 8), `-max_body` также ограничивает размер собранного сообщения. `ws_wait ?-timeout ms?` возвращает словарь с полями `event` (`open`, `message` или `close`) и `client`. Для сообщения добавляются поля `type` (`text` или `binary`) и `data`. `ws_send client data ?-type text|binary?` отправляет сообщение выбранному соединению. Обычный GET этого пути без перехода на WebSocket получает ответ 400 и не открывает соединение. `ws_clients` перечисляет идентификаторы активных соединений, `ws_lost` считает события, потерянные при переполнении очереди или нехватке памяти. Перед отправкой WebSocket-сообщений ответьте на ожидающие HTTP-запросы.

## Клиент WebSocket

Включите `CONFIG_DGX_TCL_EXTRA_WEBSOCKET_CLIENT`. `websocket_client create ws -uri ws://host/path ?-ca pem? ?-max_message bytes? ?-queue n? ?-timeout ms?` создаёт клиент с ограниченной очередью (по умолчанию 8 событий и 4096 байтов на сообщение). Для `wss://` передайте доверенный CA или включите пакет сертификатов ESP-IDF. `connect` устанавливает соединение, `connected` сообщает о его состоянии, `disconnect` закрывает его, `send data ?-type text|binary?` отправляет целое сообщение. Задача приёма собирает фрагменты сообщений и отвечает на ping. `wait ?-timeout ms?` возвращает словарь события (`open`, `close`, `message` с полями `type` и `data` или `error` с полем `code`). `lost` считает потерянные события. После закрытия повторно вызовите `connect`.

## MCPWM

Включите `CONFIG_DGX_TCL_EXTRA_MCPWM`. `mcpwm create motor -pin 17 ?-pin_b 18? ?-group n? ?-frequency hz? ?-resolution hz? ?-center bool? ?-duty percent? ?-duty_b percent?` выделяет таймер и один или два независимо управляемых выхода с общим периодом. Частота по умолчанию 1000 Гц, частота счётчика 1 МГц. `-center` выбирает симметричный счёт вверх-вниз. Изначально выходы удерживаются в нуле. `start` и `stop` запускают генерацию или переводят оба выхода в низкий уровень; `duty percent ?-output a|b?` задаёт заполнение от 0 до 100. `frequency` возвращает номинальную частоту, вычисленную из заданной частоты счётчика и периода, `running` сообщает о запуске таймера.

## Приём I²S

Включите `CONFIG_DGX_TCL_EXTRA_I2S_RX`. `i2s_rx create mic -bclk 21 -ws 22 -din 16 ?-mclk pin? ?-port n? ?-rate hz? ?-bits 16|32? ?-slot stereo|left|right? ?-role master|slave?` настраивает стандартный формат Philips I²S (по умолчанию 16 кГц, стерео 16 бит, master). Для микрофонов с 24-битным значением в 32-битном слоте используйте `-bits 32` и нужный слот. `read frames ?-timeout ms?` принимает PCM в отдельной задаче и возвращает целые кадры со знаковыми отсчётами little-endian, чередующимися для стерео. При таймауте возвращаются принятые кадры. `-1` означает ожидание без ограничения, `0` возвращает пустое значение без запуска приёма. `busy` сообщает о текущем приёме, `stop` отменяет его. Задачи приёма и воспроизведения независимы.
