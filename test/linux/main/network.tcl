# The network checks of the test firmware, on the sockets of the computer.
proc check_invalid {status options} {
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_INVALID_ARG}} {
        error "expected ESP_ERR_INVALID_ARG, got $status $options"
    }
}

# The clock of the computer is right already: synchronized at once, no server asked.
sntp create time_client
time_client wait -timeout 1000
if {![time_client synced]} {error "the clock of the computer"}
time_client destroy
