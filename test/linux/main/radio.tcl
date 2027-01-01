# Stations of run.py at 127.0.0.1:8091.
proc expect_code {status options code what} {
    if {$status != 1 || [lindex [dict get $options -errorcode] 1] ne $code} {error "$what: expected $code, got $status $options"}
}
oo::class create station_player {
    superclass mp3_player
    variable titles
    constructor args {
        set titles {}
        next {*}$args
    }
    method on_title {title} {lappend titles $title}
    method titles {} {return $titles}
}
set base http://127.0.0.1:8091
i2s_tx create speaker -bclk 21 -ws 18 -dout 17 -rate 22050
station_player create radio -output speaker -buffer 8192 -notify

# a file ends; a playlist and a redirection lead to it
foreach path {/tone.mp3 /chunked /moved /list.m3u /list.pls} {
    radio play $base$path
    if {[radio state] ne "playing"} {error "$path: [radio state]"}
    if {![radio wait -timeout 4000]} {error "$path has no end"}
}

expect_code [catch {radio play $base/none} message options] $options ESP_ERR_INVALID_RESPONSE "a page that is not there"
if {$message ne "the server answered with status 404"} {error "the message: $message"}
expect_code [catch {radio play $base/aac} message options] $options ESP_ERR_NOT_SUPPORTED "a station of AAC"
expect_code [catch {radio play $base/hls.m3u8} message options] $options ESP_ERR_NOT_SUPPORTED "HLS"
expect_code [catch {radio play $base/noise} message options] $options ESP_ERR_NOT_SUPPORTED "bytes that are no MP3"
expect_code [catch {radio play $base/circle} message options] $options ESP_ERR_INVALID_RESPONSE "redirections without an end"
expect_code [catch {radio play http://127.0.0.1:9/} message options] $options ESP_ERR_HTTP_CONNECT "nobody there"
set start [uptime]
expect_code [catch {radio play $base/silent -timeout 700} message options] $options ESP_ERR_TIMEOUT "a server that says nothing"
if {[uptime since ms $start] > 1500} {error "the timeout took [uptime since ms $start] ms"}

# a station: its name and two titles, one not in UTF-8
foreach path {/icy /http} {
    radio play $base$path
    if {[radio station] ne "Tone \u266b"} {error "$path: the name of the station: [radio station]"}
    for {set i 0} {$i < 100 && [radio title] ne "Caf\u00e9 - It's two"} {incr i} {after 50}
    if {[radio title] ne "Caf\u00e9 - It's two"} {error "$path: the title: [radio title]"}
    after 20
    if {[lrange [radio titles] end-1 end] ne [list "One" "Caf\u00e9 - It's two"]} {error "$path: the titles: [radio titles]"}
}
# /breaks is gone for 3 s after its first 1.5 s of sound
radio play $base/breaks
after 2400
if {[radio state] ne "waiting"} {error "the station has not broken off: [radio state]"}
for {set i 0} {$i < 80 && [radio state] ne "playing"} {incr i} {after 50}
if {[radio state] ne "playing"} {error "the station has not come back: [radio state]"}
radio stop
if {![radio wait -timeout 1000]} {error "the station after a stop"}
# another station at once, and the player destroyed while it connects and while it plays
for {set i 0} {$i < 4} {incr i} {
    radio play $base/http -timeout 0
    after [expr {$i * 30}]
}
radio play $base/http
radio destroy
after 300
mp3_player create last -output speaker
last play $base/silent -timeout 0
after 100
last destroy
after 1000
speaker destroy
puts "RADIO DONE"
