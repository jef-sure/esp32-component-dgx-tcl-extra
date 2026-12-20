pwm create lamp -pin 6 -frequency 5000 -resolution 8
while {1} {
    for {set i 0} {$i <= 100} {incr i} {
        lamp duty [expr {$i * $i / 100.0}]
        after 15
    }
    for {set i 100} {$i >= 0} {incr i -1} {
        lamp duty [expr {$i * $i / 100.0}]
        after 15
    }
    after 250
}
