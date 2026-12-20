# Configure the credentials of the network before building the example.
set network_ssid {}
set network_password {}
if {$network_ssid eq {}} {
    puts "Set network_ssid and network_password in the lesson script"
    return
}
wifi_station create wifi
wifi connect -ssid $network_ssid -password $network_password
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
sntp create ntp -server pool.ntp.org
ntp wait -timeout 20000
while {1} {
    puts [clock format [clock seconds] -format {%Y-%m-%d %H:%M:%S}]
    after 1000
}
