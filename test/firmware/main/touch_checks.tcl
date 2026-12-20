check_invalid [catch {touch create invalid_touch -pin -1} message options] $options
puts "Touch constructor checks passed"
