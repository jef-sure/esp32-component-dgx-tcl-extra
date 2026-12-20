nvs create storage -namespace tcl_examples
led_strip create rgb -pin 48
gpio mode 0 pullup
set colors {{24 0 0} {0 24 0} {0 0 24} {20 10 0} {0 0 0}}
set index [storage get_int color]
if {$index < 0 || $index >= [llength $colors]} {set index 0}
set count [expr {[storage get_int starts] + 1}]
storage set_int starts $count
storage commit
puts "Power-up $count; saved color $index"
while {1} {
    lassign [lindex $colors $index] r g b
    rgb fill $r $g $b
    rgb show
    gpio wait 0 falling
    after 30
    if {![gpio get 0]} {
        set index [expr {($index + 1) % [llength $colors]}]
        storage set_int color $index
        storage commit
        puts "Saved color $index"
        while {![gpio get 0]} {after 10}
    }
}
