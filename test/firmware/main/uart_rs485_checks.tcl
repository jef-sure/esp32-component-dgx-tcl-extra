check_invalid [catch {uart_rs485 create bad_rs485 -port 1 -tx 17 -rx 16 -rts 17} message options] $options
check_invalid [catch {uart_rs485 create bad_rs485 -tx 17 -rx 16 -rts 18} message options] $options
uart_rs485 create bus485 -port 1 -tx 17 -rx 16 -rts 18 -baud 115200
try {
    if {![catch {uart create conflicting_uart -port 1 -tx 17 -rx 16}]} {error "RS-485 UART ownership"}
    bus485 flush
    if {[bus485 read 0] ne {} || [bus485 write {}] != 0} {error "RS-485 empty transfer"}
    set data [binary format H* 00ff807f]
    if {[bus485 write $data] != 4} {error "RS-485 write count"}
    bus485 read 4 -timeout 0
} finally {bus485 destroy}
uart_rs485 create bus485 -port 1 -tx 17 -rx 16 -rts 18
after 5 {bus485 destroy}
if {![catch {bus485 read 4 -timeout -1}]} {error "RS-485 read after destroy"}
uart_rs485 create bus485 -port 1 -tx 17 -rx 16 -rts 18
bus485 destroy
puts "RS-485 ownership, binary write, destroy during read and reopen checks passed"
