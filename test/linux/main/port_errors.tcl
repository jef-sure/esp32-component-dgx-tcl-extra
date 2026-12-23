# UART 1 names a port that is not there, UART 2 a file that is not a port.
foreach {port code} {1 ESP_ERR_NOT_FOUND 2 ESP_ERR_INVALID_ARG 1 ESP_ERR_NOT_FOUND} {
    if {![catch {uart create line -port $port -tx 1 -rx 2} message options]} {error "UART $port opened"}
    if {[lrange [dict get $options -errorcode] 0 1] ne [list ESP_ERR $code]} {error "UART $port: $options"}
}
puts "PORT ERRORS DONE"
