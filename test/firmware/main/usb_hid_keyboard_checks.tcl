usb_hid_keyboard create keyboard
try {
    check_invalid [catch {keyboard report {1 2 3 4 5 6 7}} message options] $options
    check_invalid [catch {keyboard report {256}} message options] $options
    check_invalid [catch {keyboard tap 0} message options] $options
    check_invalid [catch {keyboard report {} -modifiers 256} message options] $options
    check_invalid [catch {keyboard text "\u20ac"} message options] $options
    if {![catch {usb_hid_keyboard create duplicate_keyboard}]} {error "USB keyboard singleton"}
} finally {
    keyboard destroy
}
usb_hid_keyboard create keyboard
keyboard destroy
puts "USB keyboard validation and reopen checks passed"
