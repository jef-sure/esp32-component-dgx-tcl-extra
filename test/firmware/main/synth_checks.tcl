# Sounds and music of jef-sure/fm-synthesizer: the folder sounds/ built into the firmware (&test) and as a file of the
# pack, the mixer on I2S and on PWM. beep is 0.1 s, tune about half a second, round goes round.
sounds create built &test
sounds create packed &res sounds/test.bin
if {[built sounds] ne "beep" || [built musics] ne "round tune"} {error "the names: [built sounds] / [built musics]"}
if {[packed sounds] ne [built sounds] || [packed musics] ne [built musics]} {error "the names of the pack's file"}
expect_code [catch {sounds create bad_sounds &res www/index.html} message options] $options ESP_ERR_NOT_SUPPORTED "no file of sounds"
expect_code [catch {sounds create bad_sounds &res sounds/none.bin} message options] $options ESP_ERR_NOT_FOUND "no such file of sounds"
expect_code [catch {sounds create bad_sounds &res sounds/damaged.bin} message options] $options ESP_ERR_NOT_SUPPORTED "a damaged file of sounds"

i2s_tx create mix_speaker -bclk 21 -ws 18 -dout 17 -rate 16000
check_invalid [catch {mixer create bad_mixer -sounds built -output built} message options] $options
check_invalid [catch {mixer create bad_mixer -sounds built -output mix_speaker -voices 0} message options] $options
mixer create mix -sounds built -output mix_speaker -voices 4
try {
    # the output is the mixer's while it lives
    expect_code [catch {mix_speaker write [binary format s 0]} message options] $options ESP_ERR_INVALID_STATE "an output the mixer holds"
    expect_code [catch {mixer create bad_mixer -sounds built -output mix_speaker} message options] $options ESP_ERR_INVALID_STATE "two mixers on one output"
    # a sound by its name and by its number
    if {[mix play beep] < 0 || [mix play 0 -volume 128 -pan -60] < 0 || ![mix busy]} {error "mixer play"}
    expect_code [catch {mix play nothing} message options] $options ESP_ERR_NOT_FOUND "a sound of no such name"
    expect_code [catch {mix play 1} message options] $options ESP_ERR_NOT_FOUND "a sound of no such number"
    check_invalid [catch {mix play beep -volume 256} message options] $options
    check_invalid [catch {mix play beep -pan 128} message options] $options
    if {![mix wait -timeout 2000] || [mix busy]} {error "the beep did not end"}
    # the wait ends when the last samples have gone out, not when the mixer has made them: the beep of 100 ms comes after
    # the 32 ms of silence the output starts with
    set beep_early 1
    set beep_late 0
    after 115 {set beep_early 0}
    set late_timer [after 300 {set beep_late 1}]
    mix play beep
    mix wait
    if {$beep_early || $beep_late} {error "the wait for a beep: early $beep_early, late $beep_late"}
    after cancel $late_timer
    # a music that ends by itself
    if {![mix music tune] || [mix playing] ne "tune"} {error "the music tune: [mix playing]"}
    if {![mix wait -timeout 3000] || [mix playing] ne ""} {error "the tune did not end"}
    # one that goes round: the wait gives up, a fade to silence ends it
    mix music round
    if {[mix wait -timeout 300] || [mix playing] ne "round"} {error "a music that goes round ended"}
    mix volume 200
    mix effects_volume 100
    mix music_volume 150
    mix music_level 50 -time 100
    if {[mix music "" -fade 200]} {error "silence asked for, a music said to play"}
    if {![mix wait -timeout 2000]} {error "the fade did not end the music"}
    expect_code [catch {mix music nothing} message options] $options ESP_ERR_NOT_FOUND "a music of no such name"
    check_invalid [catch {mix music tune -fade 70000} message options] $options
    check_invalid [catch {mix music_level 101} message options] $options
    check_invalid [catch {mix volume -1} message options] $options
    check_invalid [catch {mix wait -timeout -2} message options] $options
    # the output stopped: the mixer is silent, and the wait for its end goes on
    mix music round
    after 100
    mix_speaker stop
    if {![mix wait -timeout 1000] || [mix playing] ne ""} {error "the mixer after its output was stopped"}
    # stopped before the stream began, and while a music fades out
    mix music round
    mix_speaker stop
    if {![mix wait -timeout 1000] || [mix playing] ne ""} {error "a stop right after the music was asked for"}
    mix music round
    after 100
    mix music tune -fade 5000
    mix_speaker stop
    if {![mix wait -timeout 1000] || [mix playing] ne ""} {error "a stop while a music fades out"}
    # asked for right after a stop: the old music is gone, the new one plays
    for {set i 0} {$i < 20} {incr i} {
        mix music round
        after [expr {$i % 4 * 7}]
        mix_speaker stop
        mix music tune
        if {[mix playing] ne "tune"} {error "the music after a stop: [mix playing]"}
        after 40
        if {[mix playing] ne "tune"} {error "the music after a stop is lost, turn $i"}
    }
    if {![mix wait -timeout 3000]} {error "the tune after the stops"}
    # a sound asked for while the stream stops starts it again
    after 150
    mix play beep
    if {![mix wait -timeout 2000]} {error "a beep after the stream stopped"}
} finally {
    mix destroy
}
# the mixer's task gives the output back a moment later
after 100
if {[mix_speaker write [binary format s 0]] != 1} {error "the output after the mixer"}
mix_speaker destroy

