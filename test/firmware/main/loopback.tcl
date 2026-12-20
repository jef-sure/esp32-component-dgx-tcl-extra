# GPIO wiring for one ESP32:
# UART: 27 -> 14; SPI: 23 -> 19; PWM: 25 -> 26.
# I2C: 21 <-> 32 (SDA), 22 <-> 33 (SCL).
set failures 0
set rx_events 0
set heartbeat 0

proc same {actual expected label} {
    if {$actual ne $expected} {error "$label: expected $expected, got $actual"}
}
proc same_bytes {actual expected label} {
    binary scan $actual H* a
    binary scan $expected H* b
    same $a $b $label
}
proc between {actual low high label} {
    if {$actual < $low || $actual > $high} {error "$label: expected $low..$high, got $actual"}
}
proc report {label status message} {
    global failures
    if {$status == 0} {
        puts "PASS $label"
    } else {
        puts "FAIL $label: $message"
        incr failures
    }
}

oo::class create uart_receiver {
    superclass uart
    method on_data {count} {
        global rx_events
        incr rx_events
    }
}

proc test_uart {} {
    global rx_events heartbeat
    set rx_events 0
    uart_receiver create serial -port 1 -tx 27 -rx 14 -baud 115200 -notify 1
    try {
        set data [binary format H* [string repeat 00017f80ff55aa 37]]
        same [serial write $data -timeout 500] 259 "UART write count"
        for {set i 0} {$rx_events == 0 && $i < 50} {incr i} {after 2}
        if {$rx_events == 0} {error "UART on_data was not called"}
        same_bytes [serial read 259 -timeout 500] $data "UART RX"
        same [serial available] 0 "UART RX remaining"
        set heartbeat 0
        after 5 {set heartbeat 1}
        same [serial read 1 -timeout 30] {} "UART read timeout"
        same $heartbeat 1 "UART wait lets another script run"
    } finally {
        serial destroy
    }
    # Destroy an object while its read is paused, then take the port again.
    uart create cancelled -port 1 -tx 27 -rx 14
    after 5 {cancelled destroy}
    if {![catch {cancelled read 1 -timeout 300} message options]} {
        error "UART read survived object destruction"
    }
    same [lrange [dict get $options -errorcode] 0 1] {ESP_ERR ESP_ERR_INVALID_STATE} "UART cancel error"
    uart create recreated -port 1 -tx 27 -rx 14
    recreated destroy
}

proc test_spi {} {
    spi_bus create sbus -host 2 -mosi 23 -miso 19 -sclk 18
    try {
        spi_device create spi -bus sbus -frequency 1000000
        try {
            set data [binary format H* [string repeat 00017f80ff55aa 37]]
            same_bytes [spi transfer $data] $data "SPI exchange"
            same_bytes [spi read 7] [binary format H* 00000000000000] "SPI read"
            spi write [binary format H* 123456]
            # The device still owns the hardware after the bus name goes.
            sbus destroy
            same_bytes [spi transfer $data] $data "SPI shared bus lifetime"
        } finally {
            spi destroy
        }
    } finally {
        catch {sbus destroy}
    }
    spi_bus create sbus2 -host 2 -mosi 23 -miso 19 -sclk 18
    sbus2 destroy
}

proc i2c_received {} {
    for {set i 0} {$i < 50} {incr i} {
        set bytes [fixture i2c_received]
        if {$bytes ne {}} {return $bytes}
        after 2
    }
    error "I2C slave did not receive data"
}

proc test_i2c {} {
    fixture i2c_open
    try {
        i2c_bus create ibus -port 0 -sda 21 -scl 22
        try {
            same [ibus probe 0x42] 1 "I2C slave ACK"
            same [ibus probe 0x43] 0 "I2C absent slave NACK"
            i2c_device create dev -bus ibus -address 0x42
            try {
                set request [binary format H* 00017f80ff55aa]
                set response [binary format H* ffee00aa807f12]
                dev write $request
                same_bytes [i2c_received] $request "I2C write"
                fixture i2c_load $response
                same_bytes [dev read 7] $response "I2C read"
                fixture i2c_load $response
                same_bytes [dev transfer $request 7] $response "I2C repeated start"
                same_bytes [i2c_received] $request "I2C repeated start write"
                # The slave device holds the actual bus until destroy.
                ibus destroy
                fixture i2c_load $response
                same_bytes [dev read 7] $response "I2C shared bus lifetime"
            } finally {
                dev destroy
            }
        } finally {
            catch {ibus destroy}
        }
        i2c_bus create ibus2 -port 0 -sda 21 -scl 22
        ibus2 destroy
    } finally {
        fixture i2c_close
    }
}

proc read_pulses {} {
    for {set i 0} {$i < 50} {incr i} {
        set times [fixture pwm_result]
        if {$times ne {}} {return $times}
        after 2
    }
    error "PWM capture timed out"
}

proc capture_pwm {duty high_expected low_expected} {
    wave duty $duty
    after 3
    fixture pwm_start
    after 20
    wave stop
    lassign [read_pulses] high low
    puts "PWM $duty%: high $high us, low $low us"
    between $high [expr {$high_expected - 40}] [expr {$high_expected + 40}] "PWM high pulse"
    between $low [expr {$low_expected - 40}] [expr {$low_expected + 40}] "PWM low pulse"
    between [expr {$high + $low}] 970 1030 "PWM period"
}

proc test_servo {} {
    fixture pwm_open
    try {
        servo create arm -pin 25 -channel 0 -timer 0
        try {
            same [arm frequency] 50 "Servo PWM frequency"
            foreach {angle expected} {0 1000 90 1500 180 2000} {
                arm angle $angle
                after 25
                fixture pwm_start -max_us 25000
                after 160
                arm stop
                lassign [read_pulses] high low
                puts "Servo $angle degrees: pulse $high us, period [expr {$high + $low}] us"
                between $high [expr {$expected - 40}] [expr {$expected + 40}] "Servo high pulse"
                between [expr {$high + $low}] 19900 20100 "Servo period"
            }
            if {![catch {arm angle 181}]} {error "accepted invalid servo angle"}
        } finally {
            arm destroy
        }
        servo create arm -pin 25 -channel 0 -timer 0 -min_us 500 -max_us 2500
        arm destroy
    } finally {
        fixture pwm_close
    }
}

proc test_pwm {} {
    fixture pwm_open
    try {
        pwm create wave -pin 25 -channel 0 -timer 0 -frequency 1000 -resolution 10
        try {
            same [wave frequency] 1000 "PWM frequency"
            capture_pwm 25 250 750
            capture_pwm 75 750 250
        } finally {
            wave destroy
        }
        pwm create wave2 -pin 25 -channel 0 -timer 0 -frequency 1000
        wave2 destroy
    } finally {
        fixture pwm_close
    }
}

puts "DGX Tcl Extra hardware loopback test"
report UART [catch {test_uart} message] $message
report SPI [catch {test_spi} message] $message
report I2C [catch {test_i2c} message] $message
report PWM [catch {test_pwm} message] $message
report Servo [catch {test_servo} message] $message
if {$failures} {
    error "$failures loopback test sets failed"
}
puts "ALL LOOPBACK TESTS PASSED"
