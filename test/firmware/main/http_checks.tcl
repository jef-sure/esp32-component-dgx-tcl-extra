check_invalid [catch {http_server create bad_http -port 0} message options] $options
http_server create web -port 8080
try {
    if {[web wait -timeout 0] ne {}} {error "unexpected HTTP request"}
    check_invalid [catch {web respond 0 -status 100} message options] $options
    if {![catch {web respond 0}]} {error "response accepted without a request"}
} finally {
    web destroy
}
http_server create web -port 8080
web destroy
puts "HTTP server checks passed"
