# DGX Tcl Extra

[English version](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README.md)

Периферия ESP32 и сетевые протоколы для [интерпретатора Tcl библиотеки DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-ru.md): АЦП, ШИМ, шины I²C и SPI, UART, звук, Wi-Fi, HTTP, MQTT, Modbus, BLE и другое, в виде классов TclOO. Сам интерпретатор входит в DGX, здесь только наборы команд к нему.

Скрипт на микроконтроллере то и дело ждёт: ответа датчика на шине, конца передачи кадра, пакета из сети. Задача, в которой работает интерпретатор, обычно занята и другим - экраном, опросом кнопок, своими скриптами, - поэтому ждать в ней нельзя. Команда этого компонента, которой нужно ждать, ставит на паузу только вызвавший её скрипт и возвращает управление задаче-владельцу. Сама блокирующая работа идёт в задачах компонента, а когда она закончится, скрипт продолжится с того же места. Для автора скрипта это выглядит как обычный вызов: `set bytes [sensor read 6]`.

```tcl
i2c_bus create bus0 -sda 21 -scl 22
i2c_device create sensor -bus bus0 -address 0x44
sensor write [binary format H* 2400]
set bytes [sensor read 6]
```

## Быстрый старт

Компонент лежит в [реестре компонентов Espressif](https://components.espressif.com/components/jef-sure/dgx-tcl-extra); ему нужны ESP-IDF 5.4 или новее и DGX начиная с 0.12.21 в серии 0.12, который менеджер компонентов подтянет сам. Проект с нуля, в котором скрипт плавно зажигает и гасит светодиод:

```sh
idf.py create-project fade && cd fade
idf.py add-dependency "jef-sure/dgx-tcl-extra^0.1.0"
echo "CONFIG_DGX_ENABLE_TCL=y" > sdkconfig.defaults
```

Скрипт кладётся в `main/fade.tcl`:

```tcl
# светодиод на GPIO2 через резистор: ярче, потом тусклее, и так по кругу
puts "Tcl on [dict get [esp info] chip]"
pwm create led -pin 2
while 1 {
    for {set duty 0} {$duty <= 100} {incr duty 2} {led duty $duty; after 20}
    for {set duty 100} {$duty >= 0} {incr duty -2} {led duty $duty; after 20}
}
```

`main/CMakeLists.txt` компилирует его при сборке и вкладывает в прошивку:

```cmake
idf_component_register(SRCS "fade.c")
dgx_tcl_need(fade.tcl)
```

`main/fade.c` запускает интерпретатор и даёт скрипту работать:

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

В мониторе появится `Tcl on esp32`. Скрипт ждёт в `after`, а задача `app_main` в это время свободна: в `dgx_tcl_step_wait` она делает шаги скриптов, когда им пора. Подробнее о том, как вложить несколько скриптов, дать им консоль и свои команды на C, - в [первых шагах с Tcl в DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-start-ru.md).

## Сборка

Каждый набор команд включается в menuconfig, в меню «DGX Tcl Modules», и собирается, только если включён. Без настроек в прошивке есть сведения о чипе, NVS, буферы, АЦП, ШИМ с сервоприводом, I²C, SPI и UART. Остальное, от адресных светодиодов до BLE, включается своей настройкой `CONFIG_DGX_TCL_EXTRA_*`; её имя указано в начале каждого раздела ниже. Набор, которому нужна периферия, которой нет у чипа, в меню не появляется.

Некоторым наборам нужны компоненты Espressif: светодиодам - `led_strip`, mDNS - `mdns`, USB-клавиатуре - `esp_tinyusb`, а MQTT в ESP-IDF 6 - `mqtt`, который там вынесен из SDK. Скачивать их вручную не нужно. В манифесте этого компонента у каждой такой зависимости стоит условие на настройку набора, и менеджер компонентов подключает её, только когда набор включён. Менеджер из ESP-IDF 5.4 настройки в условиях читать ещё не умеет, поэтому на 5.4 эти компоненты подключаются всегда, даже если набор выключен.

Скрипты компилирует при сборке функция CMake `dgx_tcl_need()` из DGX; как вложить скрипт в прошивку и запустить его из `main.c`, рассказано в [первых шагах с Tcl в DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-start-ru.md). Компилятор видит, какие команды вызывают скрипты, и `dgx_tcl_init()` добавляет в интерпретатор только эти наборы. Для модулей, которые приходят во время работы прошивки, и для имён команд и объектов, которые скрипт вычисляет, действуют обычные правила `KEEP` DGX. Если скрипты не вкладываются в прошивку при сборке, программа добавляет нужные наборы сама, после `dgx_tcl_init()`, функциями `dgx_tcl_extra_*_init()` из заголовка `dgx_tcl_extra.h`.

Здесь рассказано, как компонент устроен и как им пользоваться. Все опции, значения по умолчанию, возвращаемые значения и ошибки каждого метода перечислены в [справочнике API](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/docs/reference-ru.md).

## Как ведут себя команды

Несколько правил одинаковы для всех классов, поэтому скажу их здесь, а не в каждом разделе.

Объекты создаются через `create name` или `new` и удаляются через `destroy`, от классов можно наследовать на Tcl. Опции конструктора и методов передаются как `-name value`; в описаниях ниже значение по умолчанию стоит в скобках после опции.

Данные, которые уходят в железо или в сеть и приходят оттуда, - это байты Tcl, например из `binary format`. Нулевые байты и последовательности, не являющиеся UTF-8, проходят без изменений.

Пока команда ждёт, её скрипт стоит на паузе, а остальные скрипты и программа работают. Ждут задачи компонента: одна общая для I²C, SPI, RS-485, передатчика RMT и адресных светодиодов, одна для звука, три сетевые задачи по 8 КБ стека с общей очередью и своя задача у каждого приёмника I²S. Три сетевые задачи нужны, чтобы медленный собеседник задерживал остальные сетевые операции, только когда ждут сразу три. Опция `-timeout ms` ограничивает ожидание: `0` значит «проверить и сразу вернуться», `-1` - ждать без ограничения, если метод это допускает. Срок по умолчанию у каждого метода свой и указан в его описании. Большинство методов, которые ждут того, что может и не прийти, - события, сообщения, датаграммы, - по умолчанию не ждут: их срок 0, и в цикле ожидания его нужно задать.

Неверные опции и типы значений, известные при сборке, находит компилятор `dgx_tclc`. Ошибки во время работы, в том числе ошибки драйверов ESP-IDF, становятся исключениями Tcl с `-errorcode {ESP_ERR имя число}`, а исключения устройств Modbus - с `{MODBUS имя код}`:

```tcl
try {
    adc create adc1 -pin -1
} trap {ESP_ERR ESP_ERR_INVALID_ARG} {message options} {
    puts $message
}
```

Некоторые классы могут сообщать о событиях сами: UART о пришедших байтах, MQTT о сообщениях, BLE о записи в характеристику. Для этого объект создаётся с `-notify true` (у BLE `-events true`), а наследник класса определяет метод `on_data`, `on_event` или `on_write`. Уведомления идут через кольцо сообщений интерпретатора, поэтому программа должна создать его функцией `dgx_tcl_ring_init()` и передать в поле `ring` конфигурации интерпретатора, как описано в [C API Tcl DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-ru.md). Уведомление только сообщает о событии, а данные метод забирает сам, обычным вызовом через `my`. Задачи, которые кладут уведомления, по правилу DGX должны остановиться до `dgx_tcl_deinit()`, поэтому программа, завершающая интерпретатор, сначала удаляет свои объекты с `-notify true`.

Номера выводов в примерах взяты для ESP32, а у `led_strip` - для RGB-светодиода платы ESP32-S3. Шины, выводы и периферию делят программа и скрипты. Программа выделяет скрипту то, что ему можно трогать, или пользуется этим после того, как объекты Tcl удалены.

## Чип, память и хранение

`esp info` возвращает словарь со сведениями о чипе:

```tcl
set chip [esp info]
puts [dict get $chip chip]
puts [dict get $chip mac]
```

В нём модель (`chip`), ревизия (`revision`, старший номер × 100 + младший), число ядер (`cores`), текущая частота процессора (`cpu_mhz`), объёмы flash и PSRAM в байтах (`flash_bytes`, `psram_bytes`), весь и свободный объём внутренней 8-битной кучи (`heap_internal_total`, `heap_internal_free`), свободная PSRAM (`psram_free`) и заводской MAC-адрес (`mac`).

`nvs` открывает пространство имён в основном разделе NVS. `get_int`, `get_string` и `get_bytes` принимают ключ и значение на случай, если ключа нет (без него - 0 или пустое значение). Пишут `set_int`, `set_string` и `set_bytes`, удаляет ключ `erase`, а на flash всё попадает после `commit`. Двоичные данные, с нулевыми байтами в том числе, хранятся через `set_bytes`. `-readonly true` открывает пространство только для чтения. Если раздел NVS не удалось инициализировать, скрипт получает ошибку.

```tcl
nvs create settings -namespace my_app
settings set_int volume 23
settings commit
puts [settings get_int volume 10]
settings destroy
```

`buffer` нужен, когда байтов много: например, кадр для ленты или запись звука. Он выделяет `-size` байтов (обязательно, от 1) во внутренней памяти (`-memory internal`, по умолчанию) или в PSRAM (`-memory psram`) и обнуляет их. Эта память не входит в память самого интерпретатора и возвращается при `destroy`. `size` возвращает размер, `read offset count` и `write offset data` читают и пишут байты, `fill data ?-offset n? ?-count n?` повторяет образец, `sum ?-offset n? ?-count n?` считает сумму байтов без знака по модулю 2³². `-count -1` означает «до конца буфера».

```tcl
buffer create ram -size 4194304 -memory psram
ram fill [binary format H* 1234]
puts [ram sum]
ram destroy
```

## Периферия

### АЦП и ШИМ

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

`adc` читает аналоговый вход, заданный номером GPIO. Ослабление `-atten` - 0, 2.5, 6 или 12 дБ (12). `read` возвращает отсчёт АЦП, `millivolts` - напряжение по калибровке ESP-IDF; на ESP32 без заводской калибровки в eFuse берётся номинальное опорное напряжение 1100 мВ. Каналы одного блока АЦП делят его драйвер oneshot, второй объект на том же канале создать нельзя. На чипе, АЦП которого ESP-IDF пока не поддерживает, например на ESP32-H21, класса `adc` нет.

`pwm` работает на низкоскоростной группе LEDC. Опции: `-frequency` в Гц (1000), `-resolution` в битах (10), начальное заполнение `-duty` в процентах (0), номера `-channel` и `-timer` (выбираются сами). `duty` задаёт заполнение от 0 до 100 процентов, `frequency` возвращает частоту, `stop ?-level bool?` оставляет на выходе низкий или высокий уровень. Каналы с одинаковыми частотой и разрядностью делят один таймер. Свободные канал и таймер выбираются только среди тех, что занял этот набор, поэтому, если LEDC пользуются и другие компоненты, номера нужно задать явно.

### Сервопривод

Класс [`servo`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/tcl/servo.tcl) написан на Tcl и наследует `pwm`: заодно это пример наследования от класса на C. Он ставит частоту 50 Гц и разрядность 14 бит, а `angle degrees` задаёт положение от 0 до 180 градусов. Границы импульса в микросекундах задают `-min_us` (1000) и `-max_us` (2000), а `-pin`, `-channel` и `-timer` уходят базовому классу. До первого `angle` заполнение нулевое, и импульсов на выходе нет.

```tcl
servo create arm -pin 7 -min_us 1000 -max_us 2000
arm angle 90
arm angle 180
arm stop
arm destroy
```

Класс компилируется в один модуль со скриптом, который им пользуется, поэтому в `CMakeLists.txt` приложения, после `idf_component_register()`, указываются оба файла:

```cmake
idf_component_get_property(extra_dir jef-sure__dgx-tcl-extra COMPONENT_DIR)
dgx_tcl_need(app.tcl "${extra_dir}/tcl/servo.tcl")
```

В [уроке 13 для ESP32-S3](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/main/lessons/13_servo.tcl) положение привода задаётся потенциометром через `adc`.

### I²C и SPI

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

Объект шины открывает драйвер ESP-IDF, на одной шине можно создать несколько устройств. Драйвер освобождается, когда удалены все устройства и закончились начатые обмены. Обмены выполняет общая задача периферии; она существует, пока у неё есть хотя бы один пользователь, например шина. Если устройство I²C создаётся в момент, когда на шине идёт обмен, можно получить `ESP_ERR_INVALID_STATE`, и вызов нужно повторить после обмена.

| Класс | Опции и методы |
| --- | --- |
| `i2c_bus` | `-sda`, `-scl`, `-port` (выбирается сам), `-pullup` (истина). `probe address ?-timeout ms?` проверяет, отвечает ли устройство по адресу. |
| `i2c_device` | `-bus`, `-address` (7 бит), `-frequency` (100000 Гц). `write data`, `read count` и `transfer data count` (запись, повторный старт и чтение), у каждого `-timeout ms` (100, `-1` не допускается). |
| `spi_bus` | `-host` (2 или 3, в зависимости от чипа), `-sclk`, `-mosi`, `-miso` (-1 для неиспользуемой линии данных), `-max_transfer` (4092 байта). |
| `spi_device` | `-bus`, `-cs` (-1, если выбором устройства управляет программа), `-frequency` (1000000 Гц), `-mode` (0-3). `write data`, `read count` (при чтении передаются нулевые байты) и `transfer data` (одновременные передача и приём). |

### UART

```tcl
uart create serial -port 1 -tx 17 -rx 16 -baud 115200
serial write "hello\r\n"
set response [serial read 64 -timeout 100]
serial destroy
```

Кроме выводов и скорости, `uart` принимает `-bits` (5-8, по умолчанию 8), `-parity none|even|odd`, `-stop one|two` и размер приёмного буфера `-rx_buffer` (1024 байта, должен быть больше аппаратного FIFO). `available` возвращает число принятых байтов в буфере. `read count ?-timeout ms?` читает до `count` байтов и, если к концу срока пришло меньше, возвращает то, что пришло; срок по умолчанию 0. `write data ?-timeout ms?` возвращает число байтов, переданных в FIFO; срок по умолчанию 1000 мс. `flush` очищает буфер приёма. Одновременно у порта могут идти одно чтение и одна запись.

С `-notify true` наследник класса получает вызов `on_data count` с числом байтов, доступных на момент события, и забирает их через `my read $count`.

### RS-485 и Modbus RTU

`uart_rs485` (`CONFIG_DGX_TCL_EXTRA_RS485`) - UART в полудуплексном режиме, который сам переключает направление внешнего трансивера RS-485 по выводу RTS.

```tcl
uart_rs485 create bus -port 1 -tx 17 -rx 16 -rts 18 -baud 115200
```

Опции те же, что у `uart`, кроме `-notify`, и ещё `-tx_buffer` и `-invert_rts`; выводы `-tx`, `-rx` и `-rts` обязательны. `write data ?-timeout ms?` (1000, `0` не допускается) передаёт кадр и возвращается, когда он физически ушёл в линию и направление переключено обратно; если срок истёк посреди кадра, ошибка придёт после его окончания. `read` (срок по умолчанию 0), `available` и `flush` работают как у `uart`, но в отличие от него операции идут по одной: чтение во время записи даёт `ESP_ERR_INVALID_STATE`.

`modbus_rtu_client` (`CONFIG_DGX_TCL_EXTRA_MODBUS_RTU`) - клиент (master) Modbus RTU на той же линии. Он сам владеет UART, и другой класс тот же порт открыть не может. Обязательны `-port`, `-tx`, `-rx` и `-rts`; кроме них, `-baud` (19200), `-bits` (8), `-parity` (`even`), `-stop` (`one`), `-invert_rts` и `-turnaround` (100 мс, о нём ниже). Буферы драйвера - по 512 байт.

```tcl
modbus_rtu_client create meter -port 1 -tx 17 -rx 16 -rts 18 -baud 9600
set power [meter read_input_registers 1 12 2]
meter write_register 3 100 1500
meter destroy
```

Первый аргумент каждого запроса - адрес устройства, 1-247. Скрипт ждёт ответа не дольше `-timeout ms` (1000; -1 - без ограничения, 0 не допускается).

- `read_coils unit address count` и `read_discrete_inputs` возвращают список из 0 и 1, до 2000 значений.
- `read_holding_registers unit address count` и `read_input_registers` возвращают список регистров от 0 до 65535, до 125 значений.
- `write_coil unit address bool` и `write_register unit address value` пишут одно значение. Регистр принимает от -32768 до 65535 и сохраняет младшие 16 бит.
- `write_coils unit address list` и `write_registers unit address list` пишут до 1968 флагов или 123 регистров.
- `request unit function data` отправляет любую другую функцию с двоичными данными запроса и возвращает данные ответа без кода функции.
- `busy` сообщает, идёт ли запрос. Запросы идут по одному: второй, начатый во время первого, получает `ESP_ERR_INVALID_STATE`.

Адрес 0 - широковещательная запись, или `request` всем устройствам. Ответа на него нет, поэтому команда возвращается, как только кадр отправлен, а следующий запрос ждёт после неё `-turnaround` мс (100). Срок запроса отсчитывается от начала его передачи, и это ожидание в него не входит. Между кадрами выдерживается пауза в 3,5 символа, а на скоростях выше 19200 бод - 1750 мкс.

Ошибки: исключение устройства даёт `-errorcode {MODBUS имя код}`, например `MODBUS ILLEGAL_DATA_ADDRESS 2`; отсутствие ответа - `ESP_ERR_TIMEOUT`; искажённый кадр - `ESP_ERR_INVALID_CRC`; ответ, который не подходит к запросу, - `ESP_ERR_INVALID_RESPONSE`; ответ на `request` длиннее кадра Modbus - `ESP_ERR_INVALID_SIZE`.

В кадре RTU нет номера транзакции. Поэтому после таймаута линия молчит ещё `-turnaround` мс, а ответ, пришедший за это время, выбрасывается перед следующим запросом. Ответ, опоздавший больше, с тем же адресом, функцией и длиной, будет принят за ответ на следующий запрос, так что `-turnaround` стоит ставить не меньше наибольшей задержки самого медленного устройства. Ответ принимается, когда после него наступила тишина, около 12 символов плюс 2 мс. Для восьми перечисленных функций длина ответа известна заранее, и лишние байты после него дают `ESP_ERR_INVALID_SIZE`; для `request` с другой функцией конец ответа определяет только эта тишина. Ответ читается опросом приёмного буфера прямо из ожидающего скрипта, отдельной задачи для этого нет.

### Адресные светодиоды

`led_strip` (`CONFIG_DGX_TCL_EXTRA_LED_STRIP`, чипы с RMT) управляет лентой через драйвер адресных светодиодов Espressif.

```tcl
led_strip create rgb -pin 48 -count 1
rgb set 0 24 0 0
rgb show
rgb clear
rgb destroy
```

Опции: `-pin`, `-count` (1), `-model ws2812|sk6812|ws2811`, `-order grb|rgb|grbw|rgbw` и `-dma` (ложь; DMA есть не на всех чипах). `set index red green blue ?-white value?` меняет цвет одного светодиода в буфере, `fill red green blue ?-white value?` - всех; каждая составляющая от 0 до 255. `count` возвращает число светодиодов, `show` передаёт буфер на ленту, `clear` гасит её. Пока кадр передаётся, скрипт ждёт, после этого буфер можно менять снова.

### Сенсорные входы

`touch` (`CONFIG_DGX_TCL_EXTRA_TOUCH`, ESP-IDF 5.5 и новее, чипы с ёмкостными входами) читает сенсорный вывод самого чипа.

```tcl
touch create key -pin 4
after 100
puts [key read]
key destroy
```

Объекты одного контроллера делят его непрерывное сканирование, и `read` возвращает последний отсчёт: на ESP32 и ESP32-P4 сглаженный фильтром драйвера, на ESP32-S2 и ESP32-S3 сырой. Порога касания в классе нет: скрипт запоминает значение без касания и сам решает, какое отклонение считать касанием.

### Счётчик импульсов

`pcnt` (`CONFIG_DGX_TCL_EXTRA_PCNT`). `pcnt create counter ?-low n? ?-high n? ?-accumulate bool? ?-filter ns?` создаёт счётчик с границами -30000 и 30000; при `-accumulate` (истина) значение продолжает расти за границами. Каналы добавляются, пока счётчик не запущен (до `start` или после `stop`), методом `channel -edge pin ?-level pin? ?-positive hold|increase|decrease? ?-negative ...? ?-level_high keep|inverse|hold? ?-level_low ...?`. `stop` останавливает счёт, `count` читает значение, `clear` обнуляет. Квадратурный энкодер подключается двумя каналами с противоположными действиями по фронтам и уровням.

### Импульсы RMT

`rmt_tx` (`CONFIG_DGX_TCL_EXTRA_RMT_TX`) передаёт последовательность импульсов. `rmt_tx create tx -pin 17 ?-resolution hz? ?-invert bool? ?-idle bool?` создаёт передатчик с разрешением 1 МГц по умолчанию. `send pulses ?-timeout ms?` принимает список пар «длительность в тактах, уровень 0 или 1», длительность 1-32767, ждёт конца передачи и возвращает число импульсов. Срок по умолчанию 1000 мс, -1 - без ограничения, 0 не допускается. `busy` сообщает, идёт ли передача.

`rmt_rx` (`CONFIG_DGX_TCL_EXTRA_RMT_RX`) принимает. `rmt_rx create rx -pin 16 ?-resolution hz? ?-invert bool? ?-symbols count?` (1 МГц и 256 символов по умолчанию). `receive ?-min_ns ns? ?-max_ns ns? ?-timeout ms?` ждёт законченную последовательность (не дольше 1000 мс по умолчанию, -1 - без ограничения) и возвращает такие же пары или пустой список по таймауту. Импульсы короче `-min_ns` (1000 нс) приёмник считает помехой. `busy` сообщает, идёт ли приём.

Сколько импульсов помещается. Символ RMT хранит два импульса, а в конце кадра приёмник пишет нулевую длительность, которая тоже занимает место. Поэтому `-symbols n` вмещает до 2n - 1 импульсов, а более длинная последовательность даёт `ESP_ERR_INVALID_SIZE`. На ESP32 и ESP32-S2 приёмник держит весь кадр в памяти RMT, и каждые 64 символа занимают память одного канала (каналов 8 на ESP32 и 4 на ESP32-S2): с `-symbols 64` остальные каналы остаются свободны. Более новые чипы принимают по очереди в две половины буфера, и им хватает одного блока при любом `-symbols`.

Конец кадра - пауза дольше `-max_ns` (20 мс). Её отсчитывает счётчик простоя приёмника, а он вмещает 65535 тактов на ESP32 и ESP32-S2 и 32767 на более новых чипах. При 20 мс это ограничивает разрешение примерно 3,2 МГц на ESP32 и ESP32-S2 и 1,6 МГц на остальных; выше нужно уменьшить `-max_ns`.

### MCPWM

`mcpwm` (`CONFIG_DGX_TCL_EXTRA_MCPWM`). `mcpwm create motor -pin 17 ?-pin_b 18? ?-group n? ?-frequency hz? ?-resolution hz? ?-center bool? ?-duty percent? ?-duty_b percent?` выделяет таймер и один или два выхода с общим периодом и отдельным заполнением. Частота по умолчанию 1000 Гц, частота счётчика 1 МГц, `-center` выбирает симметричный счёт вверх-вниз. После создания выходы держат ноль. `start` запускает генерацию, `stop` переводит оба выхода в низкий уровень, `duty percent ?-output a|b?` задаёт заполнение от 0 до 100. `frequency` возвращает частоту, вычисленную из частоты счётчика и периода, округлённого до целого числа тактов, поэтому она может немного отличаться от заданной. `running` сообщает, запущен ли таймер.

### TWAI (CAN)

`twai` (`CONFIG_DGX_TCL_EXTRA_TWAI`) - контроллер CAN 2.0 на классическом драйвере TWAI. На чипах с контроллером CAN FD, например ESP32-C5, класса нет. К линии контроллер подключается через CAN-трансивер.

`twai create can -tx 21 -rx 22 ?-port n? ?-baud rate? ?-mode normal|noack|listen?` с длинами очередей драйвера `-tx_queue` и `-rx_queue` (по 8 кадров). Скорости: 50000, 100000, 125000, 250000, 500000 (по умолчанию) и 1000000 бит/с. `start`, `stop` и `recover` управляют контроллером. `status` возвращает словарь с состоянием `state`, числом кадров в очередях `tx_pending` и `rx_pending` и счётчиками ошибок `tx_errors` и `rx_errors`. `send id data ?-extended bool? ?-remote bool? ?-dlc n? ?-timeout ms?` ставит кадр до 8 байт в очередь, ожидая места не дольше 1000 мс. `receive ?-timeout ms?` (0) возвращает словарь с `id`, `extended`, `remote`, `dlc` и `data` или пустое значение по таймауту. `destroy` ждёт начатого восстановления не больше 100 мс; если линия не даёт контроллеру восстановиться, он остаётся занятым до перезагрузки.

### Звук через I²S

`i2s_tx` (`CONFIG_DGX_TCL_EXTRA_I2S_TX`) выводит PCM в стандартном формате Philips I²S, 16 бит стерео; моно идёт в оба канала. На входе - 8 бит без знака или 16 бит со знаком в порядке little-endian, у стерео каналы чередуются.

```tcl
i2s_tx create sound -bclk 7 -ws 8 -dout 9 -rate 16000
sound write [binary format H* 0000ff7f0080] -bits 16 -channels 1
sound play &voice
sound destroy
```

Кроме выводов, конструктор принимает `-mclk` (-1, MCLK не выводится), `-port` (-1, первый свободный контроллер) и `-rate` (16000 Гц, от 8000 до 192000). `write data ?-bits 8|16? ?-channels 1|2?` играет байты из скрипта и возвращает число сыгранных входных кадров.

Длинный звук держать в памяти интерпретатора незачем, поэтому `play` играет ресурс прямо из flash. Программа вкладывает файл PCM в прошивку, описывает его статической структурой `dgx_tcl_pcm_t` (данные, размер, частота, разрядность, число каналов) и после инициализации Tcl регистрирует под именем: `dgx_tcl_extra_pcm_add(&tcl, "&voice", &descriptor)`. Структура и данные должны жить, пока жив интерпретатор и пока звук играет, а частота ресурса должна совпадать с частотой выхода.

`busy` сообщает, играет ли звук, `stop` прерывает его. Прерванные `write` и `play` завершаются ошибкой `ESP_ERR_INVALID_STATE`, так же как при `destroy` во время воспроизведения. `i2s_tx` и `pwm_audio` пользуются одной задачей звука, поэтому звуки разных объектов играют по очереди: `play` второго объекта ждёт конца первого. Второй `write` или `play` того же объекта, пока он играет, сразу даёт `ESP_ERR_INVALID_STATE`. Задача преобразует кадры блоками и возвращает управление скрипту, когда DMA доиграл последний.

### Звук через ШИМ

`pwm_audio` (`CONFIG_DGX_TCL_EXTRA_PWM_AUDIO`) играет те же ресурсы PCM без кодека: канал LEDC даёт восьмибитную ШИМ-несущую, а аппаратный таймер GPTimer меняет заполнение с частотой отсчётов. На выводе GPIO получается ШИМ, и для динамика нужны фильтр и усилитель.

```tcl
pwm_audio create audio -pin 6
audio play &voice -factor 4 -linear true
audio destroy
```

Конструктор принимает `-pin`, частоту несущей `-carrier` (250000 Гц), `-channel` и `-timer` (выбираются сами). `write data ?-rate hz? ?-bits 8|16? ?-channels 1|2? ?-factor n? ?-linear bool?` по умолчанию считает данные восьмибитным моно без знака на 8000 Гц и восьмикратно интерполирует их линейно; `play` берёт формат из ресурса и принимает те же `-factor` и `-linear`. Коэффициент от 1 до 8, а выходная частота отсчётов, входная частота × коэффициент, не больше 64000 Гц и не больше половины частоты несущей. Стерео смешивается в моно. Поэтому ресурс на 16000 Гц из примера I²S играется с `-factor 4`, а с восьмикратной интерполяцией он дал бы `ESP_ERR_INVALID_ARG`. Отсчёты идут через ограниченное кольцо во внутренней памяти; если оно опустело, воспроизведение кончается ошибкой `ESP_ERR_TIMEOUT`. `busy` и `stop` работают как у `i2s_tx`.

### Приём I²S

`i2s_rx` (`CONFIG_DGX_TCL_EXTRA_I2S_RX`) принимает звук, например с цифрового микрофона. `i2s_rx create mic -bclk 21 -ws 22 -din 16 ?-mclk pin? ?-port n? ?-rate hz? ?-bits 16|32? ?-slot stereo|left|right? ?-role master|slave?` настраивает стандартный формат Philips I²S (16 кГц, 16 бит стерео, master по умолчанию). Для микрофона с 24-битным значением в 32-битном слоте нужны `-bits 32` и его слот. `read frames ?-timeout ms?` (1000) возвращает целые кадры: знаковые отсчёты little-endian, у стерео чередующиеся. По таймауту возвращается то, что успело прийти; `-1` - ждать без ограничения, `0` возвращает пустое значение, не начиная приёма. `busy` сообщает, идёт ли приём, `stop` отменяет его. У каждого приёмника своя задача, поэтому приёмники не ждут ни друг друга, ни воспроизведения.

### Клавиатура USB HID

`usb_hid_keyboard` (`CONFIG_DGX_TCL_EXTRA_USB_HID`, чипы с USB OTG) делает чип USB-клавиатурой с boot-протоколом через стек TinyUSB. Вместе с набором нужна настройка `CONFIG_TINYUSB_HID_COUNT=1`. Объект клавиатуры может быть только один.

```tcl
usb_hid_keyboard create keyboard
keyboard tap 4
keyboard text "Hello\n"
keyboard destroy
```

`ready` сообщает, можно ли отправить отчёт. `report keys ?-modifiers mask? ?-timeout ms?` отправляет до шести кодов клавиш HID и маску модификаторов из спецификации USB HID. `tap key` нажимает и отпускает клавишу, `release` отправляет пустой отчёт, `text` печатает ASCII в американской раскладке. Срок ожидания по умолчанию 1000 мс, у `text` - 10000 мс на всю строку. Каждый символ - это два отчёта с интервалом опроса 10 мс, так что строке длиннее нескольких сотен символов нужен больший `-timeout`.

## Сеть

Сетевые классы работают поверх уже настроенного сетевого интерфейса: подключиться к Wi-Fi можно классом `wifi_station` или из программы. Операции, которые ждут сеть, выполняются в сетевых задачах компонента.

### Wi-Fi

`wifi_station` (`CONFIG_DGX_TCL_EXTRA_WIFI`, чипы с Wi-Fi) управляет станцией Wi-Fi. Объект может быть один, при `destroy` он освобождает драйвер.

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

`scan ?-hidden bool? ?-limit count?` возвращает плоский список по четыре элемента на сеть: SSID, RSSI в дБм, канал и тип защиты; по умолчанию до 64 сетей. `connect -ssid name ?-password text? ?-timeout ms?` (15000) ищет точки доступа сети на всех каналах, выбирает по уровню сигнала и ждёт адреса IPv4 по DHCP; если срок вышел, ошибка `ESP_ERR_TIMEOUT`. Перед повторным `connect` соединение нужно разорвать. `connected` проверяет, есть ли соединение и адрес, `ip` возвращает адрес, `reason` - код причины последнего отключения от точки доступа. Пароль хранит драйвер, в RAM.

Если программа уже создала стандартный интерфейс станции `WIFI_STA_DEF`, объект открывает его с `-attach true`. Тогда скрипту доступны сканирование и состояние (кроме `reason`, который здесь всегда 0), а соединением управляет программа; `connect` и `disconnect` работают только со своим интерфейсом. Кто и когда сканирует, программа и скрипт договариваются сами.

### HTTP-сервер

`http_server` (`CONFIG_DGX_TCL_EXTRA_HTTP_SERVER`) принимает запросы и отдаёт их скрипту, а маршрутизацию скрипт делает сам. Сервер обслуживает запросы по одному, в задаче `esp_http_server`.

```tcl
http_server create web -port 80
mdns create discovery -hostname dgx
discovery add_service _http 80
while {1} {
    set req [web wait]
    web respond [dict get $req id] -type text/plain -body {Hello from Tcl}
}
```

Опции: `-port` (80), наибольший размер тела `-max_body` (4096 байт), служебный порт UDP `-control_port` (32768) и срок, за который скрипт должен ответить, `-request_timeout` (10000 мс). `wait ?-timeout ms?` (по умолчанию -1, без ограничения) возвращает словарь запроса: идентификатор `id`, метод `method`, путь `path`, строку запроса `query` (в исходном URL-кодировании) и двоичное тело `body`; если к концу срока запросов нет - пустое значение. `respond id ?-status code? ?-type mime? ?-body data?` (200, `text/plain`) отвечает и ждёт конца отправки. Ответ на запрос с истёкшим сроком или на уже отвеченный даёт ошибку.

#### WebSocket

С `CONFIG_DGX_TCL_EXTRA_HTTP_WS` тот же сервер принимает соединения WebSocket по пути из `-ws_path`, например `-ws_path /ws`. Обычный GET этого пути без перехода на WebSocket получает 400. `ws_wait ?-timeout ms?` (0) возвращает словарь с событием `event` (`open`, `message` или `close`) и соединением `client`, а у сообщения ещё тип `type` (`text` или `binary`) и данные `data`. Сообщения, разбитые на части, собираются целиком, и `-max_body` ограничивает их размер, как и размер отправляемых. `ws_send client data ?-type text|binary?` отправляет сообщение одному соединению. Пока у сервера есть HTTP-запрос без ответа, даже ещё не полученный через `wait`, `ws_send` даёт `ESP_ERR_INVALID_STATE`. Текстовое сообщение с неверным UTF-8 закрывает своё соединение. Очередь событий ограничена `-ws_queue` (8); `ws_lost` считает события, потерянные из-за переполнения очереди или нехватки памяти, `ws_clients` перечисляет открытые соединения.

### mDNS

`mdns` (`CONFIG_DGX_TCL_EXTRA_MDNS`) публикует имя устройства и службы в локальной сети через компонент Espressif mDNS (пример выше, у HTTP-сервера). Ответчик один, и программа должна отдать его скрипту. `-hostname` задаётся без `.local`. `add_service service port ?-protocol tcp|udp?` и `remove_service service ?-protocol tcp|udp?` публикуют и снимают службы, например `_http`. `destroy` снимает службы и останавливает ответчик.

### Системные часы

`CONFIG_DGX_TCL_EXTRA_CLOCK` добавляет команду `clock` и класс `sntp`.

```tcl
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
sntp create ntp -server pool.ntp.org
ntp wait -timeout 20000
puts [clock format [clock seconds] -format {%Y-%m-%d %H:%M:%S}]
```

`clock seconds` возвращает секунды от начала 1970 года, в пределах 32-битных целых Tcl. `clock format seconds ?-format pattern? ?-gmt bool?` форматирует время функцией `strftime` ESP-IDF, с её форматами. `clock timezone zone` задаёт системный часовой пояс в формате POSIX TZ.

`sntp` запускает системный клиент SNTP с сервером `-server`. Клиент может быть один. `wait ?-timeout ms?` ждёт первой синхронизации, по умолчанию до 15000 мс, а `synced` после неё возвращает истину. `destroy` останавливает клиент, а системные часы идут дальше.

### HTTP-клиент

`http_client` (`CONFIG_DGX_TCL_EXTRA_HTTP_CLIENT`) делает запросы HTTP и HTTPS.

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

Опции: срок сетевых операций `-timeout` (10000 мс), наибольшие размеры тела `-max_body` (16384 байта) и заголовков ответа `-max_headers` (4096 байт), сертификат удостоверяющего центра `-ca` в PEM. HTTPS проверяет сертификат сервера по `-ca` или, если он включён, по набору сертификатов ESP. Для TLS часы должны быть уже установлены, иначе срок действия сертификата проверить нечем.

`request method url ?-body bytes? ?-headers list?` поддерживает `get`, `post`, `put`, `delete`, `head`, `patch` и `options`. Заголовки - список пар «имя значение», длина берётся из размера тела. Результат - словарь с кодом `status`, заголовками ответа `headers` (байты как есть, каждая строка с CRLF, повторяющиеся имена сохраняются) и телом `body`. Перенаправления и коды ошибок HTTP возвращаются скрипту, сам клиент по ним не ходит. Тело может прийти с длиной, частями (chunked) или до закрытия соединения. Ответ больше ограничения даёт `ESP_ERR_INVALID_SIZE`.

### MQTT

`mqtt_client` (`CONFIG_DGX_TCL_EXTRA_MQTT`) - клиент MQTT 3.1.1 на ESP-MQTT. В ESP-IDF 5 библиотека входит в SDK, в ESP-IDF 6 подключается компонент `espressif/mqtt`.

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

Опции: `-uri` (`mqtt://` или `mqtts://`), `-client_id`, `-username`, `-password`, сертификат удостоверяющего центра `-ca` в PEM, `-keepalive` (60 секунд), `-reconnect` (истина), наибольший размер сообщения `-max_message` (16384 байта на тему и тело вместе), длина очереди событий `-queue` (8) и `-notify` (ложь). С `mqtts://` сертификат брокера проверяется по `-ca` или набору сертификатов ESP, и, как у HTTPS, часы должны быть установлены.

`connect ?-timeout ms?` (15000) ждёт подключения к брокеру, `connected` возвращает его состояние, `disconnect` останавливает задачу MQTT. С `-reconnect false` после потери соединения `connect` даёт `ESP_ERR_INVALID_STATE`, пока не вызван `disconnect`. При автоматическом переподключении сессия начинается чистой, поэтому после события `connected` подписки нужно оформить заново. `subscribe topic ?-qos 0|1|2?`, `unsubscribe topic` и `publish topic payload ?-qos 0|1|2? ?-retain bool?` возвращают идентификатор пакета (у публикации с QoS 0 он 0).

`wait ?-timeout ms?` (0) возвращает словарь очередного события или пустое значение по таймауту. У каждого события есть `type` и `id`:

- `message` - пришло сообщение: `topic`, двоичное `payload`, `qos`, `retain`, `dup`. Части сообщения собираются до доставки целиком.
- `connected` - соединение установлено, `session_present`.
- `subscribed` - подписка принята, `qos`, выданный брокером (128 - отказ).
- `published` - публикация с QoS 1 или 2 подтверждена; `unsubscribed` - подписка отменена.
- `deleted` - сообщение с QoS 1 или 2 удалено из очереди отправки без подтверждения.
- `disconnected` - соединение потеряно.
- `error` - ошибка, с полями `error_type`, `reason`, `tls_error` и `socket_error`.

`lost` возвращает число потерянных событий: слишком больших или незаконченных сообщений и событий, не поместившихся в очередь. С `-notify true` наследник получает вызов `on_event type` и забирает событие через `my wait`. Если переполнилось кольцо сообщений, теряется уведомление, а событие остаётся в очереди.

### TCP и UDP

`tcp_socket` (`CONFIG_DGX_TCL_EXTRA_TCP_SOCKET`). `tcp_socket create sock ?-family ipv4|ipv6?` создаёт сокет. `connect host port ?-timeout ms?` разрешает имя и подключается, не дольше 15000 мс по умолчанию; срок здесь обязателен, `0` и `-1` не допускаются. `listen ?-address address? ?-port port? ?-backlog n?` привязывает адрес и слушает порт (0 - любой свободный), а `accept client ?-timeout ms?` создаёт объект `client` для принятого соединения; срок по умолчанию 0, и если соединения нет, `accept` даёт `ESP_ERR_TIMEOUT`. `local` и `peer` возвращают словари с адресом и портом. `read count` (срок 0) и `write data` (1000 мс) передают байты и по таймауту возвращают то, что успели. `eof` сообщает, что собеседник закрыл свою сторону, `close` освобождает дескриптор, после чего можно подключиться снова.

`udp_socket` (`CONFIG_DGX_TCL_EXTRA_UDP_SOCKET`). `udp_socket create sock ?-family ipv4|ipv6? ?-address address? ?-port port? ?-broadcast bool?` сразу привязывает сокет к адресу; `local` возвращает адрес и порт. `send host port data ?-timeout ms?` (1000) отправляет одну датаграмму и возвращает её размер. `receive ?-max_size n? ?-timeout ms?` (2048 байт, срок 0) возвращает словарь с адресом, портом и данными; у пустой датаграммы данные пустые, а по таймауту пусто всё значение. Датаграмма больше `-max_size` даёт `ESP_ERR_INVALID_SIZE`.

### Клиент WebSocket

`websocket_client` (`CONFIG_DGX_TCL_EXTRA_WEBSOCKET_CLIENT`). `websocket_client create ws -uri ws://host/path ?-ca pem? ?-max_message bytes? ?-queue n? ?-timeout ms?` создаёт клиент с очередью на 8 событий и сообщениями до 4096 байт. Для `wss://` нужен `-ca` или набор сертификатов ESP-IDF. `-timeout` (10000 мс) ограничивает отдельно соединение и рукопожатие, поэтому `connect` может занять до двух сроков, а также каждую отправку. `connect` подключается, `connected` сообщает состояние, `disconnect` закрывает соединение, после закрытия можно снова вызвать `connect`. `send data ?-type text|binary?` отправляет сообщение целиком. Приём идёт в отдельной задаче, которая собирает части сообщений и отвечает на ping. `wait ?-timeout ms?` (0) возвращает словарь, где `event` - `open`, `close`, `message` (с `type`, `text` или `binary`, и `data`) или `error` (с `code`). `lost` считает потерянные события.

### Клиент Modbus TCP

`modbus_tcp_client` (`CONFIG_DGX_TCL_EXTRA_MODBUS_TCP`) - клиент (master) Modbus TCP. `modbus_tcp_client create plc ?-family ipv4|ipv6?` создаёт его без подключения. `connect host ?-port 502? ?-timeout ms?` разрешает имя и подключается; срок (5000 мс) ограничивает подключение, а не разрешение имени, `close` закрывает соединение, `connected` сообщает о нём.

```tcl
modbus_tcp_client create plc
plc connect 192.168.1.20
set levels [plc read_holding_registers 1 0 4]
plc write_coil 1 8 true
plc destroy
```

Запросы те же, что у `modbus_rtu_client`, с теми же пределами, результатами и ошибками. Идентификатор устройства - от 0 до 255: шлюз по нему передаёт запрос устройству на последовательной линии, а сервер, к которому обращаются напрямую, обычно принимает 1 или 255. По TCP отвечают на каждый запрос, на адрес 0 тоже. Номер транзакции здесь есть, поэтому ответ, опоздавший к своему запросу, узнаётся и выбрасывается. Если сервер закрыл соединение, запрос завершается ошибкой `ESP_ERR_INVALID_STATE` (`ESP_FAIL` при сбросе соединения или другой ошибке сокета), а `connected` возвращает ложь; дальше снова нужен `connect`. Запрос, у которого срок истёк посреди отправки, тоже закрывает соединение.

## Bluetooth LE

Оба класса работают на стеке NimBLE, и им нужны `CONFIG_BT_ENABLED` и `CONFIG_BT_NIMBLE_ENABLED`; их настройки появляются в меню, когда эти включены. Стек на чипе один, и владеет им один объект: сервер или клиент. Нового владельца можно создать, когда старый удалён и стек остановлен; это удаление доделывает в фоне. Стек останавливается только после синхронизации с контроллером; остановка, совпавшая с моментом, когда контроллер просит сброса, всё же может уронить задачу хоста, и предотвратить это мог бы только NimBLE.

`start` сервера и первым `scan` или `connect` клиента нужен запас внутренней памяти. Если её не хватает, инициализация контроллера Bluetooth и NimBLE в ESP-IDF 5.5 и 6.1 может остановить чип вместо того, чтобы вернуть ошибку.

### Сервер GATT

`ble_server`, `ble_service` и `ble_characteristic` (`CONFIG_DGX_TCL_EXTRA_BLE_GATT`, чипы с BLE) делают сервер GATT, к которому подключаются телефон или компьютер.

```tcl
ble_server create radio -device_name DGX
ble_service create service -server radio -uuid 12345678-1234-5678-1234-56789abcdef0
ble_characteristic create value -service service \
    -uuid 12345678-1234-5678-1234-56789abcdef1 -notify true -max_size 3
value set [binary format H* ff0000]
radio start
```

Сервисы и характеристики регистрируются при запуске, поэтому создаются до `start`, а чтобы добавить новые, сервер нужно остановить. `start ?-timeout ms?` (5000) ждёт начала объявлений или подключения клиента, `stop` останавливает стек, `advertising` и `connected` возвращают состояние. После отключения клиента объявления начинаются снова.

Характеристика доступна на чтение (`-read`, истина) и на запись (`-write`, истина); одно из двух можно выключить. `-write` разрешает запись и с подтверждением, и без. `-notify` требует `-read`, `-events` требует `-write`. Размер значения `-max_size` - от 1 до 512 байт (512), начальное значение задаёт `-value`. `get` и `set` читают и заменяют байты, `notify` отправляет уведомление подписанным клиентам. С `-events true` наследник получает вызов `on_write count` после записи клиентом и читает значение через `my get`. Чтение и запись идут с обычными правами GATT, без шифрования.

### Клиент GATT

`ble_client` (`CONFIG_DGX_TCL_EXTRA_BLE_CLIENT`, чипы с BLE) находит устройство по его объявлениям, подключается к его серверу GATT, читает и пишет характеристики и получает уведомления: датчик, мультиметр, другую плату с `ble_server`. Пример читает мультиметр с Bluetooth, который объявляет себя как `BDM` и шлёт отсчёты уведомлениями характеристики `0xfff4`:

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

`scan ?-duration ms? ?-name text? ?-service uuid? ?-limit n? ?-active bool?` слушает объявления `-duration` мс (3000, от 100 до 60000) и возвращает плоский список по пять элементов на устройство: адрес, его тип (`public` или `random`), RSSI в дБм, имя и список объявленных UUID сервисов. `-name` оставляет устройства ровно с таким именем, `-service` - объявляющие этот сервис, а сканирование кончается раньше, как только подошли `-limit` устройств (32, не больше 64). `-active` (истина) запрашивает у устройств ответ на сканирование, куда многие кладут имя.

`connect address ?-type public|random? ?-timeout ms? ?-mtu n?` подключается (10000 мс по умолчанию, `-1` - без ограничения), просит MTU в `-mtu` байт (247, от 23 до 517) и до возврата находит все сервисы, характеристики и их дескрипторы конфигурации клиента. После этого `characteristics` возвращает плоский список по три элемента на характеристику: UUID сервиса, UUID характеристики и список её свойств (`read`, `write`, `write_no_response`, `notify`, `indicate` и другие). `mtu` возвращает договорённый MTU. `disconnect ?-timeout ms?` (2000) разрывает соединение, `connected` сообщает, есть ли оно. Соединение у клиента одно, и, пока оно есть, сканировать нельзя. Между двумя платами ESP32 примерно одна попытка из восьми не подключилась за срок, хотя сервер объявлял себя, а следующая подключилась; скрипт, которому надо подключиться, пробует снова.

Характеристика задаётся UUID своего сервиса и своим, текстом: `0xfff0` или `fff0` для 16 бит, `6e400001-b5a3-f393-e0a9-e50e24dcca9e` для 128. `read service characteristic` возвращает её значение байтами, до `-max_value` байт конструктора (512). `write service characteristic data ?-response bool?` пишет с подтверждением (истина) или без; значение длиннее, чем позволяет MTU, пишется частями, а без подтверждения так нельзя. `subscribe service characteristic ?-indicate bool?` включает уведомления или индикации записью в дескриптор конфигурации клиента, `unsubscribe` выключает их. Каждый из этих методов принимает `-timeout ms` (5000). Запись, брошенная по сроку, не отменяется: сервер может получить её и позже. Характеристика, которой у сервера нет, даёт `ESP_ERR_NOT_FOUND`, а характеристика без нужного свойства - `ESP_ERR_NOT_SUPPORTED`.

Уведомления и конец соединения приходят событиями. `wait ?-timeout ms?` (0) возвращает очередное событие словарём или пустое значение по таймауту: `type notification` с `service`, `characteristic`, `data` и `indication` или `type disconnected` с кодом HCI `reason`. Очередь вмещает `-queue` событий (16); `lost` считает события, потерянные из-за полной очереди, нехватки памяти или значения больше `-max_value`. С `-notify true` наследник получает вызов `on_event type` и забирает событие через `my wait`.

## Примеры

[Уроки для ESP32-S3 N16R8](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/README-ru.md) идут от простого к сложному: вывод в порт, сведения о чипе, RGB-светодиод и радуга, кнопка BOOT, сенсорный вход, PSRAM, NVS, ШИМ, потенциометр, сервопривод, звук через I²S и через ШИМ, поиск сетей Wi-Fi, веб-страница, часы по NTP, USB-клавиатура и цвет светодиода по BLE. [Уроки с экраном](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial_screen/README-ru.md) рисуют анимацию и стрелочные часы на круглом дисплее; им нужен ESP-IDF 5.5 или новее.
