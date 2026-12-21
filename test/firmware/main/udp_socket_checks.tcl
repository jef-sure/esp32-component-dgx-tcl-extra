udp_socket create udp_sender -address 127.0.0.1
udp_socket create udp_receiver -address 127.0.0.1
try {
    set port [dict get [udp_receiver local] port]
    set data [binary format H* 00ff807f]
    if {[udp_sender send 127.0.0.1 $port $data] != 4} {error "UDP send size"}
    set packet [udp_receiver receive -timeout 1000]
    binary scan [dict get $packet data] H* contents
    if {$contents ne "00ff807f" || [dict get $packet address] ne "127.0.0.1"} {error "UDP binary receive"}
    udp_sender send 127.0.0.1 $port {}
    set packet [udp_receiver receive -timeout 1000]
    if {$packet eq {} || [dict get $packet data] ne {}} {error "UDP empty datagram"}
    udp_sender send 127.0.0.1 $port abcd
    if {![catch {udp_receiver receive -max_size 2 -timeout 1000}]} {error "UDP truncation"}
    if {[udp_receiver receive -timeout 5] ne {}} {error "UDP timeout"}
} finally {
    udp_sender destroy
    udp_receiver destroy
}
puts "UDP binary, empty datagram, truncation and timeout checks passed"
