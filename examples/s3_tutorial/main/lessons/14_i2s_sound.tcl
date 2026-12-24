# Plays a tune written as notes, over and over, through an I2S amplifier, and
# strikes a bell over it on each press of BOOT. The mixer adds them up. The pins
# are those of a MAX98357 wired to the ESP32-S3 DevKit; on the Guition
# JC3248W535 the built-in amplifier uses BCLK 42, WS 2, DOUT 41.
set bclk 1
set ws 2
set dout 39
# 22050 Hz is the rate the bell is recorded at.
i2s_tx create speaker -bclk $bclk -ws $ws -dout $dout -rate 22050
sounds create bank &sounds
puts "Sounds: [bank sounds], tunes: [bank musics]"
mixer create mix -sounds bank -output speaker
mix music tune
gpio mode 0 pullup
puts "Press BOOT to strike the bell"
while {1} {
    gpio wait 0 falling
    # Let the contacts settle, then check that the button is still down.
    after 30
    if {![gpio get 0]} {
        # The tune steps back for the bell and returns.
        mix music_level 40 -time 100
        mix play bell
        puts "Bell"
        after 800
        mix music_level 100 -time 600
        while {![gpio get 0]} {after 10}
    }
}
