check_invalid [catch {mdns create bad_mdns -hostname bad.local} message options] $options
puts "mDNS constructor checks passed"
