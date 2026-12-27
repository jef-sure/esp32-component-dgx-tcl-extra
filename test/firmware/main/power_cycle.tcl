# A walk through every way to stop the chip, one a start; what is left to do is in RTC memory.
set step [esp rtc_read]
puts "step <$step>: [esp reset_reason], [esp wakeup]"
proc check_start {reason causes} {
    if {[esp reset_reason] ne $reason || [dict get [esp wakeup] causes] ne $causes} {error "expected $reason <$causes>"}
}
switch -- $step {
    restarted {
        check_start restart {}
        esp rtc_write fed
        esp watchdog 500
        # nobody feeds it
        while 1 {}
    }
    fed {
        check_start watchdog {}
        esp rtc_write slept
        esp deep_sleep -time 2000
    }
    slept {
        check_start deep_sleep timer
        esp rtc_write done
        puts "Power cycle checks passed"
    }
    done {
        puts "Power cycle checks passed before; turn the power off for another walk"
    }
    default {
        esp rtc_write restarted
        esp restart
    }
}
