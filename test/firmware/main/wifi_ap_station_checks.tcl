# The driver serves the access point, a station and ESP-NOW; it stops with the last of them.
set names {wifi_ap point wifi_station shared_station esp_now air}
foreach {made ended} {
    {wifi_ap wifi_station} {wifi_ap wifi_station}
    {wifi_ap wifi_station} {wifi_station wifi_ap}
    {wifi_station wifi_ap} {wifi_ap wifi_station}
    {wifi_station wifi_ap} {wifi_station wifi_ap}
    {wifi_ap esp_now} {wifi_ap esp_now}
    {esp_now wifi_ap} {esp_now wifi_ap}
    {wifi_station wifi_ap esp_now} {wifi_station wifi_ap esp_now}
    {wifi_ap wifi_station esp_now} {wifi_ap wifi_station esp_now}
} {
    foreach class $made {
        switch $class {
            wifi_ap {wifi_ap create point -ssid DGX-Test -password point-2027}
            wifi_station {wifi_station create shared_station}
            esp_now {esp_now create air}
        }
    }
    foreach class $ended {
        if {[info commands air] ne {} && ![air send ff:ff:ff:ff:ff:ff everybody]} {error "$made: ESP-NOW"}
        if {[info commands shared_station] ne {}} {shared_station scan -limit 1}
        if {[info commands point] ne {}} {point ip}
        [dict get $names $class] destroy
    }
}
puts "Access point beside the other users passed"
