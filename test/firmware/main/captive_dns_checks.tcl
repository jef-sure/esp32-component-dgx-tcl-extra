# One address for every name, and nothing for what is not a question.
proc dns_question {id name type} {
    set query [binary format SSSSSS $id 0x0100 1 0 0 0]
    foreach label [split $name .] {append query [binary format ca* [string length $label] $label]}
    append query [binary format cSS 0 $type 1]
}
set dns_port 8053
if {![catch {captive_dns create names}] || ![catch {captive_dns create names -address here}] ||
    ![catch {captive_dns create names -address 1.2.3.4 -name x}]} {error "wrong options of captive_dns"}
captive_dns create names -address 127.0.0.1 -port $dns_port
udp_socket create asker
foreach {type count size} {1 1 16 28 0 0} {
    set query [dns_question 4660 connectivitycheck.example.com $type]
    asker send 127.0.0.1 $dns_port $query
    set packet [asker receive -timeout 2000]
    if {$packet eq {}} {error "no answer of captive_dns"}
    set data [dict get $packet data]
    binary scan $data SuSuSuSu id flags questions answers
    if {$id != 4660 || $flags != 0x8580 || $questions != 1 || $answers != $count} {error "the header: $id $flags $questions $answers"}
    if {[string range $data 12 [expr {[string length $query] - 1}]] ne [string range $query 12 end]} {error "the question in the answer"}
    if {[string length $data] != [string length $query] + $size} {error "the size of the answer"}
    if {$count} {
        binary scan [string range $data end-3 end] cu4 address
        if {$address ne {127 0 0 1}} {error "the address $address"}
    }
}
set question [dns_question 1 a.b 1]
foreach wrong [list x [string range $question 0 end-1] [string replace $question 2 2 [binary format c 0x81]] [string range $question 0 13]] {
    if {[names answer $wrong] ne {}} {error "an answer to what is not a question"}
}
# a datagram longer than a question is dropped and the server works on
asker send 127.0.0.1 $dns_port [string repeat x 600]
after 50
asker send 127.0.0.1 $dns_port $question
if {[asker receive -timeout 2000] eq {}} {error "captive_dns stopped"}
names destroy
after 50
# destroyed before its loop has begun: nothing of it is left to run
captive_dns create names -address 127.0.0.1 -port $dns_port
names destroy
after 50
asker destroy
puts "Captive DNS checks passed"
