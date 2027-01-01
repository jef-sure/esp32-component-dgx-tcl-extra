# The ES8311 class against registers kept in a dictionary: nothing answers on the bus of this target.
oo::class create fake_codec {
    superclass es8311
    variable seen
    method write {data args} {
        binary scan $data cucu register value
        dict set seen $register $value
    }
    method transfer {data count args} {
        binary scan $data cu register
        return [binary format c [expr {$register == 0xfd ? 0x83 : 0x11}]]
    }
    method seen {register} {return [dict get $seen $register]}
}
proc refuses {what pattern script} {
    if {![catch {uplevel 1 $script} message] || ![string match $pattern $message]} {error "$what: $message"}
}
i2c_bus create wires -sda 7 -scl 8
refuses "nobody on the bus" ESP_ERR_* {es8311 create codec -bus wires}
refuses "an option without a value" "*option-value pairs" {es8311 create codec -bus}
refuses "an option it has not" "unknown es8311 option: -speed" {es8311 create codec -bus wires -speed 1}
refuses "a rate too high" "*between 8000 and 64000 Hz" {es8311 create codec -bus wires -rate 96000}
refuses "a rate too low for BCLK" "*between 32000 and 64000 Hz" {es8311 create codec -bus wires -rate 16000 -mclk 0}
refuses "a gain too high" "*between -95.5 and 32 dB" {es8311 create codec -bus wires -gain 33}
foreach {rate mclk multiplier oversampling source} {
    16000 1 0x00 0x20 0x3f
    44100 1 0x00 0x10 0x3f
    44100 0 0x18 0x10 0xbf
} {
    fake_codec create codec -bus wires -rate $rate -mclk $mclk -gain -20
    foreach {register expected} [list 0x02 $multiplier 0x04 $oversampling 0x01 $source 0x31 0 0x32 151 0x00 0x80] {
        if {[codec seen [expr {$register}]] != $expected} {error "$rate Hz, register $register: [codec seen [expr {$register}]]"}
    }
    codec destroy
}
fake_codec create codec -bus wires
foreach {decibels expected} {0 191 32 255 -95.5 0 -0.5 190 -6 179} {
    codec gain $decibels
    if {[codec seen 50] != $expected} {error "$decibels dB: [codec seen 50]"}
}
refuses "a gain that is no number" "*between -95.5 and 32 dB" {codec gain loud}
codec mute on
if {[codec seen 49] != 0x60} {error "mute"}
codec mute off
if {[codec seen 49] != 0} {error "sound again"}
codec destroy
wires destroy
puts "ES8311 checks passed"
