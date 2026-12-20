# The constructors must reject invalid parameters without taking resources.
# The script does not use any pins of the board.
proc check_invalid {status options} {
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_INVALID_ARG}} {
        error "expected ESP_ERR_INVALID_ARG, got $status $options"
    }
}
check_invalid [catch {adc create bad_adc -pin -1} message options] $options
# A failed constructor must leave the name available for a second attempt.
check_invalid [catch {adc create bad_adc -pin -1} message options] $options
check_invalid [catch {pwm create bad_pwm -pin -1} message options] $options
check_invalid [catch {i2c_bus create bad_i2c -sda -1 -scl -1} message options] $options
check_invalid [catch {spi_bus create bad_spi -host 1} message options] $options
check_invalid [catch {uart create bad_uart -port -1} message options] $options
puts "Peripheral constructor checks passed"
set chip [esp info]
if {[dict get $chip cores] < 1 || [dict get $chip cpu_mhz] < 1 || [dict get $chip flash_bytes] < 1} {
    error "bad chip information"
}
if {[string length [dict get $chip mac]] != 17 || [dict get $chip psram_free] > [dict get $chip psram_bytes]} {
    error "bad chip memory or MAC information"
}
puts "Chip information checks passed"
buffer create check_buffer -size 5
check_buffer fill [binary format H* 0102]
binary scan [check_buffer read 0 5] H* contents
if {$contents ne "0102010201" || [check_buffer sum] != 7} {error "buffer fill or sum"}
check_buffer write 1 [binary format H* ff00]
binary scan [check_buffer read 0 5] H* contents
if {$contents ne "01ff000201"} {error "buffer write"}
check_invalid [catch {check_buffer read 4 2} message options] $options
check_buffer destroy
if {[dict get $chip psram_bytes] > 0} {
    set free [dict get $chip psram_free]
    set size [expr {$free >= 4194304 ? 4194304 : ($free / 4) * 2}]
    if {$size < 2} {error "no PSRAM for buffer check"}
    buffer create psram_check -size $size -memory psram
    try {
        psram_check fill [binary format H* 0102]
        if {[psram_check sum] != ($size / 2) * 3} {error "PSRAM buffer sum"}
        binary scan [psram_check read [expr {$size - 2}] 2] H* contents
        if {$contents ne "0102"} {error "PSRAM buffer contents"}
    } finally {
        psram_check destroy
    }
    buffer create psram_check -size $size -memory psram
    psram_check destroy
    puts "PSRAM $size bytes checked and reopened"
}
check_invalid [catch {nvs create invalid_namespace -namespace {}} message options] $options
puts "Buffer and NVS constructor checks passed"

nvs create storage -namespace dgx_extra_test
try {
    foreach key {number text bytes} {storage erase $key}
    if {[storage get_int number 42] != 42 || [storage get_string text missing] ne "missing"} {error "NVS fallback"}
    storage set_int number -1234
    storage set_string text {NVS text with spaces}
    storage set_bytes bytes [binary format H* 00ff807f]
    storage commit
} finally {
    storage destroy
}
nvs create storage -namespace dgx_extra_test -readonly true
try {
    binary scan [storage get_bytes bytes] H* contents
    if {[storage get_int number] != -1234 || [storage get_string text] ne "NVS text with spaces" || $contents ne "00ff807f"} {
        error "NVS data after reopen"
    }
    set status [catch {storage set_int number 0} message options]
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_NVS_READ_ONLY}} {error "NVS readonly"}
    set status [catch {storage get_string number} message options]
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_NVS_TYPE_MISMATCH}} {error "NVS type mismatch"}
} finally {
    storage destroy
}
nvs create storage -namespace dgx_extra_test
try {
    foreach key {number text bytes} {storage erase $key}
    storage commit
    if {[storage get_int number 42] != 42} {error "NVS erase"}
} finally {
    storage destroy
}
puts "NVS read, write and reopen checks passed"

# Retain a known set of values for the next boot. The second boot checks
# persistence and removes these test keys.
nvs create persistence -namespace dgx_persist
try {
    if {[persistence get_int marker] == 0} {
        persistence set_int marker 12345
        persistence set_string text {Across reset}
        persistence set_bytes bytes [binary format H* 00ff80]
        persistence commit
        puts "NVS persistence prepared for next boot"
    } else {
        binary scan [persistence get_bytes bytes] H* data
        if {[persistence get_int marker] != 12345 || [persistence get_string text] ne "Across reset" || $data ne "00ff80"} {
            error "NVS data changed across reset"
        }
        foreach key {marker text bytes} {persistence erase $key}
        persistence commit
        puts "NVS persistence after reset passed"
    }
} finally {
    persistence destroy
}
