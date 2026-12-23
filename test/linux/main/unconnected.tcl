# No DGX_UART<n>: a UART opens and nothing is connected to it, as on a board without wires.
proc check_invalid {status options} {
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_INVALID_ARG}} {
        error "expected ESP_ERR_INVALID_ARG, got $status $options"
    }
}
check_invalid [catch {uart create bad -port -1 -tx 1 -rx 2} message options] $options
check_invalid [catch {uart create bad -port 1} message options] $options
check_invalid [catch {uart create bad -port 1 -tx 3 -rx 3} message options] $options
check_invalid [catch {uart create bad -port 1 -tx 1 -rx 2 -bits 9} message options] $options
uart create open -port 1 -tx 1 -rx 2 -baud 9600
if {[open write hello] != 5 || [open available] != 0 || [open read 1 -timeout 20] ne {}} {error "an open line"}
open destroy

buffer create cells -size 5
cells fill [binary format H* 0102]
if {[cells sum] != 7} {error "buffer"}
cells destroy
if {[clock format 0 -gmt true -format {%Y-%m-%d %H:%M:%S}] ne "1970-01-01 00:00:00"} {error "UTC clock format"}
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
if {[clock format 0 -format {%H:%M}] ne "01:00"} {error "local clock format"}
if {[clock seconds] < 1767225600} {error "the time of the computer"}
