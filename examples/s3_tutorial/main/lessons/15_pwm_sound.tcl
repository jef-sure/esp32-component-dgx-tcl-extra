# Plays sounds/melody.wav of the partition res, 8 kHz, as PWM on GPIO17. A 1 kOhm resistor and a 10 nF
# capacitor to ground filter the carrier; take the sound from the capacitor
# through 1 uF to an amplifier. BOOT switches between stepped samples and
# linear interpolation to 64 kHz; the RGB LED shows the mode, blue for
# stepped and green for interpolated. Set led_pin to -1 on a board without it.
set out_pin 17
set led_pin 48
pwm_audio create speaker -pin $out_pin
if {$led_pin >= 0} {led_strip create rgb -pin $led_pin}
set smooth 1

proc show_mode {} {
    global smooth led_pin
    if {$smooth} {
        puts "Mode: linear interpolation, 64 kHz"
        set color {0 20 0}
    } else {
        puts "Mode: stepped samples, 8 kHz"
        set color {0 0 20}
    }
    if {$led_pin >= 0} {
        lassign $color r g b
        rgb set 0 $r $g $b
        rgb show
    }
}

gpio mode 0 pullup
# The button is watched by a script of its own, so it works during playback;
# the new mode applies from the next playback.
after 0 {
    while {1} {
        gpio wait 0 falling
        after 30
        if {![gpio get 0]} {
            set smooth [expr {!$smooth}]
            show_mode
            while {![gpio get 0]} {after 10}
        }
    }
}
show_mode
while {1} {
    speaker play &res sounds/melody.wav -factor 8 -linear $smooth
    after 1500
}
