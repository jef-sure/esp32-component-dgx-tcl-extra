# The access point of the two-board check: a page for any name, asked by wifi_ap_client.tcl on the other board.
oo::class create door {
    superclass wifi_ap
    variable joined left
    constructor {args} {
        set joined 0
        set left 0
        next {*}$args
    }
    method on_join {mac} {
        incr joined
        puts "$mac has joined"
    }
    method on_leave {mac} {
        incr left
        puts "$mac has left"
    }
    method seen {} {list $joined $left}
}
door create point -ssid DGX-Point -password point-2027 -address 10.7.1.1 -channel 11 -notify
captive_dns create names -address [point ip]
http_server create web
puts "POINT READY [point ip], channel [point channel]"
while 1 {
    set request [web wait]
    set path [dict get $request path]
    switch $path {
        /clients {set body [point clients]}
        /seen {set body [point seen]}
        /scan {
            # a station beside the access point, while the client is connected
            wifi_station create around
            set body [expr {[llength [around scan]] / 4}]
            around destroy
        }
        default {set body "page of $path"}
    }
    puts "$path: $body"
    catch {web respond [dict get $request id] -body $body}
    if {$path eq "/end"} break
}
after 1000
web destroy
names destroy
point destroy
puts "POINT CHECKS PASSED"
