# The ADC constructor must reject an invalid pin without taking resources, and
# leave the name available for a second attempt. Built on chips with an ADC.
foreach attempt {1 2} {
    set status [catch {adc create bad_adc -pin -1} message options]
    if {$status != 1 || [lrange [dict get $options -errorcode] 0 1] ne {ESP_ERR ESP_ERR_INVALID_ARG}} {
        error "expected ESP_ERR_INVALID_ARG, got $status $options"
    }
}
