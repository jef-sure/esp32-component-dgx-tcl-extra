set board [esp info]
set rev [dict get $board revision]
puts [format "Chip: %s rev %d.%d (%d cores, %d MHz)" [dict get $board chip] [expr {$rev / 100}] [expr {$rev % 100}] [dict get $board cores] [dict get $board cpu_mhz]]
puts [format "Flash: %d MiB" [expr {[dict get $board flash_bytes] / 1048576}]]
puts [format "Internal heap: %d KiB free of %d KiB" [expr {[dict get $board heap_internal_free] / 1024}] [expr {[dict get $board heap_internal_total] / 1024}]]
puts [format "PSRAM: %d KiB free, %d MiB installed" [expr {[dict get $board psram_free] / 1024}] [expr {[dict get $board psram_bytes] / 1048576}]]
puts "MAC: [dict get $board mac]"
