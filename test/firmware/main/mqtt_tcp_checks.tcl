# A TCP listener that never answers MQTT: the client waits for CONNACK
# and is destroyed while it waits.
tcp_socket create silent_broker
try {
    silent_broker listen -address 127.0.0.1 -port 18884
    mqtt_client create waiting_mq -uri mqtt://127.0.0.1:18884 -reconnect false
    after 200 {waiting_mq destroy}
    if {![catch {waiting_mq connect -timeout 3000}]} {error "MQTT connect survived destroy"}
    # The name and the network worker are free again.
    mqtt_client create waiting_mq -uri mqtt://127.0.0.1:18884
    waiting_mq destroy
} finally {silent_broker destroy}
puts "MQTT destroy during connect checks passed"
