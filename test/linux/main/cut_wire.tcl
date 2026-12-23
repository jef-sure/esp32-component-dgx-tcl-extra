# UART 1 loses its other end after the first byte; UART 2 has one that never reads.
uart create line -port 1 -tx 1 -rx 2
line write x
if {[line read 1 -timeout 2000] ne "x"} {error "no echo"}
after 300
if {[line write hello] != 5 || [line read 1 -timeout 50] ne {} || [line available] != 0} {error "a cut wire"}
line destroy

uart create deaf -port 2 -tx 1 -rx 2
set data [string repeat x 1000]
for {set i 0} {$i < 100} {incr i} {
    if {[deaf write $data -timeout -1] != 1000} {error "write to a deaf end"}
}
deaf destroy
puts "CUT WIRE DONE"
