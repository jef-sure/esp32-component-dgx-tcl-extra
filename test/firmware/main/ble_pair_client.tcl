# The client of the two-board BLE check, against ble_pair_server.tcl.
set service 12345678-1234-5678-1234-56789abcdef0
set counter 12345678-1234-5678-1234-56789abcdef1
set echo 12345678-1234-5678-1234-56789abcdef2
proc check {ok message} {
    if {!$ok} {error $message}
}
# A connection attempt now and then does not complete although the server
# advertises; each retry is printed, so the rate shows in the log.
proc connect_to {address type} {
    for {set attempt 1} {1} {incr attempt} {
        if {![catch {central connect $address -type $type -timeout 5000} message options]} return
        if {$attempt == 3 || [lindex [dict get $options -errorcode] 1] ne "ESP_ERR_TIMEOUT"} {
            return -options $options $message
        }
        puts "BLE connect retry $attempt: $message"
    }
}
ble_client create central
try {
    set found [central scan -name DGX-Pair -limit 1 -duration 15000]
    check [expr {[llength $found] == 5}] "BLE server not found: $found"
    lassign $found address type rssi name services
    puts "found $name at $address ($type), $rssi dBm"
    connect_to $address $type
    check [expr {[central connected]}] "BLE connect"
    puts "MTU [central mtu]"
    set table [central characteristics]
    check [expr {[llength $table] % 3 == 0}] "BLE characteristics list"
    set kinds {}
    foreach {s c properties} $table {if {$s eq $service} {dict set kinds $c $properties}}
    check [expr {[lsearch [dict get $kinds $counter] notify] >= 0}] "BLE notify property: $kinds"
    check [expr {[lsearch [dict get $kinds $echo] write] >= 0}] "BLE write property: $kinds"
    central write $service $echo hello
    check [expr {[central read $service $echo] eq "hello"}] "BLE write and read"
    central write $service $echo [binary format H* 00ff7f80]
    binary scan [central read $service $echo] H* got
    check [expr {$got eq "00ff7f80"}] "BLE short write and read back: $got"
    set long [string repeat "0123456789" 30]
    central write $service $echo $long
    check [expr {[central read $service $echo] eq $long}] "BLE long write and read back"
    central write $service $echo xyz -response false
    check [expr {[central read $service $echo] eq "xyz"}] "BLE write without response"
    set status [catch {central write $service $counter x} message options]
    check [expr {$status == 1 && [lindex [dict get $options -errorcode] 1] eq "ESP_ERR_NOT_SUPPORTED"}] "BLE write to a read-only characteristic: $message"
    set status [catch {central read $service 12345678-1234-5678-1234-56789abcdef9} message options]
    check [expr {$status == 1 && [lindex [dict get $options -errorcode] 1] eq "ESP_ERR_NOT_FOUND"}] "BLE unknown characteristic: $message"
    central subscribe $service $counter
    set last -1
    for {set i 0} {$i < 10} {incr i} {
        set event [central wait -timeout 2000]
        check [expr {$event ne {}}] "BLE notification $i"
        check [expr {[dict get $event type] eq "notification" && [dict get $event characteristic] eq $counter}] "BLE event: $event"
        binary scan [dict get $event data] I value
        check [expr {$value > $last}] "BLE notifications in order: $value after $last"
        set last $value
    }
    central unsubscribe $service $counter
    after 500
    while {[central wait] ne {}} {}
    after 500
    check [expr {[central wait] eq {}}] "BLE notification after unsubscribe"
    # A read given up by its timeout must not leave its answer to the next
    # call; with 1 ms the first read may or may not finish in time.
    for {set i 0} {$i < 5} {incr i} {
        catch {central read $service $echo -timeout 1}
        check [expr {[central read $service $echo] eq "xyz"}] "BLE read after a read given up"
    }
    # A write given up is not taken back from the server: it may still land.
    # The next write, once it is over, must still succeed.
    catch {central write $service $echo $long -timeout 1}
    after 1000
    central write $service $echo xyz
    check [expr {[central read $service $echo] eq "xyz"}] "BLE write after a write given up"
    puts "BLE read, write, long write, write without response and notifications passed, [central lost] lost"
    central disconnect
    check [expr {![central connected]}] "BLE disconnect"
    set event [central wait -timeout 1000]
    check [expr {[dict get $event type] eq "disconnected"}] "BLE disconnected event: $event"
    connect_to $address $type
    check [expr {[central read $service $echo] eq "xyz"}] "BLE read after reconnecting"
    central disconnect
} finally {central destroy}
puts "ALL BLE CLIENT PAIR TESTS PASSED"
