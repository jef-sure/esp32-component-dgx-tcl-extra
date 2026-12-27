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
proc check_scan {expected text args} {
    set got [clock scan $text -options {*}$args]
    if {$got != $expected} {error "clock scan $text $args: $got"}
}
proc refuse_scan {code text args} {
    if {![catch {clock scan $text -options {*}$args} message]} {error "clock scan accepted $text $args"}
    if {![string match "*$code*" $message]} {error "clock scan $text $args: $message"}
}
set iso {%Y-%m-%d %H:%M:%S}
check_scan 0 {1970-01-01 00:00:00} -format $iso -gmt 1
check_scan -3600 {1970-01-01 00:00:00} -format $iso
check_scan 1798372800 {2026-12-27 12:00:00} -format $iso -gmt 1
check_scan 1798369200 {2026-12-27 12:00:00} -format $iso
check_scan 1782554400 {2026-06-27 12:00:00} -format {%F %T}
check_scan 951782400 {29 Feb 2000} -format {%d %b %Y} -gmt 1
check_scan 784111777 {Sun, 06 Nov 1994 08:49:37 GMT} -format {%a, %d %b %Y %T GMT} -gmt 1
check_scan 1798372800 {2026-12-27T14:30:00+02:30} -format {%FT%T%z}
check_scan 1798372800 {2026-12-27T12:00:00Z} -format {%FT%T%z}
check_scan 1798372800 {2026-12-27 07:00 -0500} -format {%F %R %z}
check_scan 1798329900 {december 27 26, 12:05 am} -format {%B %e %y, %I:%M %p} -gmt 1
check_scan 1798373100 {December 27 26, 12:05 PM} -format {%B %e %y, %I:%M %p} -gmt 1
check_scan 1798372800 1798372800 -format %s
check_scan 2147483647 {2038-01-19 03:14:07} -format $iso -gmt 1
check_scan -2147483648 {1901-12-13 20:45:52} -format $iso -gmt 1
# the hour that comes twice is the first one, the hour that is skipped goes on after the change
check_scan 1792888200 {2026-10-25 02:30:00} -format $iso
check_scan 1774747800 {2026-03-29 02:30:00} -format $iso
# what is not in the pattern: the date of today, the start of the day or of the year
set today [clock format [clock seconds] -format %F]
if {[clock format [clock scan 07:15 -format %H:%M] -format {%F %T}] ne "$today 07:15:00"} {error "clock scan of today"}
check_scan 1767225600 2026 -format %Y -gmt 1
refuse_scan ESP_ERR_INVALID_ARG {2026-02-29} -format %F
refuse_scan ESP_ERR_INVALID_ARG {1900-02-29} -format %F
refuse_scan ESP_ERR_INVALID_ARG {2026-13-01} -format %F
refuse_scan ESP_ERR_INVALID_ARG {2026-12-27 10:00} -format %F
refuse_scan ESP_ERR_INVALID_ARG {2026-12} -format %F
refuse_scan ESP_ERR_INVALID_ARG {24:00} -format %R
refuse_scan ESP_ERR_INVALID_ARG {} -format %s
refuse_scan ESP_ERR_INVALID_SIZE 2147483648 -format %s
refuse_scan ESP_ERR_INVALID_SIZE {2038-01-19 03:14:08} -format $iso -gmt 1
refuse_scan ESP_ERR_NOT_SUPPORTED 1 -format %U
refuse_scan ESP_ERR_NOT_SUPPORTED 1 -format %
proc check_add {expected from args} {
    global iso
    set got [clock format [clock add [clock scan $from -format $iso] {*}$args] -format $iso]
    if {$got ne $expected} {error "clock add $from $args: $got"}
}
check_add {2027-01-03 18:30:00} {2026-12-27 18:30:00} 1 week
check_add {2027-01-03 18:30:00} {2026-12-27 18:30:00} 7 days
check_add {2026-02-28 12:00:00} {2026-01-31 12:00:00} 1 month
check_add {2028-02-29 12:00:00} {2026-01-31 12:00:00} 2 years 1 month
check_add {2027-02-28 12:00:00} {2028-02-29 12:00:00} -1 year
check_add {2026-01-30 12:00:00} {2025-12-31 12:00:00} 1 month -1 day
check_add {2025-11-30 12:00:00} {2026-01-31 12:00:00} -2 months
check_add {2026-01-01 00:01:01} {2025-12-31 23:00:00} 1 hour 1 minute 1 second
check_add {2026-12-27 18:30:00} {2026-12-27 18:30:00}
# a day keeps the time on the clock when the clocks are moved, 24 hours do not
check_add {2026-03-29 12:00:00} {2026-03-28 12:00:00} 1 day
check_add {2026-03-29 13:00:00} {2026-03-28 12:00:00} 24 hours
check_add {2026-10-25 12:00:00} {2026-10-26 12:00:00} -1 day
check_add {2026-03-29 03:30:00} {2026-03-28 02:30:00} 1 day
if {[clock add 1792891800 0 days] != 1792891800} {error "clock add of nothing"}
if {[clock add 1774695600 1 day -gmt 1] != 1774782000} {error "clock add in UTC"}
foreach {code from count unit} {
    ESP_ERR_INVALID_ARG 0 1 fortnight ESP_ERR_INVALID_ARG 0 1 s ESP_ERR_INVALID_ARG 0 1 {}
    ESP_ERR_INVALID_SIZE 2147483647 1 second ESP_ERR_INVALID_SIZE 0 2147483647 weeks
    ESP_ERR_INVALID_SIZE 0 -2147483648 years ESP_ERR_INVALID_SIZE 2147483647 1 month
    ESP_ERR_INVALID_SIZE -2147483647 -1 day
} {
    if {![catch {clock add $from $count $unit} message] || ![string match "*$code*" $message]} {
        error "clock add $from $count $unit: $message"
    }
}
if {![catch {clock add 0 1}]} {error "clock add without a unit"}
if {![catch {clock add 0 one day}]} {error "clock add of a word"}
# every 7 hours and a bit of two years in zones on both sides of UTC and of the equator
foreach zone {{CET-1CEST,M3.5.0,M10.5.0/3} {EST5EDT,M3.2.0,M11.1.0} {AEST-10AEDT,M10.1.0,M4.1.0/3} {IST-5:30}} {
    clock timezone $zone
    set twice 0
    for {set t 1767225600} {$t < 1830297600} {incr t 25261} {
        set back [clock scan [clock format $t -format $iso] -format $iso]
        if {$back == $t - 3600 && [clock format $back -format $iso] eq [clock format $t -format $iso]} {
            incr twice
        } elseif {$back != $t} {
            error "clock scan in $zone: $t came back as $back"
        }
    }
    if {$twice > 2} {error "clock scan in $zone: $twice times moved"}
}
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
