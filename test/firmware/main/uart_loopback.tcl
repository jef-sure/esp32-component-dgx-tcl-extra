proc same {actual expected label} {
    if {$actual ne $expected} {error "$label: expected $expected, got $actual"}
}

proc same_bytes {actual expected label} {
    binary scan $actual H* a
    binary scan $expected H* b
    same $a $b $label
}

oo::class create uart_receiver {
    superclass uart
    method on_data {count} {
        global rx_events
        incr rx_events
    }
}

proc test_uart {tx rx} {
    global rx_events heartbeat
    set rx_events 0
    uart_receiver create serial -port 1 -tx $tx -rx $rx -baud 115200 -notify 1
    try {
        set status [catch {uart create duplicate_uart -port 1 -tx $tx -rx $rx} message options]
        same $status 1 "UART duplicate port"
        same [lrange [dict get $options -errorcode] 0 1] {ESP_ERR ESP_ERR_INVALID_STATE} "UART duplicate error"
        set data [binary format H* [string repeat 00017f80ff55aa 37]]
        same [serial write $data -timeout 500] 259 "UART write count"
        for {set i 0} {$rx_events == 0 && $i < 50} {incr i} {after 2}
        if {$rx_events == 0} {error "UART on_data was not called"}
        same_bytes [serial read 259 -timeout 500] $data "UART RX"
        same [serial available] 0 "UART RX remaining"
        puts "UART: received 259 bytes and $rx_events notifications"
        set heartbeat 0
        after 5 {set heartbeat 1}
        same [serial read 1 -timeout 30] {} "UART read timeout"
        same $heartbeat 1 "UART wait lets another script run"
        puts "UART: read timeout and script scheduling passed"
    } finally {
        serial destroy
    }
    # Destroy an object while its read is paused, then take the port again.
    uart create cancelled -port 1 -tx $tx -rx $rx
    after 5 {cancelled destroy}
    if {![catch {cancelled read 1 -timeout 300} message options]} {
        error "UART read survived object destruction"
    }
    same [lrange [dict get $options -errorcode] 0 1] {ESP_ERR ESP_ERR_INVALID_STATE} "UART cancel error"
    uart create recreated -port 1 -tx $tx -rx $rx
    try {
        set data [binary format H* 12345678]
        same [recreated write $data -timeout 100] 4 "UART reopened write"
        same_bytes [recreated read 8 -timeout 100] $data "UART partial read"
        same [recreated write $data -timeout 100] 4 "UART write before flush"
        for {set i 0} {[recreated available] < 4 && $i < 50} {incr i} {after 2}
        same [recreated available] 4 "UART bytes before flush"
        recreated flush
        same [recreated available] 0 "UART bytes after flush"
    } finally {
        recreated destroy
    }
    puts "UART: cancellation and reopening passed"
    foreach {baud bits parity stop} {9600 8 even two 115200 7 odd one 460800 6 even two 921600 5 none one 921600 8 none one} {
        set values {}
        set mask [expr {(1 << $bits) - 1}]
        for {set i 0} {$i < 256} {incr i} {lappend values [expr {$i & $mask}]}
        set data [binary format c* $values]
        set repetitions [expr {$baud >= 460800 ? 20 : 1}]
        uart create mode -port 1 -tx $tx -rx $rx -baud $baud -bits $bits -parity $parity -stop $stop -rx_buffer 512
        try {
            for {set repetition 0} {$repetition < $repetitions} {incr repetition} {
                same [mode write $data -timeout 1000] 256 "UART mode write"
                same_bytes [mode read 256 -timeout 1000] $data "UART mode read"
            }
            same [mode read 0] {} "UART zero length read"
            same [mode write {}] 0 "UART zero length write"
        } finally {
            mode destroy
        }
        puts "UART: $baud baud, $bits bits, parity $parity, stop $stop, $repetitions frames passed"
    }
}
