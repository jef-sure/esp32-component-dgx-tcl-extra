wifi_station create radio
try {
    if {[radio connected]} {error "new Wi-Fi station is connected"}
    check_invalid [catch {radio scan -limit 0} message options] $options
    check_invalid [catch {radio connect -ssid {}} message options] $options
    if {![catch {wifi_station create duplicate}]} {error "second Wi-Fi station was created"}
    set networks [radio scan]
    if {[llength $networks] % 4 != 0} {error "bad scan result"}
} finally {
    radio destroy
}
for {set i 0} {$i < 5} {incr i} {
    wifi_station create radio
    radio destroy
}
puts "Wi-Fi station checks passed"
