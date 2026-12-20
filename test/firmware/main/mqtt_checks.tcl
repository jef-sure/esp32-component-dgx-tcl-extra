check_invalid [catch {mqtt_client create invalid -uri bad} message options] $options
check_invalid [catch {mqtt_client create invalid -uri mqtt://127.0.0.1 -queue 0} message options] $options
check_invalid [catch {mqtt_client create invalid -uri mqtt://127.0.0.1 -ca certificate} message options] $options

proc mqtt_expect {object type} {
    set event [$object wait -timeout 5000]
    if {$event eq {} || [dict get $event type] ne $type} {error "expected MQTT $type, got $event"}
    return $event
}

oo::class create mqtt_probe {
    superclass mqtt_client
    method on_event {type} {
        global mqtt_notifications
        lappend mqtt_notifications $type
    }
}
set mqtt_notifications {}
mqtt_fixture start
mqtt_probe create mq -uri mqtt://127.0.0.1:18883 -max_message 2100 -notify true
try {
    if {[mq connected]} {error "new MQTT client is connected"}
    check_invalid [catch {mq subscribe dgx/test -qos 3} message options] $options
    if {![catch {mq publish dgx/test value}]} {error "offline MQTT publish accepted"}
    if {[mq wait -timeout 0] ne {}} {error "unexpected MQTT event"}
    mq connect -timeout 5000
    mqtt_expect mq connected
    if {![mq connected]} {error "MQTT connection state"}
    set id [mq subscribe dgx/test -qos 1]
    set event [mqtt_expect mq subscribed]
    if {[dict get $event id] != $id || [dict get $event qos] != 1} {error "MQTT subscription acknowledgement"}
    set event [mqtt_expect mq message]
    if {[dict get $event topic] ne "dgx/test" || [dict get $event qos] != 1 || ![dict get $event retain]} {error "MQTT message fields"}
    set values {}
    for {set i 0} {$i < 256} {incr i} {lappend values $i}
    binary scan [binary format c* $values] H* expected
    binary scan [dict get $event payload] H* actual
    if {$actual ne [string repeat $expected 8]} {error "fragmented MQTT message"}
    for {set i 0} {[mq lost] == 0 && $i < 300} {incr i} {after 10}
    if {[mq lost] != 1 || [mq wait] ne {}} {error "MQTT oversized message limit"}
    set data [binary format H* 00ff807f]
    foreach qos {1 2} {
        set id [mq publish dgx/test $data -qos $qos -retain [expr {$qos == 1}]]
        set event [mqtt_expect mq published]
        if {[dict get $event id] != $id} {error "MQTT publish acknowledgement"}
    }
    if {[mq publish dgx/test {} -retain true] != 0} {error "MQTT QoS 0 message ID"}
    set id [mq unsubscribe dgx/test]
    set event [mqtt_expect mq unsubscribed]
    if {[dict get $event id] != $id} {error "MQTT unsubscribe acknowledgement"}
    if {[mq lost] != 1} {error "MQTT events lost"}
    mq disconnect
    mqtt_expect mq disconnected
    if {[mq connected]} {error "MQTT remains connected"}
    after 20
    if {[lsearch $mqtt_notifications message] < 0 || [lsearch $mqtt_notifications published] < 0} {error "MQTT event callback"}
    if {![catch {mq connect -timeout 5000}]} {error "MQTT rejected CONNECT accepted"}
    set event [mqtt_expect mq error]
    if {[dict get $event reason] != 5} {error "MQTT connection refusal reason"}
    # The refused connection may also have produced a disconnection event.
    while {[mq wait] ne {}} {}
    mq connect -timeout 5000
    mqtt_expect mq connected
    mq destroy
} finally {
    catch {mq destroy}
}
for {set i 0} {$i < 100} {incr i} {
    set result [mqtt_fixture result]
    if {$result ne {}} break
    after 10
}
if {$result eq {} || $result != 0} {error "MQTT test broker failed at $result"}
mqtt_client create reopened_mq -uri mqtt://127.0.0.1:18883
reopened_mq destroy
puts "MQTT QoS 0/1/2, binary fragmentation, retained messages, refusal and reopen passed"
