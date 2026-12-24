# run.py finds the beep whole in what SDL would play.
sounds create bank &res sounds/test.bin
i2s_tx create speaker -bclk 21 -ws 18 -dout 17 -rate 16000
mixer create mix -sounds bank -output speaker
mix play beep
if {![mix wait -timeout 3000]} {error "the beep through I2S"}
mix destroy
bank destroy
while {[speaker busy]} {after 1}
speaker destroy
puts "MIXER I2S DONE"
