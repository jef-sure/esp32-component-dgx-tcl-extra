# run.py finds these samples, eight times each, in what SDL would play.
set samples {}
for {set i 0} {$i < 4000} {incr i} {append samples [binary format c [expr {50 + $i % 150}]]}
pwm_audio create tone -pin 17
set begun [uptime]
if {[tone write $samples -linear false] != 4000} {error "PWM audio frames"}
set lasted [uptime since $begun]
if {$lasted < 450 || $lasted > 900} {error "half a second lasted $lasted ms"}
tone destroy
puts "SOUND PWM DONE"
