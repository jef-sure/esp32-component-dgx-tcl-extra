if {[clock format 0 -gmt true -format {%Y-%m-%d %H:%M:%S}] ne "1970-01-01 00:00:00"} {error "UTC clock format"}
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
if {[clock format 0 -format {%H:%M}] ne "01:00"} {error "local clock format"}
if {[clock format 0 -format {}] ne {}} {error "empty clock format"}
check_invalid [catch {sntp create bad_sntp -server {}} message options] $options
set expected 1767225600
net_fixture ntp_start $expected
sntp create test_ntp -server 127.0.0.1
try {
    test_ntp wait -timeout 12000
    if {![test_ntp synced] || ![net_fixture ntp_done]} {error "SNTP synchronization"}
    set now [clock seconds]
    if {$now < $expected || $now > $expected + 3} {error "SNTP time: $now"}
    puts "SNTP local server synchronization passed"
} finally {
    test_ntp destroy
}
set before [clock seconds]
after 1100
if {[clock seconds] <= $before} {error "system clock stopped"}
puts "Clock checks passed"
