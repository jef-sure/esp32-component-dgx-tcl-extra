# A server for run.py, which is a client slower than the program, one that leaves early, and a server of HTTPS.
http_server create web -port 8090 -control_port 32790
set body [string repeat 0123456789 400000]
set end 0
while {!$end} {
    set request [web wait]
    set id [dict get $request id]
    switch [dict get $request path] {
        /big {catch {web respond $id -body $body}}
        /fetch {
            http_client create fetch -ca [dict get $request body] -timeout 5000
            if {[catch {fetch request get https://localhost:[dict get $request query]/} response]} {
                web respond $id -status 502 -body $response
            } else {
                web respond $id -body [dict get $response body]
            }
            fetch destroy
        }
        /end {
            web respond $id
            set end 1
        }
    }
}
web destroy
puts "OUTSIDE DONE"
