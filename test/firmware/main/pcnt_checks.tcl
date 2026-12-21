check_invalid [catch {pcnt create bad_counter -low 0} message options] $options
pcnt create counter -filter 1000
try {
    if {![catch {counter start}]} {error "PCNT started without channels"}
    check_invalid [catch {counter channel -edge -1} message options] $options
    check_invalid [catch {counter channel} message options] $options
    counter channel -edge 21 -level 18 -positive increase -negative decrease -level_low inverse
    counter clear
    if {[counter count] != 0} {error "PCNT initial count"}
    counter start
    if {![catch {counter channel -edge 17}]} {error "PCNT channel while enabled"}
    counter stop
    counter clear
    if {[counter count] != 0} {error "PCNT clear"}
} finally {counter destroy}
pcnt create counter
counter destroy
puts "PCNT channel, start, stop, clear and reopen checks passed"
