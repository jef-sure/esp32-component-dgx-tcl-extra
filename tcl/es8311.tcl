# The ES8311 codec of Everest Semiconductor: it takes its samples from an i2s_tx and is set up over I2C. This class sets
# up the playing of sound; the microphone input stays off. The pin that turns on the amplifier of a board, if it has one,
# is for the script: gpio set, once the codec is made.
oo::class create es8311 {
    superclass i2c_device

    constructor {args} {
        set options {-bus {} -address 0x18 -frequency 100000 -rate 16000 -mclk true -gain 0}
        if {[llength $args] % 2 != 0} {
            error "es8311 options must be option-value pairs"
        }
        foreach {option value} $args {
            if {![dict exists $options $option]} {
                error "unknown es8311 option: $option"
            }
            dict set options $option $value
        }
        set rate [dict get $options -rate]
        set mclk [dict get $options -mclk]
        if {![string is boolean -strict $mclk]} {
            error "es8311 -mclk must be a boolean"
        }
        # the multiplier of the codec makes its clock, 256 times the rate, of BCLK, 32 times the rate, from 1 MHz up
        set least [expr {$mclk ? 8000 : 32000}]
        if {![string is integer -strict $rate] || $rate < $least || $rate > 64000} {
            error "es8311 -rate must be between $least and 64000 Hz"
        }
        my level [dict get $options -gain]
        next -bus [dict get $options -bus] -address [dict get $options -address] -frequency [dict get $options -frequency]
        # registers 0xfd and 0xfe name the chip. Before them register 0x44 is made less sensitive to noise on the bus;
        # the first write after power-up may be lost, so it goes twice
        my registers {0x44 0x08 0x44 0x08}
        if {[my register 0xfd] != 0x83 || [my register 0xfe] != 0x11} {
            error "the device at this address is not an ES8311"
        }
        # muted while it is set up
        my registers {0x31 0x60 0x32 0x00}
        # the clocks: a slave of the I2S, its own clock 256 times the rate
        my registers [list 0x01 0x30 0x02 [expr {$mclk ? 0x00 : 0x18}] 0x03 0x10 0x04 [expr {$rate > 16000 ? 0x10 : 0x20}] \
            0x05 0x00 0x06 0x03 0x07 0x00 0x08 0xff]
        # the analog part; 16 bits in the Philips format for the DAC, the output of the ADC off
        my registers {0x0b 0x00 0x0c 0x00 0x10 0x1f 0x11 0x7f 0x13 0x10 0x09 0x0c 0x0a 0x4c}
        # start: the clocks on, the DAC and its output powered
        my registers [list 0x00 0x80 0x01 [expr {$mclk ? 0x3f : 0xbf}] 0x0e 0x02 0x12 0x00 0x14 0x1a 0x0d 0x01 0x37 0x08 0x45 0x00]
        my gain [dict get $options -gain]
        my mute false
    }

    # Writes registers, each followed by its value.
    method registers {pairs} {
        foreach {register value} $pairs {
            my write [binary format cc $register $value]
        }
    }

    method register {register} {
        binary scan [my transfer [binary format c $register] 1] cu value
        return $value
    }

    # The value of the volume register for a gain: half a decibel a step, 0xbf for 0 dB.
    method level {decibels} {
        if {![string is double -strict $decibels] || !($decibels >= -95.5 && $decibels <= 32)} {
            error "es8311 gain must be between -95.5 and 32 dB"
        }
        return [expr {int(round(191 + 2 * $decibels))}]
    }

    method gain {decibels} {
        my registers [list 0x32 [my level $decibels]]
    }

    method mute {on} {
        if {![string is boolean -strict $on]} {
            error "es8311 mute takes a boolean"
        }
        my registers [list 0x31 [expr {$on ? 0x60 : 0x00}]]
    }
}
