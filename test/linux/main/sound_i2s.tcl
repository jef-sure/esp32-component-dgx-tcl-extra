# run.py finds these samples, each once and in this order, in what SDL would play.
set samples {}
for {set i 1} {$i <= 8000} {incr i} {append samples [binary format s $i]}
i2s_tx create speaker -bclk 21 -ws 18 -dout 17 -rate 16000
set begun [uptime]
if {[speaker write $samples] != 8000} {error "I2S frames"}
set lasted [uptime since $begun]
if {$lasted < 450 || $lasted > 900} {error "half a second lasted $lasted ms"}
after 100 {speaker stop}
set begun [uptime]
if {![catch {speaker write [string repeat "\x00\x10\x00\xf0" 16000]}]} {error "a stopped write"}
set lasted [uptime since $begun]
if {$lasted > 500} {error "the stop took $lasted ms"}
speaker destroy
puts "SOUND I2S DONE"
