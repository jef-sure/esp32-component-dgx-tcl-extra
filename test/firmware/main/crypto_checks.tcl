# The examples of FIPS 180 for SHA-256 and of RFC 4231 for HMAC-SHA-256.
proc hex {bytes} {
    binary scan $bytes H* digits
    return $digits
}
proc check_hex {name got wanted} {
    if {[hex $got] ne $wanted} {error "$name: [hex $got]"}
}
check_hex "SHA-256 of nothing" [crypto sha256 {}] e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
check_hex "SHA-256" [crypto sha256 abc] ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
check_hex "SHA-256 of two blocks" [crypto sha256 abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq] \
    248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1
check_hex "HMAC" [crypto hmac [binary format H* [string repeat 0b 20]] "Hi There"] \
    b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7
check_hex "HMAC with a short key" [crypto hmac Jefe "what do ya want for nothing?"] \
    5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843
check_hex "HMAC with a key longer than a block" \
    [crypto hmac [binary format H* [string repeat aa 131]] "Test Using Larger Than Block-Size Key - Hash Key First"] \
    60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54
if {[string length [crypto hmac key {}]] != 32} {error "HMAC of nothing"}
if {![crypto equal abc abc] || [crypto equal abc abd] || [crypto equal abc ab] || ![crypto equal {} {}]} {error "crypto equal"}
if {[string length [crypto random 16]] != 16 || [crypto equal [crypto random 16] [crypto random 16]]} {error "random bytes"}
if {![catch {crypto random 0}] || ![catch {crypto random 5000}] || ![catch {crypto hmac {} abc}]} {error "crypto arguments"}
set letter "\u041a"
if {![catch {crypto sha256 $letter}]} {error "a character that is no byte"}
puts "Crypto checks passed"
