led_strip create rgb -pin 48
set colors {{24 0 0} {24 16 0} {0 24 0} {0 12 24} {0 0 24} {0 0 0}}
while {1} {
    foreach color $colors {
        lassign $color r g b
        rgb set 0 $r $g $b
        rgb show
        after 400
    }
}
