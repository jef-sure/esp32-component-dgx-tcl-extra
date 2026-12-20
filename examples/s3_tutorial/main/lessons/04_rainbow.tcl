# Three phase-shifted cosine curves give a continuously changing hue.
proc hue_rgb {angle brightness} {
    set phase [expr {$angle * 0.017453293}]
    set r [expr {int($brightness * (1.0 + cos($phase)) / 2.0)}]
    set g [expr {int($brightness * (1.0 + cos($phase - 2.0943951)) / 2.0)}]
    set b [expr {int($brightness * (1.0 + cos($phase - 4.1887902)) / 2.0)}]
    return [list $r $g $b]
}
led_strip create rgb -pin 48
while {1} {
    for {set angle 0} {$angle < 360} {incr angle 2} {
        lassign [hue_rgb $angle 28] r g b
        rgb set 0 $r $g $b
        rgb show
        after 20
    }
}
