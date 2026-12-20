# UART: GPIO27 -> GPIO14; SPI: GPIO23 -> GPIO19; PWM: GPIO25 -> GPIO26.
# I2C: GPIO21 <-> GPIO32 (SDA), GPIO22 <-> GPIO33 (SCL).
puts "DGX Tcl Extra hardware loopback test"
report UART [catch {test_uart 27 14} message] $message
report SPI [catch {test_spi 23 19 18} message] $message
report I2C [catch {test_i2c 21 22 32 33} message] $message
report PWM [catch {test_pwm 25 26} message] $message
report Servo [catch {test_servo 25 26} message] $message
if {$failures} {
    error "$failures loopback test sets failed"
}
puts "ALL LOOPBACK TESTS PASSED"
