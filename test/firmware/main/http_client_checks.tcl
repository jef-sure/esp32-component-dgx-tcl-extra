proc http_peer_request {} {
    for {set i 0} {$i < 300} {incr i} {
        set request [net_fixture http_result]
        if {$request ne {}} {return $request}
        after 10
    }
    error "HTTP test peer timed out"
}

check_invalid [catch {http_client create bad_client -timeout 0} message options] $options
http_client create fetch -max_body 8 -max_headers 512 -timeout 1000
try {
    check_invalid [catch {fetch request get ftp://127.0.0.1} message options] $options
    check_invalid [catch {fetch request get http://127.0.0.1 -headers {X-Test}} message options] $options
    check_invalid [catch {fetch request get http://127.0.0.1 -headers [list X-Test "bad\r\nInjected: yes"]} message options] $options
    set data [binary format H* 00ff807f]
    set reply "HTTP/1.1 201 Created\r\nContent-Type: application/octet-stream\r\nX-Test: first\r\nX-Test: second\r\nContent-Length: 4\r\nConnection: close\r\n\r\n"
    append reply $data
    net_fixture http_serve 8081 $reply
    set response [fetch request post http://127.0.0.1:8081/echo?x=1 -body $data -headers {Content-Type application/octet-stream X-Request test}]
    binary scan [dict get $response body] H* contents
    if {[dict get $response status] != 201 || $contents ne "00ff807f"} {error "HTTP client binary response"}
    set headers [dict get $response headers]
    if {[string first "X-Test: first\r\n" $headers] < 0 || [string first "X-Test: second\r\n" $headers] < 0} {error "HTTP client response headers"}
    set request [http_peer_request]
    if {![string match {POST /echo?x=1 HTTP/1.1*} $request] || [string first "X-Request: test\r\n" $request] < 0} {error "HTTP client request fields"}
    set start [expr {[string first "\r\n\r\n" $request] + 4}]
    binary scan [string range $request $start end] H* contents
    if {$contents ne "00ff807f"} {error "HTTP client request body"}

    set reply "HTTP/1.1 404 Not Found\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n4\r\n"
    append reply $data "\r\n2\r\nOK\r\n0\r\n\r\n"
    net_fixture http_serve 8081 $reply
    set response [fetch request get http://127.0.0.1:8081/absent]
    binary scan [dict get $response body] H* contents
    if {[dict get $response status] != 404 || $contents ne "00ff807f4f4b"} {error "HTTP client chunked 404 response"}
    http_peer_request

    net_fixture http_serve 8081 "HTTP/1.1 200 OK\r\nContent-Length: 100\r\nConnection: close\r\n\r\n"
    set response [fetch request head http://127.0.0.1:8081/large]
    if {[dict get $response status] != 200 || [dict get $response body] ne {}} {error "HTTP client HEAD response"}
    http_peer_request

    net_fixture http_serve 8081 "HTTP/1.1 302 Found\r\nLocation: /elsewhere\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
    set response [fetch request get http://127.0.0.1:8081/redirect]
    if {[dict get $response status] != 302 || [dict get $response body] ne {}} {error "HTTP client redirect response"}
    http_peer_request

    net_fixture http_serve 8081 "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nOK"
    set response [fetch request get http://127.0.0.1:8081/close]
    if {[dict get $response body] ne "OK"} {error "HTTP client close-delimited response"}
    http_peer_request

    net_fixture http_serve 8081 "HTTP/1.1 200 OK\r\nContent-Length: 9\r\nConnection: close\r\n\r\n012345678"
    if {![catch {fetch request get http://127.0.0.1:8081/large} message options] || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_INVALID_SIZE}} {error "HTTP client body limit"}
    http_peer_request

    net_fixture http_serve 8081 "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n9\r\n012345678\r\n0\r\n\r\n"
    if {![catch {fetch request get http://127.0.0.1:8081/large} message options] || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_INVALID_SIZE}} {error "HTTP client chunked body limit"}
    http_peer_request

    net_fixture http_serve 8081 "HTTP/1.1 200 OK\r\nX-Large: [string repeat x 600]\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
    if {![catch {fetch request get http://127.0.0.1:8081/large} message options] || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_INVALID_SIZE}} {error "HTTP client header limit"}
    http_peer_request

    if {![catch {fetch request get http://127.0.0.1:8082/closed}]} {error "HTTP client closed port accepted"}
    net_fixture http_serve 8081 "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nOK"
    set response [fetch request get http://127.0.0.1:8081/reopen]
    if {[dict get $response body] ne "OK"} {error "HTTP client reuse after error"}
    http_peer_request
} finally {
    fetch destroy
}
http_client create slow_fetch -timeout 100
try {
    net_fixture http_serve 8081 "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nOK" -delay 300
    set http_heartbeat 0
    after 10 {set http_heartbeat 1}
    if {![catch {slow_fetch request get http://127.0.0.1:8081/slow} message options] || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_TIMEOUT}} {error "HTTP client timeout"}
    if {!$http_heartbeat} {error "HTTP client blocked another script"}
    catch {http_peer_request}
} finally {
    slow_fetch destroy
}
http_client create cancelled_fetch -timeout 1000
net_fixture http_serve 8081 "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nOK" -delay 300
after 20 {cancelled_fetch destroy}
if {![catch {cancelled_fetch request get http://127.0.0.1:8081/cancel}]} {error "HTTP request succeeded after destruction"}
catch {http_peer_request}
puts "HTTP client binary POST, headers, chunked 404, HEAD, redirect, limits and reopen passed"
