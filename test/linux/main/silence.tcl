# What the peripherals answer with nothing connected to them.
proc check_error {name status options} {
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne [list ESP_ERR $name]} {
        error "expected $name, got $status $options"
    }
}
adc create input -pin 3
if {[input read] != 0 || [input millivolts] != 0} {error "ADC"}
input destroy
pwm create light -pin 4 -frequency 5000 -duty 25
light duty 50
if {[light frequency] != 5000} {error "PWM frequency"}
light stop
light destroy

i2c_bus create wires -sda 21 -scl 22
if {[wires probe 0x40]} {error "an answer on the I2C bus"}
i2c_device create sensor -bus wires -address 0x40
if {![catch {sensor read 2}] || ![catch {sensor write a}]} {error "I2C transfer"}
sensor destroy
wires destroy
spi_bus create spi_wires -mosi 23 -miso 19 -sclk 18
spi_device create chip -bus spi_wires -cs 5
chip write abc
binary scan [chip transfer abc] H* received
if {$received ne "000000" || [string length [chip read 5]] != 5} {error "SPI"}
chip destroy
spi_wires destroy

led_strip create strip -pin 16 -count 8
strip fill 10 20 30
strip set 7 255 0 0
strip show
strip clear
if {[strip count] != 8 || ![catch {strip set 8 0 0 0}]} {error "LED strip"}
strip destroy
touch create pad -pin 4
if {[pad read] != [pad read]} {error "touch"}
pad destroy
pcnt create counter
counter channel -edge 21
counter start
after 20
if {[counter count] != 0} {error "pulses"}
counter destroy

rmt_tx create pulses -pin 17
set begun [uptime]
pulses send {20000 1 20000 0}
if {[uptime since $begun] < 35} {error "the time of the pulses"}
pulses destroy
rmt_rx create infrared -pin 16
set begun [uptime]
if {[infrared receive -timeout 50] ne {} || [uptime since $begun] < 45} {error "RMT receive"}
infrared destroy

twai create can -tx 21 -rx 18
can start
if {[can receive -timeout 20] ne {}} {error "a CAN frame"}
can stop
can destroy
usb_hid_keyboard create keyboard
if {[keyboard ready]} {error "a USB host"}
check_error ESP_ERR_TIMEOUT [catch {keyboard tap 4 -timeout 50} message options] $options
keyboard destroy

for {set i 0} {[catch {ble_client create radio}]} {incr i} {
    if {$i == 100} {error "the BLE host is not released"}
    after 20
}
set begun [uptime]
if {[radio scan -duration 200] ne {} || [uptime since $begun] < 190} {error "BLE scan"}
check_error ESP_ERR_TIMEOUT [catch {radio connect 00:11:22:33:44:55 -timeout 100} message options] $options
if {[radio connected] || [radio scan -duration 100] ne {}} {error "BLE after a connect"}
radio destroy
puts "SILENCE DONE"
