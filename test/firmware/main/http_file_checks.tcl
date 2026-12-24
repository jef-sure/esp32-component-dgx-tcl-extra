# A file of the pack as the body of a response: www/index.html, its type by its name.
http_server create file_web -port 8080
try {
    net_fixture http_start 8080 "GET /index.html HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"
    set request [file_web wait -timeout 3000]
    check_invalid [catch {file_web respond [dict get $request id] -body x -pack &res -file www/index.html} message options] $options
    expect_code [catch {file_web respond [dict get $request id] -pack &res -file www/none.html} message options] $options ESP_ERR_NOT_FOUND "no such file"
    check_invalid [catch {file_web respond [dict get $request id] -pack &res} message options] $options
    foreach status {204 304} {
        check_invalid [catch {file_web respond [dict get $request id] -status $status -pack &res -file www/index.html} message options] $options
    }
    file_web respond [dict get $request id] -pack &res -file www/index.html
    for {set i 0} {$i < 300} {incr i} {
        set response [net_fixture http_result]
        if {$response ne {}} break
        after 10
    }
    set end [string first "\r\n\r\n" $response]
    set head [string range $response 0 $end]
    if {![string match {HTTP/1.1 200 *} $head] || ![string match -nocase {*Content-Type: text/html*} $head]} {
        error "the head of a file: $head"
    }
    if {[string range $response [expr {$end + 4}] end] ne [romfs read &res www/index.html]} {error "the body of a file"}
    # HEAD: the head alone, with the length of the body; an empty file
    foreach {method file what} {HEAD www/index.html head GET www/empty.css empty} {
        net_fixture http_start 8080 "$method /x HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"
        set request [file_web wait -timeout 3000]
        file_web respond [dict get $request id] -pack &res -file $file
        for {set i 0} {$i < 300} {incr i} {
            set response [net_fixture http_result]
            if {$response ne {}} break
            after 10
        }
        set size [string length [romfs read &res $file]]
        if {![string match -nocase "HTTP/1.1 200 *Content-Length: $size\r\n*" $response] || ![string match "*\r\n\r\n" $response]} {
            error "the answer, $what: $response"
        }
    }
    # a pack that is not mapped: the same head and body, for HTTP/1.0 too, and a file that cannot be read to its end
    foreach {method version pack file what} {
        GET 1.1 &res_read sounds/beep.wav whole GET 1.0 &res_read sounds/beep.wav whole GET 1.1 &res_read www/empty.css whole
        HEAD 1.1 &res_read sounds/beep.wav head GET 1.1 &res_cut sounds/beep.wav cut GET 1.1 &res_read www/index.html whole
    } {
        net_fixture http_start 8080 "$method /x HTTP/$version\r\nHost: localhost\r\nConnection: close\r\n\r\n"
        set request [file_web wait -timeout 3000]
        set failed [catch {file_web respond [dict get $request id] -pack $pack -file $file} message]
        if {$failed != ($what eq "cut")} {error "a pack read in pieces, $file, $what: $message"}
        for {set i 0} {$i < 300} {incr i} {
            set response [net_fixture http_result]
            if {$response ne {}} break
            after 10
        }
        set body [romfs read &res $file -bytes]
        set end [string first "\r\n\r\n" $response]
        set head [string range $response 0 [expr {$end + 1}]]
        set got [string range $response [expr {$end + 4}] end]
        if {![string match -nocase "HTTP/1.1 200 *Content-Length: [string length $body]\r\n*" $head] || [string match -nocase *chunked* $head]} {
            error "the head of a pack read in pieces: $head"
        }
        switch $what {
            whole {set right [expr {$got eq $body}]}
            head {set right [expr {$got eq {}}]}
            cut {set right [expr {$got eq [string range $body 0 1023]}]}
        }
        if {!$right} {error "the body of a pack read in pieces, $file, $what: [string length $got] bytes"}
    }
} finally {
    file_web destroy
}
puts "HTTP file of a pack checks passed"
