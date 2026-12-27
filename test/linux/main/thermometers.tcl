# DGX_DS18B20 gives the temperatures 21.5, -10.125 and 85.
ds18b20 create line -pin 4
set found [line search]
if {[llength $found] != 3 || [llength [lsort -unique $found]] != 3} {error "search: $found"}
set begun [uptime]
set all [line read_all]
if {[uptime since $begun] < 750} {error "too early for 12 bits"}
if {[dict size $all] != 3 || [lsort -real [dict values $all]] ne {-10.125 21.5 85.0}} {error "read_all: $all"}
foreach address $found {
    if {[line read $address] != [dict get $all $address]} {error "read $address"}
}
line destroy

ds18b20 create line -pin 4 -resolution 9
set begun [uptime]
set all [line read_all]
if {[uptime since $begun] > 400} {error "too late for 9 bits"}
if {[lsort -real [dict values $all]] ne {-10.5 21.5 85.0}} {error "9 bits: $all"}
proc check_error {name status options} {
    if {$status != 1 || [lindex [dict get $options -errorcode] 1] ne $name} {error "expected $name, got $status $options"}
}
# three sensors answer at once
check_error ESP_ERR_INVALID_CRC [catch {line read} message options] $options
check_error ESP_ERR_INVALID_ARG [catch {line read 28ff} message options] $options
check_error ESP_ERR_INVALID_ARG [catch {line read 28ffffffffffff00} message options] $options
check_error ESP_ERR_NOT_FOUND [catch {line read 280000000000001e} message options] $options

# one measurement at a time, and one that the end of the object interrupts
proc measure {} {
    global outcome
    catch {line read_all} message options
    set outcome [lindex [dict get $options -errorcode] 1]
}
after 0 measure
after 20
check_error ESP_ERR_INVALID_STATE [catch {line search} message options] $options
line destroy
after 300
if {$outcome ne "ESP_ERR_INVALID_STATE"} {error "after destroy: $outcome"}
puts "THERMOMETERS DONE"
