# A DNS server that gives one address, that of the board, for every name. A phone that joins the access point of the
# board asks for the addresses of its own check pages, gets the page of the board instead and offers to open it.
oo::class create captive_dns {
    superclass udp_socket
    variable record start

    constructor {args} {
        set options {-address {} -port 53}
        if {[llength $args] % 2 != 0} {
            error "captive_dns options must be option-value pairs"
        }
        foreach {option value} $args {
            if {![dict exists $options $option]} {
                error "unknown captive_dns option: $option"
            }
            dict set options $option $value
        }
        set address [dict get $options -address]
        if {[scan $address {%d.%d.%d.%d%c} a b c d rest] != 4} {
            error "captive_dns needs -address, four numbers"
        }
        next -address $address -port [dict get $options -port]
        # the name of the question, type A, class IN, 10 seconds to keep it, the 4 bytes of the address
        set record [binary format SSSISc4 0xc00c 1 1 10 4 [list $a $b $c $d]]
        set start [after 0 [list [self] serve]]
    }

    destructor {
        if {[info exists start]} {after cancel $start}
    }

    # The answer to a question; empty for what is not one.
    method answer {query} {
        if {[binary scan $query SuSuSu id flags questions] != 3 || ($flags & 0xf800) || $questions != 1} {
            return {}
        }
        set end 12
        while 1 {
            if {[binary scan $query @${end}cu length] != 1 || $length > 63} {return {}}
            incr end
            if {$length == 0} break
            incr end $length
        }
        if {[binary scan $query @${end}SuSu type class] != 2} {return {}}
        # an address of IPv6, and whatever else is asked, is not there
        set found [expr {$type == 1 && $class == 1}]
        set answer [binary format SSSSSS $id [expr {0x8480 | ($flags & 0x0100)}] 1 $found 0 0]
        append answer [string range $query 12 [expr {$end + 3}]]
        if {$found} {append answer $record}
        return $answer
    }

    # Runs from the constructor until the object is destroyed, whatever it is doing then.
    method serve {} {
        while 1 {
            try {
                set packet [my receive -max_size 512 -timeout -1]
            } trap {ESP_ERR ESP_ERR_INVALID_SIZE} {} {
                continue
            } trap POSIX {} {
                after 100
                continue
            } on error {} {
                return
            }
            set answer [my answer [dict get $packet data]]
            if {$answer ne {}} {
                catch {my send [dict get $packet address] [dict get $packet port] $answer}
            }
        }
    }
}
