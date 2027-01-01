# The other board of wifi_ap_point.tcl: joins its access point, by a wrong password first.
proc get {path} {
    set answer [board request get http://any.name.example$path]
    if {[dict get $answer status] != 200} {error "$path: $answer"}
    return [dict get $answer body]
}
wifi_station create radio
if {![catch {radio connect -ssid DGX-Point -password wrong-2027 -timeout 8000}]} {error "joined by a wrong password"}
puts "a wrong password: reason [radio reason]"
radio connect -ssid DGX-Point -password point-2027 -timeout 30000
if {![string match 10.7.1.* [radio ip]]} {error "the address [radio ip]"}
puts "joined, [radio ip]"
udp_socket create asker
asker send 10.7.1.1 53 [binary format SSSSSSca3cSS 7 0x0100 1 0 0 0 3 any 0 1 1]
binary scan [dict get [asker receive -timeout 3000] data] H* answer
asker destroy
if {[string range $answer end-7 end] ne "0a070101"} {error "the answer of the DNS: $answer"}
# the name is asked of the access point, which gives its own address for any
http_client create board
if {[get /hello] ne "page of /hello"} {error "the page"}
lassign [get /clients] mac ip rssi
if {$ip ne [radio ip] || $rssi >= 0} {error "the clients: $mac $ip $rssi"}
puts "seen as $mac $ip, $rssi dBm"
puts "networks around the access point: [get /scan]"
# an access point of this board beside its station takes the channel of the other one
wifi_ap create own -ssid DGX-Second -password second-2027 -address 10.7.2.1
after 1000
if {![radio connected] || [own channel] != 11} {error "the station beside an access point: channel [own channel]"}
if {[get /hello] ne "page of /hello"} {error "the page beside an access point"}
own destroy
if {[get /hello] ne "page of /hello"} {error "the page after the access point"}
radio disconnect
after 500
radio connect -ssid DGX-Point -password point-2027 -timeout 30000
lassign [get /seen] joined left
if {$joined < 2 || $left < 1} {error "the callbacks: $joined $left"}
get /end
board destroy
radio destroy
puts "CLIENT CHECKS PASSED"
