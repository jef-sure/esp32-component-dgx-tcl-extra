proc test_rs485_pair {} {
    uart_rs485 create bus -port 1 -tx 17 -rx 16 -rts 18 -baud 9600
    uart create far -port 2 -tx 18 -rx 16 -baud 9600
    try {
        set data [binary format H* [string repeat 0a0d00ff1104137f 12]]
        same [bus write $data] 96 "RS-485 write count"
        same_bytes [far read 96 -timeout 500] $data "RS-485 sent"
        same [far write $data] 96 "RS-485 answer count"
        same_bytes [bus read 96 -timeout 500] $data "RS-485 received"
    } finally {
        bus destroy
        far destroy
    }
}
report "RS-485" [catch {test_rs485_pair} message] $message
puts "PAIR DONE"
