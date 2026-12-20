proc read_rgb_frame {bytes} {
    for {set i 0} {$i < 50} {incr i} {
        set data [fixture rgb_result $bytes]
        if {$data ne {}} {return $data}
        after 2
    }
    error "RGB capture timed out"
}

proc test_rgb {} {
    fixture pwm_open -pin 16 -resolution 5000000
    try {
        led_strip create strip -pin 17 -count 2 -order grb
        try {
            same [strip count] 2 "RGB strip count"
            strip set 0 18 52 86
            strip set 1 255 0 128
            fixture pwm_start -min_ns 100 -max_us 6000
            strip show
            same_bytes [read_rgb_frame 6] [binary format H* 34125600ff80] "RGB frame order"
            strip fill 1 2 3
            fixture pwm_start -min_ns 100 -max_us 6000
            strip show
            same_bytes [read_rgb_frame 6] [binary format H* 020103020103] "RGB fill"
            fixture pwm_start -min_ns 100 -max_us 6000
            strip clear
            same_bytes [read_rgb_frame 6] [binary format H* 000000000000] "RGB clear"
            check_invalid [catch {strip set 2 0 0 0} message options] $options
            check_invalid [catch {strip fill 256 0 0} message options] $options
        } finally {
            strip destroy
        }
        led_strip create strip -pin 17 -count 1 -order rgb
        try {
            strip set 0 18 52 86
            fixture pwm_start -min_ns 100 -max_us 6000
            strip show
            same_bytes [read_rgb_frame 3] [binary format H* 123456] "RGB order after reopen"
        } finally {
            strip destroy
        }
    } finally {
        fixture pwm_close
    }
    puts "WS2812 wire data, fill, clear and reopen passed"
}

report RGB [catch {test_rgb} message] $message
