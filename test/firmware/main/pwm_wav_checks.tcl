pwm_audio create wav_tone -pin 17
try {
    if {[wav_tone play &res sounds/beep.wav -factor 4] != 1600} {error "PWM WAV frames"}
    expect_code [catch {wav_tone play &res www/index.html} message options] $options ESP_ERR_NOT_SUPPORTED "PWM, a file that is no WAV"
} finally {
    wav_tone destroy
}
puts "PWM WAV of a pack checks passed"
