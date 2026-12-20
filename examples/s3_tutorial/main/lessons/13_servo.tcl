adc create knob -pin 5 -atten 12
pwm create servo -pin 7 -frequency 50 -resolution 14
# Set the pulse limits to suit the specific servo.
set min_us 1000
set max_us 2000
while {1} {
    set angle [expr {[knob read] * 180.0 / 4095}]
    set pulse [expr {$min_us + ($max_us - $min_us) * $angle / 180.0}]
    servo duty [expr {$pulse / 200.0}]
    puts [format "Angle %.1f degrees, pulse %.0f us" $angle $pulse]
    after 50
}
