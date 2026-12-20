check_invalid [catch {http_server create bad_http -port 0} message options] $options
http_server create web -port 8080
try {
    if {[web wait -timeout 0] ne {}} {error "unexpected HTTP request"}
    check_invalid [catch {web respond 0 -status 100} message options] $options
    if {![catch {web respond 0}]} {error "response accepted without a request"}
    set packet "POST /echo?counter=9 HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\nConnection: close\r\n\r\n"
    append packet [binary format H* 00ff807f]
    net_fixture http_start 8080 $packet
    set request [web wait -timeout 3000]
    if {[dict get $request method] ne "POST" || [dict get $request path] ne "/echo" || [dict get $request query] ne "counter=9"} {
        error "HTTP request fields"
    }
    binary scan [dict get $request body] H* contents
    if {$contents ne "00ff807f"} {error "HTTP request body"}
    set id [dict get $request id]
    web respond $id -status 201 -type application/octet-stream -body [dict get $request body]
    if {![catch {web respond $id}]} {error "second HTTP response accepted"}
    for {set i 0} {$i < 300} {incr i} {
        set response [net_fixture http_result]
        if {$response ne {}} break
        after 10
    }
    if {$response eq {}} {error "HTTP client timed out"}
    set end [string first "\r\n\r\n" $response]
    if {$end < 0 || ![string match {HTTP/1.1 201 *} [string range $response 0 $end]]} {error "HTTP response headers"}
    binary scan [string range $response [expr {$end + 4}] end] H* contents
    if {$contents ne "00ff807f"} {error "HTTP response body"}
    puts "HTTP POST and binary response passed"
} finally {
    web destroy
}
http_server create web -port 8080
web destroy
puts "HTTP server checks passed"
