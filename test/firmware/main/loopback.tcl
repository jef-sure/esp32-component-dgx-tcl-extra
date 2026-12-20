set failures 0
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

proc test_spi {mosi miso sclk} {
    spi_bus create sbus -host 2 -mosi $mosi -miso $miso -sclk $sclk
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
    spi_bus create sbus2 -host 2 -mosi $mosi -miso $miso -sclk $sclk
    try {
        foreach {mode frequency} {0 100000 1 1000000 2 2000000 3 4000000} {
            spi_device create spi_mode -bus sbus2 -mode $mode -frequency $frequency
            try {
                same_bytes [spi_mode transfer $data] $data "SPI mode $mode"
                puts "SPI: mode $mode, $frequency Hz passed"
            } finally {
                spi_mode destroy
            }
        }
    } finally {
        sbus2 destroy
    }
}

proc i2c_received {} {
    for {set i 0} {$i < 50} {incr i} {
        set bytes [fixture i2c_received]
        if {$bytes ne {}} {return $bytes}
        after 2
    }
    error "I2C slave did not receive data"
}

proc test_i2c {sda scl slave_sda slave_scl} {
    fixture i2c_open -sda $slave_sda -scl $slave_scl
    try {
        i2c_bus create ibus -port 0 -sda $sda -scl $scl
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
        i2c_bus create ibus2 -port 0 -sda $sda -scl $scl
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
    after 5
    fixture pwm_start
    after 35
    wave stop
    lassign [read_pulses] high low
    puts "PWM $duty%: high $high us, low $low us"
    between $high [expr {$high_expected - 15}] [expr {$high_expected + 15}] "PWM high pulse"
    between $low [expr {$low_expected - 15}] [expr {$low_expected + 15}] "PWM low pulse"
    between [expr {$high + $low}] 980 1020 "PWM period"
}

proc capture_servo {angle expected} {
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

proc test_servo {output input} {
    fixture pwm_open -pin $input
    try {
        servo create arm -pin $output -channel 0 -timer 0
        try {
            same [arm frequency] 50 "Servo PWM frequency"
            foreach {angle expected} {0 1000 90 1500 180 2000} {
                capture_servo $angle $expected
            }
            if {![catch {arm angle 181}]} {error "accepted invalid servo angle"}
        } finally {
            arm destroy
        }
        servo create arm -pin $output -channel 0 -timer 0 -min_us 500 -max_us 2500
        try {
            capture_servo 0 500
            capture_servo 180 2500
        } finally {
            arm destroy
        }
    } finally {
        fixture pwm_close
    }
}

proc test_pwm {output input} {
    fixture pwm_open -pin $input
    try {
        pwm create wave -pin $output -channel 0 -timer 0 -frequency 1000 -resolution 10
        try {
            same [wave frequency] 1000 "PWM frequency"
            wave duty 0
            after 3
            same [fixture pin_level $input] 0 "PWM zero duty"
            wave duty 100
            after 3
            same [fixture pin_level $input] 1 "PWM full duty"
            wave stop
            same [fixture pin_level $input] 0 "PWM stop level"
            check_invalid [catch {wave duty 101} message options] $options
            capture_pwm 25 250 750
            capture_pwm 75 750 250
        } finally {
            wave destroy
        }
        pwm create wave2 -pin $output -channel 0 -timer 0 -frequency 1000
        wave2 destroy
    } finally {
        fixture pwm_close
    }
}

proc test_gpio_pair {} {
    report UART [catch {test_uart 17 16} message] $message
    report SPI [catch {test_spi 17 16 18} message] $message
    report PWM [catch {test_pwm 17 16} message] $message
    report Servo [catch {test_servo 17 16} message] $message
}
