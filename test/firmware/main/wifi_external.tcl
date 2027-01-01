# The preceding file supplies network_ssid and network_password.
if {![info exists network_ntp_server]} {set network_ntp_server pool.ntp.org}
proc connect_checked {ssid password} {
    if {[catch {radio connect -ssid $ssid -password $password -timeout 25000} message options]} {
        puts "Wi-Fi connection failed: $message, reason [radio reason]"
        return -options $options $message
    }
}
wifi_station create radio
try {
    connect_checked $network_ssid $network_password
    if {![radio connected]} {error "Wi-Fi station has no address"}
    puts "Wi-Fi connected: [radio ip]"
    radio disconnect
    after 100
    connect_checked $network_ssid $network_password
    puts "Wi-Fi reconnected: [radio ip]"

    sntp create external_ntp -server $network_ntp_server
    try {
        if {[catch {external_ntp wait -timeout 60000} message]} {
            puts "FAIL external SNTP: $message"
        } else {
            puts "PASS external SNTP: [clock format [clock seconds] -timezone UTC]"
        }
    } finally {
        external_ntp destroy
    }

    set mac [string map {: {}} [dict get [esp info] mac]]
    set hostname "dgx-test-[string range $mac end-5 end]"
    http_server create web -port 8080
    try {
        mdns create names -hostname $hostname
        try {
            names add_service _http 8080
            puts "NETWORK READY [radio ip] $hostname.local 8080"
            while {1} {
                set req [web wait -timeout 120000]
                if {$req eq {}} {error "No HTTP request before deadline"}
                set id [dict get $req id]
                set method [dict get $req method]
                set path [dict get $req path]
                puts "HTTP request $method $path"
                if {$method eq "GET" && $path eq "/health"} {
                    web respond $id -body OK
                } elseif {$method eq "POST" && $path eq "/echo"} {
                    web respond $id -type application/octet-stream -body [dict get $req body]
                } elseif {$method eq "GET" && $path eq "/clock"} {
                    web respond $id -body [clock seconds]
                } elseif {$method eq "GET" && $path eq "/done"} {
                    web respond $id -body OK
                    # Let TCP deliver the final response before stopping Wi-Fi.
                    after 1000
                    break
                } else {
                    web respond $id -status 404 -body {Not found}
                }
            }
        } finally {
            names destroy
        }
    } finally {
        web destroy
    }
    radio disconnect
} finally {
    radio destroy
}
puts "EXTERNAL NETWORK TEST FINISHED"
