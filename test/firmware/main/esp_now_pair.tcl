# Two boards, or two programs on a computer, with this same script find each other and exchange packets, plain and
# encrypted, both at a time.
set everyone ff:ff:ff:ff:ff:ff
set key 0123456789abcdef
set total 100
esp_now create radio -channel 6 -queue 64

set other {}
while {$other eq {}} {
    radio send $everyone hello
    set packet [radio receive -timeout 200]
    if {[dict size $packet] && [dict get $packet data] in {hello found}} {
        set other [dict get $packet from]
        puts "found $other, [dict get $packet rssi] dBm"
    }
}
radio add_peer $other
while {![radio send $other found]} {after 50}

# every packet is 250 bytes: its number and a filling
set numbers {}
proc collect {timeout} {
    global numbers
    set packet [radio receive -timeout $timeout]
    if {![dict size $packet]} {return 0}
    set data [dict get $packet data]
    if {[string length $data] == 250 && [scan $data {n%d} n] == 1} {
        if {[dict get $packet broadcast]} {error "a packet to one chip taken for a broadcast"}
        dict set numbers $n 1
    }
    return 1
}
set delivered 0
for {set i 0} {$i < $total} {incr i} {
    incr delivered [radio send $other [string range "n$i [string repeat . 250]" 0 249]]
    while {[collect 0]} {}
}
while {[collect 1000]} {}
puts "$delivered of $total delivered, [dict size $numbers] received, [radio lost] lost"
if {$delivered < $total * 95 / 100 || [dict size $numbers] < $total * 95 / 100} {error "too few packets"}

radio remove_peer $other
radio add_peer $other -key $key
set secrets 0
for {set i 0} {$i < 30} {incr i} {
    radio send $other secret
    set packet [radio receive -timeout 100]
    if {[dict size $packet] && [dict get $packet data] eq "secret"} {incr secrets}
}
puts "$secrets encrypted packets received"
if {!$secrets} {error "no encrypted packets"}
# the other one may still be counting
after 2000
radio destroy
puts "ESP-NOW pair checks passed"
