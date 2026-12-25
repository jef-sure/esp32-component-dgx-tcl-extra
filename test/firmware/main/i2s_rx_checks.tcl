check_invalid [catch {i2s_rx create bad_input -bclk 21 -ws 21 -din 16} message options] $options
check_invalid [catch {i2s_rx create bad_input -bclk 21 -ws 18} message options] $options
check_invalid [catch {i2s_rx create bad_input -bclk 21 -ws 18 -din 16 -bits 8} message options] $options
foreach bits {16 32} {
    foreach slot {stereo left right} {
        i2s_rx create mic -bclk 21 -ws 18 -din 16 -bits $bits -slot $slot
        try {
            check_invalid [catch {mic read -1} message options] $options
            if {[mic busy] || [mic read 0] ne {}} {error "I2S RX initial state"}
            set bytes [mic read 32 -timeout 1000]
            binary scan $bytes H* hex
            set channels 1
            if {$slot eq "stereo"} {set channels 2}
            if {[string length $hex] != 32 * ($bits / 8) * $channels * 2} {error "I2S RX frame size"}
        } finally {mic destroy}
    }
}
# A long read on one receiver must not hold up another receiver.
i2s_rx create long_mic -bclk 25 -ws 26 -din 27 -rate 8000 -slot left
i2s_rx create mic -bclk 21 -ws 18 -din 16
try {
    after 0 {set long_bytes [long_mic read 8000 -timeout 3000]}
    after 20
    set bytes [mic read 32 -timeout 1000]
    if {[info exists long_bytes] || [string length $bytes] != 128} {error "I2S RX receivers wait for each other"}
    while {![info exists long_bytes]} {after 10}
    if {[string length $long_bytes] != 16000} {error "I2S RX long read"}
} finally {
    long_mic destroy
    mic destroy
}
i2s_rx create mic -bclk 21 -ws 18 -din 16 -role slave
try {
    if {[mic read 128 -timeout 20] ne {}} {error "I2S RX slave timeout"}
    set capture_active 0
    after 5 {set capture_active [mic busy]; mic stop}
    if {[mic read 128 -timeout -1] ne {}} {error "I2S RX stop without a clock"}
    if {!$capture_active || [mic busy]} {error "I2S RX concurrent stop"}
} finally {mic destroy}
# A stopped read returns the whole frames recorded before the stop.
i2s_rx create mic -bclk 21 -ws 18 -din 16 -rate 8000
try {
    after 200 {mic stop}
    set size [string length [mic read 16000 -timeout -1]]
    if {$size < 400 || $size >= 64000 || $size % 4} {error "I2S RX stopped after $size bytes"}
    if {[string length [mic read 32 -timeout 1000]] != 128} {error "I2S RX read after a stop"}
} finally {mic destroy}
i2s_rx create mic -bclk 21 -ws 18 -din 16
mic destroy
puts "I2S RX formats, timeout, stop, independent receivers and reopen checks passed"