# the output destroyed first, at different moments of the stream: the wait ends, nothing more is taken
for {set i 0} {$i < 20} {incr i} {
    i2s_tx create gone_speaker -bclk 21 -ws 18 -dout 17 -rate 16000
    mixer create gone_mix -sounds built -output gone_speaker
    gone_mix music round
    after [expr {$i % 5 * 5}]
    gone_speaker destroy
    if {![gone_mix wait -timeout 2000]} {error "the wait on a destroyed output, turn $i"}
    expect_code [catch {gone_mix play beep} message options] $options ESP_ERR_INVALID_STATE "a sound on a destroyed output"
    gone_mix destroy
    after 60
}

# PWM, from the pack's file; the sounds destroyed while the mixer plays them stay until it ends
pwm_audio create mix_tone -pin 17
check_invalid [catch {mixer create bad_mixer -sounds built -output mix_tone -rate 7999 -factor 1} message options] $options
mixer create pmix -sounds packed -output mix_tone -rate 16000 -factor 4
packed destroy
try {
    pmix music tune
    if {![pmix wait -timeout 3000]} {error "the tune on PWM"}
    pmix music tune
    mix_tone stop
    if {![pmix wait -timeout 1000]} {error "a stop on PWM right after the music was asked for"}
    pmix music tune
    after 50
    mix_tone stop
    pmix play beep
    if {![pmix wait -timeout 1000] || [pmix playing] ne ""} {error "a beep on PWM after a stop"}
} finally {
    pmix destroy
}
after 100
# stops at different moments of the stream, with a sound right after, heard to its end, and without; between mixers the output plays by itself
for {set i 0} {$i < 24} {incr i} {
    mixer create turn_mix -sounds built -output mix_tone -rate 16000 -factor [expr {$i % 4 + 1}] -linear [expr {$i % 2}]
    turn_mix music round
    after [expr {$i % 6 * 6}]
    mix_tone stop
    if {$i % 3} {
        turn_mix play beep
        if {[turn_mix playing] ne ""} {error "the music on PWM after a stop and a beep, turn $i"}
        set beep_early 1
        after 90 {set beep_early 0}
    }
    if {![turn_mix wait -timeout 1000] || [turn_mix playing] ne "" || [turn_mix busy]} {error "PWM after a stop, turn $i"}
    if {$i % 3 && $beep_early} {error "the beep of 100 ms on PWM after a stop was cut or lost, turn $i"}
    turn_mix music round
    after 20
    turn_mix destroy
    for {set tries 0} {[mix_tone busy]} {incr tries} {
        if {$tries > 50} {error "PWM is not given back, turn $i"}
        after 10
    }
    if {[mix_tone play &pcm_sample -factor 4] != 8} {error "PWM between mixers, turn $i"}
}
# many starts and stops of the timer of PWM close together: one lost would leave the last play waiting for ever
for {set i 0} {$i < 150} {incr i} {
    mixer create quick_mix -sounds built -output mix_tone -rate 16000 -factor [expr {$i % 4 + 1}]
    quick_mix music round
    after [expr {$i % 7}]
    mix_tone stop
    quick_mix music round
    after [expr {$i % 3}]
    mix_tone stop
    if {![quick_mix wait -timeout 1000]} {error "PWM after quick stops, turn $i"}
    quick_mix destroy
    while {[mix_tone busy]} {after 1}
    mix_tone play &pcm_sample -factor 4
}
# the output is free for its own play again
if {[mix_tone play &pcm_sample -factor 4] != 8} {error "PWM after the mixer"}
mix_tone destroy
built destroy
puts "Sounds and mixer checks passed"
