i2s_tx create wav_speaker -bclk 21 -ws 18 -dout 17 -rate 16000
try {
    if {[wav_speaker play &res sounds/beep.wav] != 1600} {error "I2S WAV frames"}
    expect_code [catch {wav_speaker play &res www/index.html} message options] $options ESP_ERR_NOT_SUPPORTED "I2S, a file that is no WAV"
    expect_code [catch {wav_speaker play &res sounds/none.wav} message options] $options ESP_ERR_NOT_FOUND "I2S, no such file"
    if {![catch {wav_speaker play &pcm_sample sounds/beep.wav}]} {error "I2S, a path with no pack"}
} finally {
    wav_speaker destroy
}
i2s_tx create wav_speaker -bclk 21 -ws 18 -dout 17 -rate 8000
try {
    if {![catch {wav_speaker play &res sounds/beep.wav} message] || ![string match {*16000 Hz*8000 Hz*} $message]} {
        error "I2S WAV of another rate: $message"
    }
} finally {
    wav_speaker destroy
}
puts "I2S WAV of a pack checks passed"
