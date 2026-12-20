adc create knob -pin 5 -atten 12
# Set the pulse limits to suit the specific servo.
servo create arm -pin 7 -min_us 1000 -max_us 2000
while {1} {
    set angle [expr {[knob read] * 180.0 / 4095}]
    arm angle $angle
    puts [format "Angle %.1f degrees" $angle]
    after 50
}
