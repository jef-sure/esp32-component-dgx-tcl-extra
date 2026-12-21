# The board becomes a USB keyboard on its USB OTG connector (the console
# stays on the COM connector). Each press of BOOT types a line of text into
# whatever window has the focus on the computer.
usb_hid_keyboard create keyboard
gpio mode 0 pullup
set presses 0
puts "Connect the USB connector to a computer, then press BOOT"
while {1} {
    gpio wait 0 falling
    after 30
    if {![gpio get 0]} {
        if {[keyboard ready]} {
            incr presses
            keyboard text "Hello from DGX Tcl, press $presses\n"
            puts "Typed line $presses"
        } else {
            puts "The computer has not set up the keyboard yet"
        }
        while {![gpio get 0]} {after 10}
    }
}
