# One wire, GPIO17 -> GPIO16. GPIO18 is the SPI clock output.
puts "DGX Tcl Extra GPIO16/17 loopback test"
test_gpio_pair
if {[fixture wire 18 19]} {
    report I2C [catch {test_i2c 16 18 17 19} message] $message
} else {
    puts "SKIP I2C: GPIO18 and GPIO19 are not connected"
}
if {$failures} {
    error "$failures loopback test sets failed"
}
puts "ALL GPIO PAIR TESTS PASSED"
