proc json_same {name got wanted} {
    if {$got ne $wanted} {error "JSON $name: got <$got>, not <$wanted>"}
}
proc json_fails {name code status options} {
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne [list JSON $code]} {
        error "JSON $name: $status <$options>"
    }
}

set answer {
    {"main": {"temp": 21.50, "humidity": 48, "low": -2147483648, "zero": -0},
     "dt": 1766800000000, "lat": 55.7558260, "big": 2147483648, "tiny": 1E-7,
     "ok": true, "off": false, "none": null, "empty": "", "text": "a\"b\\c\/d\n\t\u0041\u00e9\u20ac\ud83d\ude00",
     "list": [1, "two", {"three": [3]}, [], {}], "a b": {"": "no name"}, "k\u0065y": 7, "twice": 1, "twice": 2}
}
foreach {path wanted} {
    {main temp} 21.50 {main humidity} 48 {main low} -2147483648 {main zero} -0 dt 1766800000000 lat 55.7558260 big 2147483648
    tiny 1E-7 ok 1 off 0 none {} empty {} {list 0} 1 {list 1} two {list 2 three 0} 3 {list 3} \[\] {list 4} {{}} key 7 twice 2
} {
    json_same "get $path" [json get $answer {*}$path] $wanted
}
json_same "get of an empty key" [json get $answer "a b" ""] "no name"
json_same "escapes" [json get $answer text] "a\"b\\c/d\n\tA\u00e9\u20ac\U1f600"
json_same "arithmetic" [expr {[json get $answer main temp] * 2 + [json get $answer main humidity]}] 91.0
json_same "a value inside" [json get [json get $answer list 2] three] {[3]}
json_same "NUL" [json get {"a\u0000b"}] "a\x00b"
json_same "half a pair" [json get {"\ud83dx\ude00\ud83d\u0041"}] "\ufffdx\ufffd\ufffdA"
foreach {path wanted} {{} object main object list array text string dt number ok bool off bool none null} {
    json_same "type $path" [json type $answer {*}$path] $wanted
}
foreach {path wanted} {
    main 1 {main temp} 1 none 1 {list 4} 1 {list 5} 0 {list -1} 0 {list 01} 0 {list x} 0 {list 9999999999} 0 {main temp x} 0 mai 0 mainn 0
} {
    json_same "exists $path" [json exists $answer {*}$path] $wanted
}
json_same "items of an array" [json items $answer list] [list 1 two {{"three": [3]}} {[]} {{}}]
json_same "items of an object" [dict get [json items $answer main] humidity] 48
json_same "items of none" [json items {[ ]}][json items {{ }}] {}
json_same "items with spaces" [json items { [ "a b" , "" , null , true ] }] {{a b} {} {} 1}
json_same "last of two keys" [dict get [json items $answer] twice] 2

# the bytes of a network are UTF-8; the same text as characters reads the same
set kitchen "\u041a\u0443\u0445\u043d\u044f"
set bytes [binary format H* 7b226e616d65223a22d09ad183d185d0bdd18f227d]
json_same "UTF-8 bytes" [json get $bytes name] $kitchen
json_same "characters" [json get "{\"name\":\"$kitchen\"}" name] $kitchen
json_same "a character below U+0100" [json get "{\"caf\u00e9\":\"\u00e9\"}" "caf\u00e9"] "\u00e9"

foreach bad [list {} { } "\{" "\[" {[1,]} {[,1]} {{"a"}} {{"a":}} {{"a":1,}} {{a:1}} {[1 2]} {1 2} 01 1. .5 1e - +1 tru truex nul NaN \
    "\"a" {"\x"} {"\u12g4"} {"\u12} {"\u12"} "\[1\}" "\{\"a\":1\]" '1' "\"a\\" "\}" "\"a\nb\"" "\{\"a\": 1, \"b\": \[1, 2"] {
    json_fails "bad <$bad>" SYNTAX [catch {json get $bad} message options] $options
}
json_same "64 levels" [json type [string repeat "\[" 64][string repeat "\]" 64]] array
json_fails "65 levels" DEPTH [catch {json type [string repeat "\[" 65][string repeat "\]" 65]} message options] $options
json_fails "no key" NOTFOUND [catch {json get $answer main wind} message options] $options
json_same "the message" $message {no "wind" in the JSON}
json_fails "no index" NOTFOUND [catch {json type $answer list 5} message options] $options
json_fails "items of a number" TYPE [catch {json items $answer dt} message options] $options

json_same "object" [json object name string $kitchen temp number 21.5 on bool yes list json {[1, 2]}] \
    {{"name":"\u041a\u0443\u0445\u043d\u044f","temp":21.5,"on":true,"list":[1, 2]}}
json_same "empty object and array" [json object][json array string {}] {{}[]}
json_same "array" [json array number {1 -2.5 1e+20}][json array bool {0 true}] {[1,-2.5,1e+20][false,true]}
json_same "a number as a string" [json array string {1 {a b}}] {["1","a b"]}
json_same "one value" [json value string "\"\\\n\x01\x00/\U1f600"] {"\"\\\n\u0001\u0000/\ud83d\ude00"}
json_same "null" [json value json { null }] null
json_same "JSON with characters" [json value json "\[\"$kitchen\"\]"] {["\u041a\u0443\u0445\u043d\u044f"]}
json_same "there and back" [json get [json object "a\"\u20ac" string "x\x00\u00e9\U1f600"] "a\"\u20ac"] "x\x00\u00e9\U1f600"
foreach bad {{} abc 0x10 5. .5 Inf NaN { 5} 5x 007} {
    json_fails "number <$bad>" NUMBER [catch {json value number $bad} message options] $options
}
json_fails "JSON inside" SYNTAX [catch {json object a json "\{"} message options] $options
json_fails "a type" TYPE [catch {json object a text b} message options] $options
json_fails "words" MEMBERS [catch {json object a string} message options] $options
puts "JSON checks passed"
