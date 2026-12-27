proc check_sensor {name status options} {
    if {$status != 1 || [lindex [dict get $options -errorcode] 1] ne $name} {error "expected $name, got $status $options"}
}
check_sensor ESP_ERR_INVALID_ARG [catch {ds18b20 create bad} message options] $options
check_sensor ESP_ERR_INVALID_ARG [catch {ds18b20 create bad -pin 4 -resolution 13} message options] $options
check_sensor ESP_ERR_INVALID_ARG [catch {ds18b20 create bad -pin 4 -resolution 8} message options] $options
puts "DS18B20 constructor checks passed"
