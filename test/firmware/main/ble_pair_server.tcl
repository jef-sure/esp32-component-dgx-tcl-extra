# The server of the two-board BLE check: a counter that notifies while a
# client is connected, and a value of up to 300 bytes to write and read back.
ble_server create peer -device_name DGX-Pair
ble_service create pair_service -server peer -uuid 12345678-1234-5678-1234-56789abcdef0
ble_characteristic create counter -service pair_service -uuid 12345678-1234-5678-1234-56789abcdef1 \
    -read true -write false -notify true -max_size 4
ble_characteristic create echo -service pair_service -uuid 12345678-1234-5678-1234-56789abcdef2 \
    -read true -write true -max_size 300 -value hello
counter set [binary format I 0]
peer start
puts "BLE pair server advertising"
set count 0
while 1 {
    if {[peer connected]} {
        incr count
        counter set [binary format I $count]
        counter notify
    }
    after 100
}
