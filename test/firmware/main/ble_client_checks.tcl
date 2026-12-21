check_invalid [catch {ble_client create invalid_client -queue 0} message options] $options
check_invalid [catch {ble_client create invalid_client -max_value 513} message options] $options
# A BLE server destroyed by an earlier script gives the host back once it has
# stopped, which its cleanup does in the background.
set made 0
for {set attempt 0} {$attempt < 50 && !$made} {incr attempt} {
    if {[catch {ble_client create scanner}]} {after 100} else {set made 1}
}
if {!$made} {error "BLE client after a server"}
try {
    if {![catch {ble_client create second_client}]} {error "BLE client singleton"}
    check_invalid [catch {scanner scan -duration 10} message options] $options
    check_invalid [catch {scanner scan -service nonsense} message options] $options
    check_invalid [catch {scanner connect nonsense} message options] $options
    check_invalid [catch {scanner connect 00:11:22:33:44:55 -mtu 22} message options] $options
    if {![catch {scanner read 0x180a 0x2a29}]} {error "BLE read without a connection"}
    if {![catch {scanner characteristics}]} {error "BLE characteristics without a connection"}
    if {[scanner wait] ne {} || [scanner lost] != 0} {error "BLE client events at start"}
    set found [scanner scan -duration 2000]
    if {[llength $found] % 5} {error "BLE scan list"}
    puts "BLE scan found [expr {[llength $found] / 5}] devices"
    if {[scanner connected]} {error "BLE client connected after a scan"}
} finally {scanner destroy}
puts "BLE client constructor, argument and scan checks passed"
