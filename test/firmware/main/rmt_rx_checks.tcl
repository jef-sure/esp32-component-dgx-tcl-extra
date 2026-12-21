check_invalid [catch {rmt_rx create invalid_rx -pin -1} message options] $options
check_invalid [catch {rmt_rx create invalid_rx} message options] $options
rmt_rx create pulse_input -pin 16
try {
    check_invalid [catch {pulse_input receive -min_ns 1000 -max_ns 500} message options] $options
    set captured [pulse_input receive -timeout 0]
    if {[llength $captured] % 2 || [pulse_input busy]} {error "RMT RX empty receive"}
} finally {pulse_input destroy}
rmt_rx create pulse_input -pin 16
after 5 {pulse_input destroy}
catch {pulse_input receive -timeout -1}
rmt_rx create pulse_input -pin 16
pulse_input destroy
puts "RMT RX validation, timeout and reopen checks passed"
