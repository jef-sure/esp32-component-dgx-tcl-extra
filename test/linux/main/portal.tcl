# The page of an access point: the DNS, the web server and a client in one program.
wifi_ap create point -ssid DGX-Portal
captive_dns create names -address 127.0.0.1 -port 8053
http_server create web -port 8091 -control_port 32791
proc serve_pages {} {
    while 1 {
        set request [web wait]
        if {$request eq {}} return
        web respond [dict get $request id] -body "page of [dict get $request path]"
    }
}
after 0 {catch serve_pages}
udp_socket create asker
http_client create browser
for {set i 0} {$i < 5} {incr i} {
    asker send 127.0.0.1 8053 [binary format SSSSSSca3cSS $i 0x0100 1 0 0 0 3 any 0 1 1]
    binary scan [dict get [asker receive -timeout 3000] data] H* answer
    if {[string range $answer end-7 end] ne "7f000001"} {error "the answer of the DNS: $answer"}
    set page [browser request get http://127.0.0.1:8091/$i]
    if {[dict get $page body] ne "page of /$i"} {error "the page: $page"}
}
puts "pages given"
browser destroy
asker destroy
web destroy
names destroy
point destroy
puts "Portal checks passed"
