# Helpers of the checks of a pack of files (res/): the WAV file sounds/beep.wav is 0.1 s of 16-bit mono at 16 kHz, 1600 frames.
proc expect_code {status options code what} {
    if {$status != 1 || [lindex [dict get $options -errorcode] 1] ne $code} {error "$what: expected $code, got $status $options"}
}
