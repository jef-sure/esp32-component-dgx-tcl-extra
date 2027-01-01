# The access point alone and beside the other users of the radio, created and destroyed in any order.
proc check_state {failed options} {
    if {!$failed || [lindex [dict get $options -errorcode] 1] ne "ESP_ERR_INVALID_STATE"} {error "not refused: $options"}
}
foreach wrong {
    {}
    {-ssid {}}
    {-ssid DGX-Test -password short}
    {-ssid DGX-Test -channel 15}
    {-ssid DGX-Test -max_clients 0}
    {-ssid DGX-Test -address 10.0.0}
    {-ssid DGX-Test -address 10.0.0.0}
    {-ssid DGX-Test -address 10.0.0.256}
    {-ssid DGX-Test -address host}
    {-ssid DGX-Test -attach}
} {
    check_invalid [catch {wifi_ap new {*}$wrong} message options] $options
}
check_invalid [catch {wifi_ap create point -ssid [string repeat s 33]} message options] $options
check_invalid [catch {wifi_ap create point -ssid DGX-Test -password [string repeat p 64]} message options] $options

wifi_ap create point -ssid DGX-Test -password point-2027 -channel 6 -notify
if {[point channel] != 6 || [point clients] ne {}} {error "a new access point: [point channel], [point clients]"}
puts "Access point at [point ip]"
check_state [catch {wifi_ap create other -ssid DGX-Other} message options] $options
point destroy
for {set i 0} {$i < 5} {incr i} {
    wifi_ap create point -ssid DGX-Test -address 10.7.$i.1
    if {[dict get [esp info] chip] ne "linux" && [point ip] ne "10.7.$i.1"} {error "the address is [point ip]"}
    point destroy
}
puts "Access point checks passed"
