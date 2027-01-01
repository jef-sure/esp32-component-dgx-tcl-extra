# A file through the mixer, under the sounds of its own.
sounds create mp3_bank &test
i2s_tx create mp3_speaker -bclk 4 -ws 18 -dout 17 -rate 16000
mixer create mp3_mix -sounds mp3_bank -output mp3_speaker
mp3_player create player -output mp3_mix
try {
    expect_code [catch {mp3_player create bad_player -output mp3_mix} message options] $options ESP_ERR_INVALID_STATE "two players on one mixer"
    player play &res sounds/tone.mp3
    after 200
    # the wait of the mixer is for its own sound
    mp3_mix play beep
    if {![mp3_mix wait -timeout 600] || [player state] ne "playing"} {error "a beep over the tone: [player state]"}
    if {![player wait -timeout 3000]} {error "the tone through the mixer"}
    mp3_mix music tune
    if {![mp3_mix wait -timeout 3000]} {error "a tune after the tone"}
    # the output stopped silences both
    player play &res sounds/tone.mp3
    mp3_mix music round
    after 50
    mp3_speaker stop
    if {![player wait -timeout 500] || ![mp3_mix wait -timeout 500]} {error "the mixer and the player after a stop"}
    player play &res sounds/tone.mp3
    after 50
    mp3_mix destroy
    if {![player wait -timeout 500]} {error "the player after its mixer"}
    expect_code [catch {player play &res sounds/tone.mp3} message options] $options ESP_ERR_INVALID_STATE "a file on a destroyed mixer"
} finally {
    player destroy
}
mp3_bank destroy
mp3_speaker destroy

pwm_audio create mp3_tone -pin 17
mp3_player create player -output mp3_tone -rate 16000 -factor 4
player play &res sounds/tone.mp3
if {![player wait -timeout 3000]} {error "the tone on PWM"}
player destroy
mp3_tone destroy

# the output goes from one to the next, each destroyed while it plays
proc hand_over {output} {
    foreach wait {0 30 120} {
        mp3_player create player -output $output
        player play &res sounds/tone.mp3
        after $wait
        player destroy
        mixer create next_mix -sounds next_bank -output $output
        next_mix play beep
        foreach turn {1 2} {
            mp3_player create player -output next_mix
            player play &res sounds/tone.mp3
            after $wait
            player destroy
        }
        next_mix destroy
    }
}
sounds create next_bank &test
i2s_tx create next_speaker -bclk 4 -ws 18 -dout 17 -rate 16000
hand_over next_speaker
if {[next_speaker write [binary format s 0]] != 1} {error "the output after the mixers"}
next_speaker destroy
pwm_audio create next_tone -pin 17
hand_over next_tone
if {[next_tone write [binary format c 0]] != 1} {error "the PWM output after the mixers"}
next_tone destroy
next_bank destroy
puts "MP3 player checks passed"
