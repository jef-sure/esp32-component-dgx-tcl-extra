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
i2s_rx create mic -bclk 21 -ws 18 -din 16 -role slave
try {
    if {[mic read 128 -timeout 20] ne {}} {error "I2S RX slave timeout"}
    set capture_active 0
    after 5 {set capture_active [mic busy]; mic stop}
    if {![catch {mic read 128 -timeout -1}]} {error "I2S RX stop"}
    if {!$capture_active || [mic busy]} {error "I2S RX concurrent stop"}
} finally {mic destroy}
i2s_rx create mic -bclk 21 -ws 18 -din 16
mic destroy
puts "I2S RX formats, timeout, cancellation and reopen checks passed"
