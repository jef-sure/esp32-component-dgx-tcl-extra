# run.py finds the beep whole in what SDL would play, each sample twice, and silence without a step before it.
sounds create bank &res sounds/test.bin
pwm_audio create tone -pin 17
mixer create mix -sounds bank -output tone -rate 16000 -factor 2 -linear false
mix play beep
if {![mix wait -timeout 3000]} {error "the beep through PWM"}
mix destroy
bank destroy
while {[tone busy]} {after 1}
tone destroy
puts "MIXER PWM DONE"
