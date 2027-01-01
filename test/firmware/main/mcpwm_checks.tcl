check_invalid [catch {mcpwm create bad_mcpwm -pin -1} message options] $options
check_invalid [catch {mcpwm create bad_mcpwm} message options] $options
check_invalid [catch {mcpwm create bad_mcpwm -pin 17 -pin_b 17} message options] $options
check_invalid [catch {mcpwm create bad_mcpwm -pin 17 -frequency 0} message options] $options
foreach center {0 1} {
    mcpwm create motor -pin 17 -pin_b 18 -frequency 1000 -duty 25 -duty_b 75 -options -center $center
    try {
        if {[motor frequency] != 1000 || [motor running]} {error "MCPWM initial state"}
        motor start
        if {![motor running]} {error "MCPWM start"}
        motor duty 0
        motor duty 100 -output b
        motor duty 45
        motor duty 55 -output b
        check_invalid [catch {motor duty 101} message options] $options
        motor stop
        if {[motor running]} {error "MCPWM stop"}
        motor start
        motor stop
    } finally {motor destroy}
}
mcpwm create motor -pin 17
check_invalid [catch {motor duty 50 -output b} message options] $options
motor destroy
puts "MCPWM timer, paired outputs, duty, stop and reopen checks passed"
