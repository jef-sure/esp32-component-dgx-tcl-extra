check_invalid [catch {pwm_audio create bad_audio -pin -1} message options] $options
check_invalid [catch {pwm_audio create bad_audio} message options] $options
pwm_audio create tone -pin 17
try {
    check_invalid [catch {tone write a -factor 0} message options] $options
    check_invalid [catch {tone write a -rate 16000 -factor 8} message options] $options
    if {![catch {pwm create conflict -pin 17}]} {error "PWM audio pin not reserved"}
    if {[tone play &pcm_sample -factor 4] != 8} {error "PWM audio flash PCM"}
    set data [binary format H* [string repeat 0080ff80 128]]
    foreach linear {true false} {
        if {[tone write $data -factor 8 -linear $linear] != 512} {error "PWM audio frame count"}
    }
    set pwm_audio_heartbeat 0
    after 5 {set pwm_audio_heartbeat [tone busy]; tone stop}
    if {![catch {tone write [binary format H* [string repeat 80 4096]]}]} {error "PWM audio stop"}
    if {!$pwm_audio_heartbeat || [tone busy]} {error "PWM audio concurrency"}
} finally {
    tone destroy
}
pwm create released_audio_pin -pin 17
released_audio_pin destroy
puts "PWM audio PCM, interpolation, stop and resource checks passed"
