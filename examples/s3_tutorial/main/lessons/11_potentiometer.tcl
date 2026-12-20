adc create knob -pin 5 -atten 12
led_strip create rgb -pin 48
while {1} {
    set value [knob read]
    set red [expr {int($value * 24.0 / 4095)}]
    rgb fill $red 0 [expr {24 - $red}]
    rgb show
    puts "ADC: $value"
    after 100
}
