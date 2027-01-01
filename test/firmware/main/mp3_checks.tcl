# The player of MP3 on I2S, on PWM and through the mixer. sounds/tone.mp3 is a second of 440 Hz, mono at 22050 Hz.
i2s_tx create mp3_speaker -bclk 4 -ws 18 -dout 17 -rate 44100
check_invalid [catch {mp3_player create bad_player -output nothing} message options] $options
check_invalid [catch {mp3_player create bad_player -output mp3_speaker -buffer 4095} message options] $options
mp3_player create player -output mp3_speaker
try {
    expect_code [catch {mp3_speaker write [binary format s 0]} message options] $options ESP_ERR_INVALID_STATE "an output the player holds"
    expect_code [catch {mp3_player create bad_player -output mp3_speaker} message options] $options ESP_ERR_INVALID_STATE "two players on one output"
    expect_code [catch {player play &res sounds/none.mp3} message options] $options ESP_ERR_NOT_FOUND "no such file"
    expect_code [catch {player play &res www/index.html} message options] $options ESP_ERR_NOT_SUPPORTED "a file that is no MP3"
    check_invalid [catch {player play &res sounds} message options] $options
    check_invalid [catch {player play ftp://localhost/tone.mp3} message options] $options
    check_invalid [catch {player play &res sounds/tone.mp3 -timeout -2} message options] $options
    check_invalid [catch {player volume 256} message options] $options
    if {[player state] ne "idle"} {error "the state before a file: [player state]"}
    # as long as it sounds
    set start [uptime]
    player play &res sounds/tone.mp3
    if {[player state] ne "playing" || [player wait -timeout 300]} {error "the tone is too short: [player state]"}
    if {![player wait -timeout 3000] || [player state] ne "idle"} {error "the tone has no end"}
    set lasted [uptime since ms $start]
    if {$lasted < 950 || $lasted > 1400} {error "a second of sound took $lasted ms"}
    puts "a second of MP3 on I2S: $lasted ms"
    # asked for without a wait; another one in its place; a stop
    player play &res www/index.html -timeout 0
    expect_code [catch {player wait} message options] $options ESP_ERR_NOT_SUPPORTED "the wait for a file that is no MP3"
    for {set i 0} {$i < 10} {incr i} {
        player play &res sounds/tone.mp3 -timeout 0
        after [expr {$i * 3}]
        player volume [expr {$i * 20}]
        player play &res sounds/tone.mp3
        after 20
        player stop
        if {[player state] ne "idle" || ![player wait -timeout 1000]} {error "a stop, turn $i: [player state]"}
    }
    # the output stopped ends the sound
    player volume 255
    player play &res sounds/tone.mp3
    mp3_speaker stop
    if {![player wait -timeout 500]} {error "the player after its output was stopped"}
    player play &res sounds/tone.mp3
    after 100
} finally {
    player destroy
}
after 200
if {[mp3_speaker write [binary format s 0]] != 1} {error "the output after the player"}
mp3_speaker destroy

# the output, then the player destroyed while a file plays
set before [dict get [esp info] heap_internal_free]
for {set i 0} {$i < 8} {incr i} {
    i2s_tx create mp3_speaker -bclk 4 -ws 18 -dout 17 -rate 16000
    mp3_player create player -output mp3_speaker
    player play &res sounds/tone.mp3
    after [expr {$i * 7}]
    if {$i & 1} {
        mp3_speaker destroy
        if {![player wait -timeout 500]} {error "the wait on a destroyed output"}
        expect_code [catch {player play &res sounds/tone.mp3} message options] $options ESP_ERR_INVALID_STATE "a file on a destroyed output"
        player destroy
    } else {
        player destroy
        mp3_speaker destroy
    }
    after 150
}
puts "free memory before and after eight players: $before [dict get [esp info] heap_internal_free]"
