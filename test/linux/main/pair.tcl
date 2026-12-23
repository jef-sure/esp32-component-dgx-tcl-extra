# UART 1 and UART 2 are connected to each other by run.py.
proc report {name failed message} {
    if {$failed} {error "$name: $message"}
    puts "PASS $name"
}
