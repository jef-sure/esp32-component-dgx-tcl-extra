# GPIO17 -> GPIO16: RMT sends a known number of pulses, PCNT counts their
# rising edges across its limits.
proc send_pulses {count} {
    set pulses {}
    for {set i 0} {$i < $count} {incr i} {lappend pulses 20 1 20 0}
    pcnt_source send $pulses -timeout 2000
    after 5
}

proc test_pcnt_wire {} {
    rmt_tx create pcnt_source -pin 17
    try {
        # Count across the limits right after creation, before any clear.
        pcnt create rising -low -100 -high 100
        try {
            rising channel -edge 16
            rising start
            send_pulses 250
            same [rising count] 250 "PCNT accumulated count"
            rising stop
            rising clear
            same [rising count] 0 "PCNT clear"
            rising start
            send_pulses 130
            same [rising count] 130 "PCNT count after clear"
        } finally {rising destroy}
        pcnt create falling -low -100 -high 100
        try {
            falling channel -edge 16 -positive decrease
            falling start
            send_pulses 250
            same [falling count] -250 "PCNT accumulated count downwards"
        } finally {falling destroy}
        # Without accumulation the count restarts from zero at a limit.
        pcnt create wrapping -low -100 -high 100 -accumulate false
        try {
            wrapping channel -edge 16
            wrapping start
            send_pulses 250
            same [wrapping count] 50 "PCNT count without accumulation"
        } finally {wrapping destroy}
    } finally {pcnt_source destroy}
}

report PCNT [catch {test_pcnt_wire} message] $message
