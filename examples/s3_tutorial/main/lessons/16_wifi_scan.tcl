wifi_station create wifi
try {
    while {1} {
        puts "Scanning Wi-Fi networks"
        set networks [wifi scan]
        puts "Found [expr {[llength $networks] / 4}] networks"
        foreach {ssid rssi channel auth} $networks {
            puts [format "%s  %d dBm  channel %d  %s" $ssid $rssi $channel $auth]
        }
        after 5000
    }
} finally {
    wifi destroy
}
