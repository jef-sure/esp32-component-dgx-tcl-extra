# One wire, GPIO17 -> GPIO16. GPIO18 is the SPI clock output.
puts "DGX Tcl Extra GPIO16/17 loopback test"
report UART [catch {test_uart 17 16} message] $message
report SPI [catch {test_spi 17 16 18} message] $message
report PWM [catch {test_pwm 17 16} message] $message
report Servo [catch {test_servo 17 16} message] $message
if {$failures} {
    error "$failures loopback test sets failed"
}
puts "ALL GPIO PAIR TESTS PASSED"
