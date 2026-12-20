oo::class create servo {
    superclass pwm
    variable min_us max_us

    constructor {args} {
        set options {-pin -1 -channel -1 -timer -1 -min_us 1000 -max_us 2000}
        if {[llength $args] % 2 != 0} {
            error "servo options must be option-value pairs"
        }
        foreach {option value} $args {
            if {![dict exists $options $option]} {
                error "unknown servo option: $option"
            }
            dict set options $option $value
        }
        set min_us [dict get $options -min_us]
        set max_us [dict get $options -max_us]
        if {![string is integer -strict $min_us] || ![string is integer -strict $max_us] ||
            $min_us <= 0 || $min_us >= $max_us || $max_us >= 20000} {
            error "servo pulse limits must satisfy 0 < min_us < max_us < 20000"
        }
        next -pin [dict get $options -pin] -channel [dict get $options -channel] \
            -timer [dict get $options -timer] -frequency 50 -resolution 14
    }

    method angle {degrees} {
        if {![string is double -strict $degrees] || !($degrees >= 0 && $degrees <= 180)} {
            error "servo angle must be between 0 and 180 degrees"
        }
        set pulse [expr {$min_us + ($max_us - $min_us) * $degrees / 180.0}]
        my duty [expr {$pulse / 200.0}]
    }
}
