# Plays the melody kept in flash on each press of BOOT, through an I2S
# amplifier. The pins are those of a MAX98357 wired to the ESP32-S3 DevKit;
# on the Guition JC3248W535 the built-in amplifier uses BCLK 42, WS 2, DOUT 41.
set bclk 1
set ws 2
set dout 39
i2s_tx create speaker -bclk $bclk -ws $ws -dout $dout -rate 16000
gpio mode 0 pullup
puts "Press BOOT to play the melody"
while {1} {
    gpio wait 0 falling
    # Let the contacts settle, then check that the button is still down.
    after 30
    if {![gpio get 0]} {
        puts "Played [speaker play &melody16] samples"
        while {![gpio get 0]} {after 10}
    }
}
