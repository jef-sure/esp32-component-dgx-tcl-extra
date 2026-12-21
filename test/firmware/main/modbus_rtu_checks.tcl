check_invalid [catch {modbus_rtu_client create bad_modbus -tx 17 -rx 16 -rts 18} message options] $options
check_invalid [catch {modbus_rtu_client create bad_modbus -port 1 -tx 17 -rx 16 -rts 18 -turnaround -1} message options] $options
modbus_rtu_client create field -port 1 -tx 17 -rx 16 -rts 18 -baud 9600
try {
    if {![catch {uart create conflicting_uart -port 1 -tx 17 -rx 16}]} {error "Modbus RTU UART ownership"}
    check_invalid [catch {field read_holding_registers 0 0 1} message options] $options
    check_invalid [catch {field read_holding_registers 248 0 1} message options] $options
    check_invalid [catch {field read_holding_registers 1 0 126} message options] $options
    check_invalid [catch {field read_coils 1 65535 2} message options] $options
    check_invalid [catch {field write_register 1 0 65536} message options] $options
    check_invalid [catch {field write_registers 1 0 {}} message options] $options
    check_invalid [catch {field request 1 128 {}} message options] $options
    # No server answers on an open line: the request times out.
    check_invalid [catch {field read_coils 1 0 1 -timeout 0} message options] $options
    if {![catch {field read_holding_registers 1 0 2 -timeout 50} message options] ||
        [lindex [dict get $options -errorcode] 1] ne "ESP_ERR_TIMEOUT"} {error "Modbus RTU timeout"}
    if {[field busy]} {error "Modbus RTU busy after timeout"}
    # A broadcast write is not answered and completes after transmission.
    field write_coil 0 3 true
    field write_registers 0 10 {1 -1 65535}
} finally {field destroy}
modbus_rtu_client create field -port 1 -tx 17 -rx 16 -rts 18
after 5 {field destroy}
if {![catch {field read_input_registers 1 0 1 -timeout -1}]} {error "Modbus RTU read after destroy"}
modbus_rtu_client create field -port 1 -tx 17 -rx 16 -rts 18
field destroy
puts "Modbus RTU validation, timeout, broadcast, destroy and reopen checks passed"
