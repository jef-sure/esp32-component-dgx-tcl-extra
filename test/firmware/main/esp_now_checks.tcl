proc check_radio {name status options} {
    if {$status != 1 || [lindex [dict get $options -errorcode] 1] ne $name} {error "expected $name, got $status $options"}
}
check_radio ESP_ERR_INVALID_ARG [catch {esp_now create bad -queue 0} message options] $options
check_radio ESP_ERR_INVALID_ARG [catch {esp_now create bad -channel 300} message options] $options
esp_now create air
try {
    if {[string length [air mac]] != 17 || [air channel] < 1} {error "ESP-NOW address or channel"}
    check_radio ESP_ERR_INVALID_STATE [catch {esp_now create second} message options] $options
    foreach mac {{} 02:00:00:00:00 02:00:00:00:00:0g 02-00-00-00-00-01 02:00:00:00:00:011} {
        check_radio ESP_ERR_INVALID_ARG [catch {air add_peer $mac} message options] $options
    }
    check_radio ESP_ERR_INVALID_ARG [catch {air add_peer 02:00:00:00:00:01 -key short} message options] $options
    check_radio ESP_ERR_ESPNOW_NOT_FOUND [catch {air send 02:00:00:00:00:01 a} message options] $options
    check_radio ESP_ERR_INVALID_ARG [catch {air send ff:ff:ff:ff:ff:ff {}} message options] $options
    check_radio ESP_ERR_INVALID_ARG [catch {air send ff:ff:ff:ff:ff:ff [string repeat x 251]} message options] $options
    if {![air send ff:ff:ff:ff:ff:ff everybody]} {error "ESP-NOW broadcast"}
    air add_peer 02:00:00:00:00:01
    check_radio ESP_ERR_ESPNOW_EXIST [catch {air add_peer 02:00:00:00:00:01} message options] $options
    if {[air send 02:00:00:00:00:01 [string repeat x 250]]} {error "a packet delivered to nobody"}
    air remove_peer 02:00:00:00:00:01
    check_radio ESP_ERR_ESPNOW_NOT_FOUND [catch {air remove_peer 02:00:00:00:00:01} message options] $options
    air add_peer 02:00:00:00:00:01 -key 0123456789abcdef
    # another chip may be on the air
    set packet [air receive -timeout 50]
    if {[dict size $packet] ni {0 4} || [air lost] < 0} {error "ESP-NOW receive"}
} finally {
    air destroy
}
for {set i 0} {$i < 5} {incr i} {
    esp_now create air -channel 3
    air destroy
}
puts "ESP-NOW checks passed"
