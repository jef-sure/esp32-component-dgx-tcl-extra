check_invalid [catch {ble_server create invalid_ble -device_name {}} message options] $options
ble_server create radio_ble -device_name DGX-Test
try {
    if {![catch {ble_server create duplicate_ble}]} {error "BLE singleton"}
    check_invalid [catch {ble_service create invalid_service -server radio_ble -uuid invalid} message options] $options
    check_invalid [catch {ble_service create invalid_service -uuid 12345678-1234-5678-1234-56789abcdef0} message options] $options
    check_invalid [catch {ble_characteristic create invalid_chr -uuid 12345678-1234-5678-1234-56789abcdef1} message options] $options
    ble_service create rgb_service -server radio_ble -uuid 12345678-1234-5678-1234-56789abcdef0
    try {
        check_invalid [catch {ble_characteristic create invalid_chr -service rgb_service -uuid 12345678-1234-5678-1234-56789abcdef1 -max_size 0} message options] $options
        ble_characteristic create rgb_value -service rgb_service -uuid 12345678-1234-5678-1234-56789abcdef1 -notify true -events true -max_size 3
        try {
            rgb_value set [binary format H* 00ff80]
            binary scan [rgb_value get] H* contents
            if {$contents ne "00ff80"} {error "BLE binary value"}
            if {![catch {rgb_value set abcd}]} {error "BLE max size"}
            if {![catch {rgb_value notify}]} {error "BLE notification before start"}
            radio_ble start
            if {![radio_ble advertising] || [radio_ble connected]} {error "BLE advertising state"}
            radio_ble stop
            radio_ble start
            radio_ble stop
        } finally {rgb_value destroy}
    } finally {rgb_service destroy}
} finally {radio_ble destroy}
puts "BLE GATT constructor, binary value and restart checks passed"

# Destroyed services and characteristics give their memory back while the
# server is stopped, and when it stops after running.
proc ble_churn {server rounds} {
    for {set i 0} {$i < $rounds} {incr i} {
        ble_service create churn_service -server $server -uuid 12345678-1234-5678-1234-56789abcde10
        ble_characteristic create churn_value -service churn_service -uuid 12345678-1234-5678-1234-56789abcde11 -max_size 512
        churn_value destroy
        churn_service destroy
    }
}
proc ble_heap {} {dict get [esp info] heap_internal_free}
# The previous server is released in the network worker: try for up to 2 s.
for {set i 0} {[catch {ble_server create churn_ble -device_name DGX-Test}]} {incr i} {
    if {$i == 100} {error "BLE server not released"}
    after 20
}
try {
    ble_churn churn_ble 5
    set before [ble_heap]
    ble_churn churn_ble 100
    set grown [expr {$before - [ble_heap]}]
    if {$grown > 2048} {error "BLE entries keep memory while stopped: $grown bytes"}
    ble_service create live_service -server churn_ble -uuid 12345678-1234-5678-1234-56789abcde20
    ble_characteristic create live_value -service live_service -uuid 12345678-1234-5678-1234-56789abcde21 -max_size 512
    set before [ble_heap]
    churn_ble start
    live_value destroy
    live_service destroy
    churn_ble stop
    # Measured before any later destroy, which would free the entries itself.
    set grown [expr {$before - [ble_heap]}]
    if {$grown > 2048} {error "BLE entries keep memory after a stop: $grown bytes"}
    ble_churn churn_ble 50
    set grown [expr {$before - [ble_heap]}]
    if {$grown > 2048} {error "BLE entries keep memory after a stop and churn: $grown bytes"}
} finally {churn_ble destroy}
# Destroying a server while it starts, then making a new one.
for {set i 0} {[catch {ble_server create quick_ble -device_name DGX-Test}]} {incr i} {
    if {$i == 100} {error "BLE server not released"}
    after 20
}
after 1 {quick_ble destroy}
if {![catch {quick_ble start -timeout 5000}]} {error "BLE start survived destroy"}
for {set i 0} {[catch {ble_server create last_ble -device_name DGX-Test}]} {incr i} {
    if {$i == 100} {error "BLE server not released after destroy during start"}
    after 20
}
last_ble destroy
puts "BLE GATT memory of destroyed entries and destroy during start checks passed"
