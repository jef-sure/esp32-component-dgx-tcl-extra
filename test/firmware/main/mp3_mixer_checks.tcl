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
after 100
mp3_tone destroy
puts "MP3 player checks passed"
