check_invalid [catch {twai create bad_can -tx 21 -rx 21} message options] $options
check_invalid [catch {twai create bad_can -rx 18} message options] $options
twai create can -tx 21 -rx 18 -mode noack
try {
    check_invalid [catch {can send 2048 a} message options] $options
    check_invalid [catch {can send 1 abc -remote true} message options] $options
    if {[dict get [can status] state] ne "stopped"} {error "TWAI initial state"}
    can start
    if {[dict get [can status] state] ne "running"} {error "TWAI running state"}
    can receive -timeout 0
    can stop
} finally {can destroy}
twai create can -tx 21 -rx 18
can destroy
puts "TWAI validation, start, stop and reopen checks passed"
