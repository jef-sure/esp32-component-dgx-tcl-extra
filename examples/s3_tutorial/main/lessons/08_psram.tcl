set size [expr {4 * 1024 * 1024}]
if {[catch {buffer create internal -size $size -memory internal}]} {
    puts "Not enough internal RAM for 4 MiB"
} else {
    puts "4 MiB of internal RAM allocated"
    internal destroy
}
buffer create external -size $size -memory psram
try {
    set values {}
    for {set i 0} {$i < 256} {incr i} {lappend values $i}
    set pattern [binary format c* $values]
    set start [uptime]
    external fill $pattern
    set checksum [external sum]
    puts [format "Filled and summed %d bytes in %d ms" $size [uptime since $start]]
    puts [format "Checksum: %u" $checksum]
    if {$checksum != 534773760} {error "unexpected checksum"}
    puts "Free PSRAM: [dict get [esp info] psram_free] bytes"
} finally {
    external destroy
}
puts "Free PSRAM after release: [dict get [esp info] psram_free] bytes"
