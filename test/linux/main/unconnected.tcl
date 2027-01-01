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
if {[clock format 0 -timezone UTC -format {%Y-%m-%d %H:%M:%S}] ne "1970-01-01 00:00:00"} {error "UTC clock format"}
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
if {[clock format 0 -format {%H:%M}] ne "01:00"} {error "local clock format"}
if {[clock seconds] < 1767225600} {error "the time of the computer"}
# the time of the build is local time of the program, whatever zone the computer that built it has
set built [dict get [esp firmware] built]
if {$built < 1767225600 || $built > [clock seconds] + 14 * 3600} {error "the time of the build: $built"}
clock timezone UTC0
set digits [clock format [dict get [esp firmware] built] -format {%F %T}]
set utc [dict get [esp firmware] built]
clock timezone UTC-2
if {$utc - [dict get [esp firmware] built] != 7200} {error "the time of the build two hours east"}
if {[clock format [dict get [esp firmware] built] -format {%F %T}] ne $digits} {error "the digits of the time of the build"}
clock timezone {CET-1CEST,M3.5.0,M10.5.0/3}
# a flag has no value, but for one after -options
udp_socket create flagged -broadcast -address 127.0.0.1
flagged destroy
# the class named when the script runs, or the build would refuse the last one
set class udp_socket
foreach {words code} {
    {-port 0 -broadcast -address 127.0.0.1}     {}
    {-options -broadcast 1 -address 127.0.0.1}  {}
    {-options -broadcast 0}                     {}
    {-family ipv6 -broadcast}                   ESP_ERR_INVALID_ARG
    {-broadcast -family ipv6}                   ESP_ERR_INVALID_ARG
    {-options -family ipv6 -broadcast 1}        ESP_ERR_INVALID_ARG
    {-broadcast true}                           {wrong # args}
} {
    set refused [catch {$class new {*}$words} socket]
    if {$refused != ($code ne {}) || ($refused && ![string match "*$code*" $socket])} {error "udp_socket new $words: $socket"}
    if {!$refused} {$socket destroy}
}
proc check_scan {expected text args} {
    set got [clock scan $text -options {*}$args]
    if {$got != $expected} {error "clock scan $text $args: $got"}
}
proc refuse_scan {code text args} {
    if {![catch {clock scan $text -options {*}$args} message]} {error "clock scan accepted $text $args"}
    if {![string match "*$code*" $message]} {error "clock scan $text $args: $message"}
}
set iso {%Y-%m-%d %H:%M:%S}
check_scan 0 {1970-01-01 00:00:00} -format $iso -timezone UTC
check_scan -3600 {1970-01-01 00:00:00} -format $iso
check_scan 1798372800 {2026-12-27 12:00:00} -format $iso -timezone UTC
check_scan 1798369200 {2026-12-27 12:00:00} -format $iso
check_scan 1782554400 {2026-06-27 12:00:00} -format {%F %T}
check_scan 951782400 {29 Feb 2000} -format {%d %b %Y} -timezone UTC
check_scan 784111777 {Sun, 06 Nov 1994 08:49:37 GMT} -format {%a, %d %b %Y %T GMT} -timezone UTC
check_scan 1798372800 {2026-12-27T14:30:00+02:30} -format {%FT%T%z}
check_scan 1798372800 {2026-12-27T12:00:00Z} -format {%FT%T%z}
check_scan 1798372800 {2026-12-27 07:00 -0500} -format {%F %R %z}
check_scan 1798329900 {december 27 26, 12:05 am} -format {%B %e %y, %I:%M %p} -timezone UTC
check_scan 1798373100 {December 27 26, 12:05 PM} -format {%B %e %y, %I:%M %p} -timezone UTC
check_scan 1798372800 1798372800 -format %s
check_scan 2147483647 {2038-01-19 03:14:07} -format $iso -timezone UTC
check_scan -2147483648 {1901-12-13 20:45:52} -format $iso -timezone UTC
check_scan -2147483648 -2147483648 -format %s
# the seconds that 32 bits do not hold
check_scan [int64_t 2147483648] {2038-01-19 03:14:08} -format $iso -timezone UTC
check_scan [int64_t 2147483648] 2147483648 -format %s
check_scan [int64_t 4102444800] {2100-01-01 00:00:00} -format $iso -timezone UTC
check_scan [int64_t 253402300799] {9999-12-31 23:59:59} -format $iso -timezone UTC
check_scan [int64_t -62167219200] {0000-01-01 00:00:00} -format $iso -timezone UTC
# local time goes on after 2038, with its winter and summer time
check_scan [int64_t 2147482800] {2038-01-19 04:00:00} -format $iso
check_scan [int64_t 2224144800] {2040-06-24 12:00:00} -format $iso
# the hour that comes twice is the first one, the hour that is skipped goes on after the change
check_scan 1792888200 {2026-10-25 02:30:00} -format $iso
check_scan 1774747800 {2026-03-29 02:30:00} -format $iso
# what is not in the pattern: the date of today, the start of the day or of the year
set today [clock format [clock seconds] -format %F]
if {[clock format [clock scan 07:15 -format %H:%M] -format {%F %T}] ne "$today 07:15:00"} {error "clock scan of today"}
check_scan 1767225600 2026 -format %Y -timezone UTC
refuse_scan ESP_ERR_INVALID_ARG {2026-02-29} -format %F
refuse_scan ESP_ERR_INVALID_ARG {1900-02-29} -format %F
refuse_scan ESP_ERR_INVALID_ARG {2026-13-01} -format %F
refuse_scan ESP_ERR_INVALID_ARG {2026-12-27 10:00} -format %F
refuse_scan ESP_ERR_INVALID_ARG {2026-12} -format %F
refuse_scan ESP_ERR_INVALID_ARG {24:00} -format %R
refuse_scan ESP_ERR_INVALID_ARG {} -format %s
refuse_scan ESP_ERR_INVALID_SIZE 253402300800 -format %s
refuse_scan ESP_ERR_INVALID_SIZE {9999-12-31 23:59:59 -0100} -format "$iso %z"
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
check_add {2038-01-20 12:00:00} {2038-01-18 12:00:00} 2 days
check_add {2050-07-01 12:00:00} {2026-01-01 12:00:00} 24 years 6 months
check_add {2026-01-01 12:00:00} {2050-07-01 12:00:00} -6 months -24 years
# a day keeps the time on the clock when the clocks are moved, 24 hours do not
check_add {2026-03-29 12:00:00} {2026-03-28 12:00:00} 1 day
check_add {2026-03-29 13:00:00} {2026-03-28 12:00:00} 24 hours
check_add {2026-10-25 12:00:00} {2026-10-26 12:00:00} -1 day
check_add {2026-03-29 03:30:00} {2026-03-28 02:30:00} 1 day
if {[clock add 1792891800 0 days] != 1792891800} {error "clock add of nothing"}
if {[clock add 1774695600 1 day -timezone UTC] != 1774782000} {error "clock add in UTC"}
foreach {code from count unit} {
    ESP_ERR_INVALID_ARG 0 1 fortnight ESP_ERR_INVALID_ARG 0 1 s ESP_ERR_INVALID_ARG 0 1 {}
    ESP_ERR_INVALID_SIZE 253402300799 1 second ESP_ERR_INVALID_SIZE 0 2147483647 weeks
    ESP_ERR_INVALID_SIZE 0 -2147483648 years ESP_ERR_INVALID_SIZE 253402300799 1 month
    ESP_ERR_INVALID_SIZE -62167219200 -1 day ESP_ERR_INVALID_SIZE 253402300800 0 days
    ESP_ERR_INVALID_SIZE 0 9223372036854775807 weeks
} {
    if {![catch {clock add $from $count $unit} message] || ![string match "*$code*" $message]} {
        error "clock add $from $count $unit: $message"
    }
}
if {![catch {clock add 0 1}]} {error "clock add without a unit"}
if {![catch {clock add 0 one day}]} {error "clock add of a word"}
# struct tm: months from 0, years from 1900
proc check_tm {expected seconds args} {
    set t [clock tm $seconds -options {*}$args]
    set got [list $t(year) $t(mon) $t(mday) $t(hour) $t(min) $t(sec) $t(wday) $t(yday) [expr {$t(isdst) > 0}]]
    if {$got ne $expected} {error "clock tm $seconds $args: $got"}
}
check_tm {70 0 1 0 0 0 4 0 0} 0 -timezone UTC
check_tm {70 0 1 1 0 0 4 0 0} 0
check_tm {126 5 27 12 0 0 6 177 1} 1782554400
check_tm {138 0 19 3 14 8 2 18 0} [int64_t 2147483648] -timezone UTC
check_tm {140 5 24 12 0 0 0 175 1} [int64_t 2224144800]
check_tm {200 11 31 23 59 59 5 364 0} [int64_t 4133980799] -timezone UTC
if {![catch {clock tm [int64_t 253402300800]} message] || ![string match "*ESP_ERR_INVALID_SIZE*" $message]} {error "clock tm of the year 10000"}
if {[clock format [int64_t 4102444800] -timezone UTC -format $iso] ne "2100-01-01 00:00:00"} {error "clock format of 2100"}
# the same moment in three units, and a difference that fits an integer
set s [clock seconds]
set ms [clock milliseconds]
set us [clock microseconds]
if {$ms / 1000 - $s > 1 || $us / 1000 - $ms > 1000 || $ms < $s * 1000 || $us < $ms * 1000} {error "the clock in $s s, $ms ms, $us us"}
after [expr {$ms - $ms + 1}]
# a zone given to one command: the same as that zone set for the program, whose own stays as it is
foreach zone {
    {CET-1CEST,M3.5.0,M10.5.0/3} {EST5EDT,M3.2.0,M11.1.0} {AEST-10AEDT,M10.1.0,M4.1.0/3} {IST-5:30} {UTC0} {NZST-12NZDT,M9.5.0,M4.1.0/3}
    {<+0330>-3:30} {<-03>3} {AAA3BBB,J60,J300} {CCC-2DDD-4,59/1,304/1:30} {<-02>2<-01>,M3.5.0/-1,M10.5.0/0} {EET-2EEST,M3.4.4/50,M10.4.4/50}
} {
    set mark "$iso %Z %z %w %j"
    for {set t [int64_t -86400]} {$t < int64_t(4200000000)} {set t [expr {$t + 1234567}]} {
        clock timezone $zone
        set want [clock format $t -format $mark]
        set back [clock scan [clock format $t -format $iso] -format $iso]
        set later [clock add $t 1 month 1 day]
        set summer [clock tm $t]
        clock timezone {IST-5:30}
        if {[clock format $t -format $mark -timezone $zone] ne $want} {
            error "clock format in $zone: $t is $want, not [clock format $t -format $mark -timezone $zone]"
        }
        if {[clock scan [clock format $t -format $iso -timezone $zone] -format $iso -timezone $zone] != $back} {error "clock scan -timezone $zone: $t"}
        if {[clock add $t 1 month 1 day -timezone $zone] != $later} {error "clock add -timezone $zone: $t"}
        if {[clock tm $t -timezone $zone] ne $summer} {error "clock tm -timezone $zone: $t"}
    }
}
# without the days of the change they are those of the USA
foreach t {1773568799 1773568800 1793523599 1793523600} {
    if {[clock tm $t -timezone PST8PDT] ne [clock tm $t -timezone {PST8PDT,M3.2.0,M11.1.0}]} {error "clock tm -timezone PST8PDT: $t"}
}
if {[clock format 0 -format {%H:%M %Z}] ne "05:30 IST"} {error "the zone of the program"}
if {[clock format 0 -timezone :UTC -format {%H:%M %Z %z %s %%Z}] ne "00:00 UTC +0000 0 %Z"} {error "clock format -timezone :UTC"}
# deprecated: -timezone GMT takes its place
if {[clock format 86400 -gmt 1 -format {%F %Z %s}] ne "1970-01-02 GMT 86400"} {error "clock format -gmt"}
if {[clock format 0 -timezone {} -format %H] ne "05"} {error "an empty zone"}
foreach zone {Europe/Berlin CE-1 CET CET-1CEST,M3.5.0 CET-1CEST,M13.5.0,M10.5.0 CET-1CEST,M3.5.0,M10.5.0x <+03-3 CET-25 : {CET -1}} {
    refuse_scan ESP_ERR_INVALID_ARG 1 -format %s -timezone $zone
}
refuse_scan ESP_ERR_INVALID_ARG 1 -format %s -timezone UTC -gmt 1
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
