http_server create ws_server -port 8084 -ws_path /ws
websocket_client create ws_client -uri ws://127.0.0.1:8084/ws -max_message 4096
try {
    if {![catch {websocket_client create invalid_ws -uri http://localhost}]} {error "WebSocket URI validation"}
    for {set cycle 0} {$cycle < 2} {incr cycle} {
        ws_client connect
        if {![ws_client connected]} {error "WebSocket connection"}
        set event [ws_client wait -timeout 1000]
        if {[dict get $event event] ne "open"} {error "WebSocket client open"}
        set event [ws_server ws_wait -timeout 1000]
        set id [dict get $event client]
        ws_client send [binary format H* 00ff807f] -type binary
        set event [ws_server ws_wait -timeout 1000]
        binary scan [dict get $event data] H* contents
        if {$contents ne "00ff807f"} {error "WebSocket client binary send"}
        ws_server ws_send $id [string repeat x 2048]
        set event [ws_client wait -timeout 1000]
        if {[dict get $event data] ne [string repeat x 2048]} {error "WebSocket long message"}
        ws_server ws_send $id {} -type binary
        set event [ws_client wait -timeout 1000]
        if {[dict get $event type] ne "binary" || [dict get $event data] ne {}} {error "WebSocket empty message"}
        if {[ws_client wait -timeout 10] ne {}} {error "WebSocket wait timeout"}
        ws_client disconnect
        if {[ws_client connected] || [dict get [ws_client wait -timeout 1000] event] ne "close"} {error "WebSocket client disconnect"}
        if {[dict get [ws_server ws_wait -timeout 1000] event] ne "close"} {error "WebSocket server disconnect"}
    }
    if {[ws_client lost] != 0} {error "WebSocket client event loss"}
} finally {
    ws_client destroy
    ws_server destroy
}
puts "WebSocket client loopback checks passed"
