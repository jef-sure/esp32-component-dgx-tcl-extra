check_invalid [catch {i2s_tx create bad_i2s -bclk 21 -ws 21 -dout 17} message options] $options
check_invalid [catch {i2s_tx create bad_i2s -bclk 21 -ws 18} message options] $options
check_invalid [catch {i2s_tx create bad_i2s -bclk 21 -ws 18 -dout 17 -rate 0} message options] $options
i2s_tx create sound -bclk 21 -ws 18 -dout 17 -rate 16000
try {
    check_invalid [catch {sound write a -bits 16} message options] $options
    check_invalid [catch {sound write ab -channels 3} message options] $options
    if {[sound busy] || [sound write {}] != 0} {error "I2S initial state"}
    if {[sound play &pcm_sample] != 8} {error "I2S flash PCM frames"}
    set data [binary format H* [string repeat 0080ff7f 128]]
    if {[sound write $data -channels 2] != 128} {error "I2S stereo PCM frames"}
    set i2s_heartbeat 0
    after 5 {set i2s_heartbeat [sound busy]; sound stop}
    if {![catch {sound write [binary format H* [string repeat 0080 2048]]}]} {error "I2S stop did not cancel playback"}
    if {!$i2s_heartbeat || [sound busy]} {error "I2S concurrent stop"}
} finally {
    sound destroy
}
i2s_tx create sound -bclk 21 -ws 18 -dout 17
sound destroy
puts "I2S PCM, cancellation and reopen checks passed"
