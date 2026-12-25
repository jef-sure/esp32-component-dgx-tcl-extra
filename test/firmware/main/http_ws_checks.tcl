http_server create ws_web -port 8083 -ws_path /ws
tcp_socket create ws_peer
tcp_socket create ws_plain
tcp_socket create ws_closer
try {
    ws_plain connect 127.0.0.1 8083
    ws_plain write "GET /ws HTTP/1.1\r\nHost: localhost\r\n\r\n"
    set reply [ws_plain read 12 -timeout 1000]
    if {$reply ne "HTTP/1.1 400"} {error "WebSocket path without upgrade"}
    ws_plain close
    if {[ws_web ws_wait -timeout 100] ne {} || [ws_web ws_clients] ne {}} {error "WebSocket session without upgrade"}
    ws_peer connect 127.0.0.1 8083
    ws_peer write "GET /ws HTTP/1.1\r\nHost: localhost\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n"
    set headers {}
    for {set i 0} {$i < 1024 && [string first "\r\n\r\n" $headers] < 0} {incr i} {
        set byte [ws_peer read 1 -timeout 1000]
        if {$byte eq {}} break
        append headers $byte
    }
    if {![string match {HTTP/1.1 101*} $headers]} {error "WebSocket handshake"}
    set event [ws_web ws_wait -timeout 1000]
    if {[dict get $event event] ne "open"} {error "WebSocket open event"}
    set client [dict get $event client]
    if {[ws_web ws_clients] ne [list $client]} {error "WebSocket clients"}
    # A PONG with data between the fragments must neither close the connection
    # nor interrupt the message.
    ws_peer write [binary format H* 02820102030401fd8a8201020304696b808201020304817d]
    set event [ws_web ws_wait -timeout 1000]
    binary scan [dict get $event data] H* contents
    if {[dict get $event event] ne "message" || [dict get $event type] ne "binary" || $contents ne "00ff807f"} {error "WebSocket fragmented data"}
    ws_web ws_send $client [binary format H* 00ff807f] -type binary
    binary scan [ws_peer read 6 -timeout 1000] H* contents
    if {$contents ne "820400ff807f"} {error "WebSocket pushed data"}
    # Messages go while an HTTP request waits for its answer: one whose body is
    # still on its way, one not taken by wait yet, and one taken.
    ws_plain connect 127.0.0.1 8083
    ws_plain write "POST /slow HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\nab"
    after 50
    after 100 {ws_plain write cd}
    ws_web ws_send $client body
    after 50
    ws_web ws_send $client held
    set request [ws_web wait -timeout 1000]
    if {[dict get $request body] ne "abcd"} {error "HTTP request beside WebSocket"}
    ws_web ws_send $client taken
    ws_web respond [dict get $request id] -body done
    if {[ws_peer read 19 -timeout 1000] ne "\x81\x04body\x81\x04held\x81\x05taken"} {error "WebSocket messages beside an HTTP request"}
    if {[ws_plain read 12 -timeout 1000] ne "HTTP/1.1 200"} {error "HTTP answer beside WebSocket"}
    ws_plain close
    # A PING is answered with a PONG carrying its data.
    ws_peer write [binary format H* 8982010203046e69]
    binary scan [ws_peer read 4 -timeout 1000] H* contents
    if {$contents ne "8a026f6b"} {error "WebSocket PING answer"}
    ws_peer write [binary format H* 818200000000c328]
    set event [ws_web ws_wait -timeout 1000]
    if {[dict get $event event] ne "close" || [ws_web ws_clients] ne {}} {error "WebSocket invalid UTF-8 text"}
    ws_peer close
    # A client that closes with CLOSE 1000 gets an empty CLOSE and the session ends.
    ws_closer connect 127.0.0.1 8083
    ws_closer write "GET /ws HTTP/1.1\r\nHost: localhost\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n"
    set headers {}
    for {set i 0} {$i < 1024 && [string first "\r\n\r\n" $headers] < 0} {incr i} {
        set byte [ws_closer read 1 -timeout 1000]
        if {$byte eq {}} break
        append headers $byte
    }
    if {![string match {HTTP/1.1 101*} $headers]} {error "WebSocket second handshake"}
    set event [ws_web ws_wait -timeout 1000]
    if {[dict get $event event] ne "open"} {error "WebSocket second open event"}
    ws_closer write [binary format H* 88820102030402ea]
    binary scan [ws_closer read 2 -timeout 1000] H* contents
    if {$contents ne "8800"} {error "WebSocket CLOSE answer: $contents"}
    set event [ws_web ws_wait -timeout 1000]
    if {[dict get $event event] ne "close" || [ws_web ws_clients] ne {}} {error "WebSocket CLOSE event"}
    ws_closer close
    if {![catch {ws_web ws_send $client stale}]} {error "WebSocket stale client"}
    if {[ws_web ws_lost] != 0} {error "WebSocket events lost"}
} finally {
    ws_plain destroy
    ws_closer destroy
    ws_peer destroy
    ws_web destroy
}
puts "HTTP WebSocket handshake, fragmentation, control frames, push, messages beside a request, invalid text and close checks passed"
