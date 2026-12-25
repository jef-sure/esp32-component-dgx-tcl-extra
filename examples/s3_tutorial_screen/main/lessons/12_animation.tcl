# Balls with a glossy radial gradient fly inside the round screen, fall
# under gravity and bounce off its edge. Each frame is drawn in a screen in
# memory and laid on the display whole, so nothing flickers. The number of
# frames drawn in the last second is shown at the bottom.
lassign [dgx size &screen] width height
set cx [expr {$width / 2.0}]
set cy [expr {$height / 2.0}]
set edge [expr {min($cx, $cy) - 2}]
set frame [dgx vscreen new $width $height]
set paper 0x081020

# x y vx vy radius colour shade
set balls {
    {130 120 3.1 -1.0 26 0xff6040 0x601000}
    {220 150 -2.4 1.7 20 0x40c0ff 0x002050}
    {180 230 1.6 2.6 32 0xffd040 0x604000}
    {120 210 -1.9 -2.2 16 0x60ff80 0x005020}
    {240 220 2.3 -2.9 22 0xd070ff 0x300050}
}
set gravity 0.12

set frames 0
set fps 0
set second [clock seconds]
while {1} {
    after next 16
    dgx fill $frame 0x000000
    dgx ellipse $frame $cx $cy $edge $edge $paper -fill -soft
    set moved {}
    foreach ball $balls {
        lassign $ball x y vx vy r color shade
        set vy [expr {$vy + $gravity}]
        set x [expr {$x + $vx}]
        set y [expr {$y + $vy}]
        # Off the edge: reflect the velocity about the radius and put the ball back inside.
        set dx [expr {$x - $cx}]
        set dy [expr {$y - $cy}]
        set d [expr {hypot($dx, $dy)}]
        if {$d + $r > $edge} {
            set nx [expr {$dx / $d}]
            set ny [expr {$dy / $d}]
            set along [expr {$vx * $nx + $vy * $ny}]
            if {$along > 0} {
                set vx [expr {$vx - 2 * $along * $nx}]
                set vy [expr {$vy - 2 * $along * $ny}]
            }
            set x [expr {$cx + $nx * ($edge - $r)}]
            set y [expr {$cy + $ny * ($edge - $r)}]
        }
        # The light falls from the upper left: the colour there, the shade towards the far side.
        dgx ellipse $frame $x $y $r $r $color -fill -soft \
            -radial [list [expr {$x - $r / 3.0}] [expr {$y - $r / 3.0}] [expr {$x + $r}] $y $shade]
        lappend moved [list $x $y $vx $vy $r $color $shade]
    }
    set balls $moved
    incr frames
    if {[clock seconds] != $second} {
        set second [clock seconds]
        set fps $frames
        set frames 0
    }
    dgx text draw $frame [expr {int($cx)}] [expr {int($cy + $edge - 30)}] "$fps fps" -font &font -color 0xa0a8c0 -align center
    dgx vscreen copy $frame &screen
}
