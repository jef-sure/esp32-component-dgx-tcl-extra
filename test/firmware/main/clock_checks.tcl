if {[clock format 0 -gmt true -format {%Y-%m-%d %H:%M:%S}] ne "1970-01-01 00:00:00"} {error "UTC clock format"}
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
if {[clock format 0 -format {%H:%M}] ne "01:00"} {error "local clock format"}
if {[clock format 0 -format {}] ne {}} {error "empty clock format"}
check_invalid [catch {sntp create bad_sntp -server {}} message options] $options
puts "Clock checks passed"
