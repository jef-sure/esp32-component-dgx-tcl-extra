check_invalid [catch {rmt_tx create invalid_rmt -pin -1} message options] $options
check_invalid [catch {rmt_tx create invalid_rmt} message options] $options
rmt_tx create pulses -pin 17
try {
    check_invalid [catch {pulses send {10}} message options] $options
    check_invalid [catch {pulses send {32768 1}} message options] $options
    check_invalid [catch {pulses send {10 2}} message options] $options
    if {[pulses send {}] != 0 || [pulses busy]} {error "RMT TX initial state"}
    if {[pulses send {100 1 200 0 300 1}] != 3} {error "RMT TX pulse count"}
    if {[pulses send {1000 1 1000 0}] != 2} {error "RMT TX repeated transmission"}
} finally {pulses destroy}
rmt_tx create pulses -pin 17
pulses destroy
puts "RMT TX validation, transmission and reopen checks passed"
