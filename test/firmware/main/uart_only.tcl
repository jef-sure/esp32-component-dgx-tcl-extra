puts "DGX Tcl UART loopback: TX GPIO17 -> RX GPIO16"
if {[catch {test_uart 17 16} message options]} {
    puts "FAIL UART: $message"
    return -options $options $message
}
puts "PASS UART"
puts "ALL UART LOOPBACK TESTS PASSED"
