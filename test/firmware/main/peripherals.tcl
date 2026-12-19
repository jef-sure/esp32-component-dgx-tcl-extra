# The constructors must reject invalid parameters without taking resources.
# The script does not use any pins of the board.
proc check_invalid {status options} {
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_INVALID_ARG}} {
        error "expected ESP_ERR_INVALID_ARG, got $status $options"
    }
}
check_invalid [catch {adc create bad_adc -pin -1} message options] $options
# A failed constructor must leave the name available for a second attempt.
check_invalid [catch {adc create bad_adc -pin -1} message options] $options
check_invalid [catch {pwm create bad_pwm -pin -1} message options] $options
check_invalid [catch {i2c_bus create bad_i2c -sda -1 -scl -1} message options] $options
check_invalid [catch {spi_bus create bad_spi -host 1} message options] $options
check_invalid [catch {uart create bad_uart -port -1} message options] $options
puts "Peripheral constructor checks passed"
