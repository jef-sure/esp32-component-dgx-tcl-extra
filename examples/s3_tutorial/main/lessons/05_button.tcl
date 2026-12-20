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
