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
