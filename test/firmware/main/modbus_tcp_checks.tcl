# A Modbus TCP server written with tcp_socket answers the client on loopback.
proc modbus_test_server {} {
    modbus_listener accept modbus_peer -timeout 3000
    try {
        while {1} {
            if {[catch {modbus_peer read 7 -timeout 3000} header] || [string length $header] < 7} break
            binary scan $header SSSc transaction protocol length unit
            set pdu [modbus_peer read [expr {($length & 0xffff) - 1}] -timeout 1000]
            binary scan $pdu c function
            set function [expr {$function & 0xff}]
            if {$function == 3} {
                binary scan $pdu xSS address count
                if {$address >= 1000} {
                    set reply [binary format cc 0x83 2]
                } else {
                    set values {}
                    for {set i 0} {$i < $count} {incr i} {lappend values [expr {$address + $i + 100}]}
                    set reply [binary format ccS* 3 [expr {2 * $count}] $values]
                }
            } elseif {$function == 1} {
                set reply [binary format ccc 1 1 0x0d]
            } elseif {$function == 5 || $function == 6 || $function == 15 || $function == 16} {
                set reply [string range $pdu 0 4]
            } elseif {$function == 65} {
                # Answer too late for the client, which has given up by then.
                after 300
                set reply $pdu
            } elseif {$function == 66} {
                set reply $pdu
            } else {
                set reply [binary format cc [expr {$function | 0x80}] 1]
            }
            modbus_peer write [binary format SSSc $transaction 0 [expr {[string length $reply] + 1}] $unit]$reply
        }
    } finally {modbus_peer destroy}
}

proc check_modbus_error {status options expected} {
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne $expected} {
        error "expected $expected, got $status $options"
    }
}

modbus_tcp_client create plc
tcp_socket create modbus_listener
try {
    check_invalid [catch {plc connect 127.0.0.1 -port 0} message options] $options
    check_modbus_error [catch {plc read_holding_registers 1 0 1} message options] $options {ESP_ERR ESP_ERR_INVALID_STATE}
    modbus_listener listen -address 127.0.0.1 -port 1502
    after 0 {modbus_test_server}
    plc connect 127.0.0.1 -port 1502 -timeout 2000
    if {![plc connected]} {error "Modbus TCP connect"}
    check_invalid [catch {plc read_holding_registers 256 0 1} message options] $options
    check_invalid [catch {plc write_coils 1 0 {}} message options] $options
    if {[plc read_holding_registers 1 10 3] ne {110 111 112}} {error "Modbus TCP holding registers"}
    if {[plc read_coils 1 0 4] ne {1 0 1 1}} {error "Modbus TCP coils"}
    plc write_register 1 5 -2
    plc write_registers 1 5 {1 2 65535}
    plc write_coil 1 7 true
    plc write_coils 1 0 {1 0 1}
    check_modbus_error [catch {plc read_holding_registers 1 1000 1} message options] $options {MODBUS ILLEGAL_DATA_ADDRESS}
    check_modbus_error [catch {plc request 1 70 {}} message options] $options {MODBUS ILLEGAL_FUNCTION}
    check_modbus_error [catch {plc request 1 65 abc -timeout 100} message options] $options {ESP_ERR ESP_ERR_TIMEOUT}
    if {[plc busy]} {error "Modbus TCP busy after timeout"}
    # The late answer arrives first and is dropped by its transaction number.
    binary scan [plc request 255 66 [binary format H* 00ff]] H* echo
    if {$echo ne "00ff"} {error "Modbus TCP stale answer"}
    plc close
    if {[plc connected]} {error "Modbus TCP close"}
} finally {
    plc destroy
    modbus_listener destroy
}
puts "Modbus TCP requests, exceptions, timeout, stale answer and close checks passed"
