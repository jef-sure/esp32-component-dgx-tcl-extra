tcp_socket create listener
tcp_socket create tcp_test_client
try {
    check_invalid [catch {listener listen -port -1} message options] $options
    listener listen -address 127.0.0.1 -port 0
    set port [dict get [listener local] port]
    tcp_test_client connect 127.0.0.1 $port -timeout 2000
    listener accept accepted_tcp -timeout 1000
    try {
        set data [binary format H* 00ff807f]
        if {[tcp_test_client write $data] != 4} {error "TCP send"}
        binary scan [accepted_tcp read 4 -timeout 1000] H* actual
        if {$actual ne "00ff807f"} {error "TCP binary receive"}
        accepted_tcp write OK
        if {[tcp_test_client read 2 -timeout 1000] ne "OK"} {error "TCP return data"}
        tcp_test_client close
        if {[accepted_tcp read 1 -timeout 1000] ne {} || ![accepted_tcp eof]} {error "TCP EOF"}
    } finally {accepted_tcp destroy}
    # A socket closed with unread data resets the connection. What came before
    # the reset is the result of the read, and the error is that of the next.
    tcp_test_client connect 127.0.0.1 $port -timeout 2000
    listener accept resetting_tcp -timeout 1000
    try {
        tcp_test_client write unread
        after 50
        resetting_tcp write partial
        resetting_tcp close
        if {[tcp_test_client read 100 -timeout 1000] ne "partial"} {error "TCP data before a reset"}
        if {![catch {tcp_test_client read 100 -timeout 1000}]} {error "TCP reset"}
        tcp_test_client close
    } finally {resetting_tcp destroy}
    listener close
    listener listen -address 127.0.0.1 -port 0
} finally {
    tcp_test_client destroy
    listener destroy
}
puts "TCP listen, connect, binary transfer, EOF, reset and reopen checks passed"
