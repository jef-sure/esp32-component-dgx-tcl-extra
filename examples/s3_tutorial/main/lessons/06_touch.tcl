touch create sensor -pin 4
led_strip create rgb -pin 48
puts "Leave the touch wire untouched for calibration"
after 250
set total 0
for {set i 0} {$i < 16} {incr i} {
    incr total [sensor read]
    after 20
}
set baseline [expr {$total / 16}]
set threshold [expr {$baseline * 1.2}]
puts "Baseline: $baseline"
set previous -1
while {1} {
    set value [sensor read]
    set touched [expr {$value > $threshold}]
    if {$touched != $previous} {
        if {$touched} {rgb fill 0 24 0} else {rgb fill 0 0 0}
        rgb show
        set previous $touched
    }
    puts "Touch: $value"
    after 100
}
