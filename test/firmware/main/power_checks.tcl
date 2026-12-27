# What does not stop the chip. power_cycle.tcl checks the rest.
proc check_power {name status options} {
    if {$status != 1 || [lindex [dict get $options -errorcode] 1] ne $name} {error "expected $name, got $status $options"}
}
puts "reset reason: [esp reset_reason], wakeup: [esp wakeup]"
if {[dict size [esp wakeup]] != 2} {error "esp wakeup"}
check_power ESP_ERR_INVALID_ARG [catch {esp deep_sleep} message options] $options
check_power ESP_ERR_INVALID_ARG [catch {esp deep_sleep -time -1} message options] $options
check_power ESP_ERR_INVALID_ARG [catch {esp deep_sleep -time 1000 -pins 99} message options] $options
check_power ESP_ERR_INVALID_ARG [catch {esp watchdog -1} message options] $options
esp watchdog 0
esp watchdog 300
for {set i 0} {$i < 5} {incr i} {
    after 100
    esp watchdog 300
}
esp watchdog 0
after 400
if {[catch {esp rtc_write "ab\x00c"} message options]} {
    # a chip without RTC memory
    check_power ESP_ERR_NOT_SUPPORTED 1 $options
} else {
    if {[esp rtc_read] ne "ab\x00c"} {error "RTC memory"}
    check_power ESP_ERR_INVALID_SIZE [catch {esp rtc_write [string repeat x 4000]} message options] $options
    if {[esp rtc_read] ne "ab\x00c"} {error "RTC memory after a refused write"}
    esp rtc_write {}
    if {[esp rtc_read] ne {}} {error "empty RTC memory"}
}
puts "Power checks passed"
