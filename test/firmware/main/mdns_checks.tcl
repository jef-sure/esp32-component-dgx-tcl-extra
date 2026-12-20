check_invalid [catch {mdns create bad_mdns -hostname bad.local} message options] $options
mdns create test_mdns -hostname dgx-test
try {
    test_mdns add_service _http 8080
    test_mdns remove_service _http
} finally {
    test_mdns destroy
}
mdns create test_mdns -hostname dgx-test
test_mdns destroy
puts "mDNS hostname, service and reopen checks passed"
