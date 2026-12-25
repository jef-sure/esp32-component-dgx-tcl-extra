# A round dial with hour, minute and second hands. The network and the time
# come from board-setup: on first power-up it shows a QR code for the phone
# app ESP BLE Provisioning, which gives the board a Wi-Fi network; after that
# the clock sets itself from a time server and keeps going without a network.
# Set the time zone of the place below (POSIX TZ).
clock timezone CET-1CEST,M3.5.0,M10.5.0/3

lassign [dgx size &screen] width height
set cx [expr {$width / 2.0}]
set cy [expr {$height / 2.0}]
set face [expr {min($cx, $cy) - 4}]
set frame [dgx vscreen new $width $height]
set pi 3.14159265358979

# A hand of length len (a fraction of the face) at angle turns of a full circle.
proc hand {turns len width color} {
    global frame cx cy face pi
    set a [expr {2 * $pi * $turns}]
    set x [expr {$cx + sin($a) * $face * $len}]
    set y [expr {$cy - cos($a) * $face * $len}]
    set tx [expr {$cx - sin($a) * $face * 0.12}]
    set ty [expr {$cy + cos($a) * $face * 0.12}]
    dgx polyline $frame [list $tx $ty $x $y] $color -width $width -soft
}

proc dial {} {
    global frame cx cy face pi
    dgx fill $frame 0x000000
    dgx ellipse $frame $cx $cy $face $face 0x182438 -fill -soft \
        -radial [list $cx [expr {$cy - $face / 2}] $cx [expr {$cy + $face}] 0x05080f]
    for {set i 0} {$i < 60} {incr i} {
        set a [expr {2 * $pi * $i / 60.0}]
        set outer [expr {$face - 6}]
        set inner [expr {$i % 5 ? $face - 14 : $face - 30}]
        set w [expr {$i % 5 ? 2 : 6}]
        dgx polyline $frame [list [expr {$cx + sin($a) * $inner}] [expr {$cy - cos($a) * $inner}] \
            [expr {$cx + sin($a) * $outer}] [expr {$cy - cos($a) * $outer}]] 0xc8d0e0 -width $w -soft
    }
}

while {![board_setup has_time]} {
    dial
    dgx text draw $frame [expr {int($cx)}] [expr {int($cy)}] "waiting for the time" -font &font -color 0xa0a8c0 -align center
    dgx vscreen copy $frame &screen
    after 500
}

set shown -1
while {1} {
    after 50
    set now [clock seconds]
    if {$now == $shown} continue
    set shown $now
    lassign [clock format $now -format {%H %M %S %d.%m}] h m s date
    scan "$h $m $s" {%d %d %d} h m s
    dial
    dgx text draw $frame [expr {int($cx)}] [expr {int($cy + $face * 0.42)}] $date -font &font -color 0x8090b0 -align center
    hand [expr {($h % 12 + $m / 60.0) / 12.0}] 0.52 10 0xf0f0f0
    hand [expr {($m + $s / 60.0) / 60.0}] 0.78 6 0xf0f0f0
    hand [expr {$s / 60.0}] 0.86 2 0xff5030
    dgx ellipse $frame $cx $cy 7 7 0xff5030 -fill -soft
    dgx vscreen copy $frame &screen
}
