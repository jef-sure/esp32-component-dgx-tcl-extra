# Two wires: the client sends on GPIO17 and receives on GPIO19; a server
# written in Tcl receives on GPIO16 and answers on GPIO18, so frames of any
# length and content reach the client with a correct CRC.
proc modbus_crc {data} {
    set crc 0xffff
    binary scan $data cu* values
    foreach value $values {
        set crc [expr {$crc ^ $value}]
        for {set bit 0} {$bit < 8} {incr bit} {
            set crc [expr {$crc & 1 ? ($crc >> 1) ^ 0xa001 : $crc >> 1}]
        }
    }
    return $crc
}

proc modbus_frame {unit pdu} {
    set data [binary format c $unit]$pdu
    set crc [modbus_crc $data]
    return $data[binary format c2 [list [expr {$crc & 0xff}] [expr {$crc >> 8}]]]
}

# The server reads one request, then sends the answer given.
proc modbus_serve {request_size answer} {
    global served
    set served [string length [modbus_slave read $request_size -timeout 2000]]
    modbus_slave write $answer
}

proc modbus_pattern {count} {
    set values {}
    for {set i 0} {$i < $count} {incr i} {lappend values [expr {$i & 0xff}]}
    return [binary format c* $values]
}

proc expect_code {script code label} {
    if {![catch {uplevel 1 $script} message options]} {error "$label: no error"}
    set actual [lindex [dict get $options -errorcode] 1]
    if {$actual ne $code} {error "$label: $actual, expected $code ($message)"}
}

proc test_modbus_rtu_wire {} {
    uart create modbus_slave -port 2 -tx 18 -rx 16 -baud 115200 -parity even -rx_buffer 1024
    modbus_rtu_client create modbus_wire -port 1 -tx 17 -rx 19 -rts 21 -baud 115200 -turnaround 20
    try {
        after 0 {modbus_serve 8 [modbus_frame 1 [binary format ccSS 3 4 0x1234 0xabcd]]}
        same [modbus_wire read_holding_registers 1 0 2] {4660 43981} "Modbus RTU registers"
        # Answers to a function of unknown length: 255 and 256 bytes are whole frames.
        foreach size {252 253} {
            set pdu [binary format c 0x41][modbus_pattern [expr {$size - 1}]]
            after 0 [list modbus_serve 4 [modbus_frame 1 $pdu]]
            same_bytes [modbus_wire request 1 0x41 {}] [modbus_pattern [expr {$size - 1}]] "Modbus RTU frame of [expr {$size + 3}] bytes"
        }
        # 257 bytes with a correct CRC are longer than a serial frame.
        after 0 [list modbus_serve 4 [modbus_frame 1 [binary format c 0x41][modbus_pattern 253]]]
        expect_code {modbus_wire request 1 0x41 {}} ESP_ERR_INVALID_SIZE "Modbus RTU frame of 257 bytes"
        # 125 registers fill a frame of 255 bytes; two more bytes without a pause make it too long.
        set registers [modbus_pattern 250]
        after 0 [list modbus_serve 8 [modbus_frame 1 [binary format cc 3 250]$registers]]
        same [llength [modbus_wire read_holding_registers 1 0 125]] 125 "Modbus RTU frame of 255 bytes with 125 registers"
        after 0 [list modbus_serve 8 "[modbus_frame 1 [binary format cc 3 250]$registers][binary format H* 0102]"]
        expect_code {modbus_wire read_holding_registers 1 0 125} ESP_ERR_INVALID_SIZE "Modbus RTU frame followed by bytes without a pause"
        after 100
        # A byte count the frame cannot hold.
        after 100
        after 0 [list modbus_serve 8 [modbus_frame 1 [binary format cc 3 255][modbus_pattern 255]]]
        expect_code {modbus_wire read_holding_registers 1 0 2} ESP_ERR_INVALID_RESPONSE "Modbus RTU oversized byte count"
        # Noise before the unit address is skipped.
        after 100
        after 0 {modbus_serve 8 [binary format H* 00ff][modbus_frame 1 [binary format ccS 3 2 0x0102]]}
        same [modbus_wire read_holding_registers 1 7 1] 258 "Modbus RTU frame after noise"
        # An exception of the server.
        after 0 {modbus_serve 8 [modbus_frame 1 [binary format cc 0x83 2]]}
        expect_code {modbus_wire read_holding_registers 1 9 1} ILLEGAL_DATA_ADDRESS "Modbus RTU exception"
        # A silent server, then a normal exchange again.
        expect_code {modbus_wire read_holding_registers 1 0 1 -timeout 50} ESP_ERR_TIMEOUT "Modbus RTU timeout"
        modbus_slave flush
        after 0 {modbus_serve 8 [modbus_frame 1 [binary format ccS 3 2 0x7fff]]}
        same [modbus_wire read_holding_registers 1 0 1] 32767 "Modbus RTU after errors"
    } finally {
        modbus_wire destroy
        modbus_slave destroy
    }
}

report "Modbus RTU" [catch {test_modbus_rtu_wire} message] $message
