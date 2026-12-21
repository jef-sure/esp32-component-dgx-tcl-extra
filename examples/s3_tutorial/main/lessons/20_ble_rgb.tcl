# Sets the colour of the built-in RGB LED over Bluetooth LE. The board
# advertises as DGX-RGB with one service and one characteristic of three
# bytes, red, green and blue. Write it from a phone, for example with
# nRF Connect: FF0000 is red, 000000 turns the LED off.
set service_uuid 6e7a1000-5d1c-4b3e-9a51-0c2f6d0a7b01
set color_uuid   6e7a1001-5d1c-4b3e-9a51-0c2f6d0a7b01

led_strip create rgb -pin 48

oo::class create color_value {
    superclass ble_characteristic
    # Called after a phone has written the characteristic.
    method on_write {count} {
        global last_color
        if {$count != 3} {
            # Put the colour the LED shows back, so a read returns it.
            my set $last_color
            puts "Ignored a value of $count bytes, expected 3"
            return
        }
        set last_color [my get]
        binary scan $last_color cu3 rgb_values
        lassign $rgb_values r g b
        rgb set 0 $r $g $b
        rgb show
        puts "Colour $r $g $b"
    }
}

set last_color [binary format cu3 {0 0 0}]
ble_server create radio -device_name DGX-RGB
ble_service create rgb_service -server radio -uuid $service_uuid
color_value create color -service rgb_service -uuid $color_uuid \
    -max_size 3 -events true -value $last_color
radio start -timeout 10000
puts "Advertising as DGX-RGB"
set was_connected 0
while {1} {
    set connected [radio connected]
    if {$connected != $was_connected} {
        if {$connected} {puts "Phone connected"} else {puts "Phone disconnected, advertising again"}
        set was_connected $connected
    }
    after 500
}
