# A slow SPI write on free pins (21, 22, 23) holds the worker of the buses;
# an I2C write queued behind it from another script reaches the slave on the
# jumpers once the SPI write is done.
proc test_io_queue {} {
    fixture i2c_open -sda 17 -scl 19
    spi_bus create queue_bus -host 2 -mosi 21 -miso 22 -sclk 23
    i2c_bus create queue_i2c -port 0 -sda 16 -scl 18
    try {
        spi_device create slow -bus queue_bus -frequency 100000
        i2c_device create queued -bus queue_i2c -address 0x42
        try {
            set data [string repeat x 4000]
            # A write that waits in the queue runs after the SPI write.
            after 10 {queued write [binary format H* a1a2]; set ::queued_done 1}
            slow write $data
            after 30
            if {![info exists ::queued_done]} {error "I2C write queued behind SPI did not finish"}
            same_bytes [fixture i2c_received] [binary format H* a1a2] "I2C write queued behind SPI"
            # The device stays usable.
            queued write [binary format H* c1c2]
            same_bytes [i2c_received] [binary format H* c1c2] "I2C write after the queued one"
        } finally {
            catch {queued destroy}
            catch {slow destroy}
        }
    } finally {
        catch {queue_i2c destroy}
        catch {queue_bus destroy}
        fixture i2c_close
    }
}

if {[fixture wire 18 19]} {
    report "I/O queue" [catch {test_io_queue} message] $message
} else {
    puts "SKIP I/O queue: GPIO18 and GPIO19 are not connected"
}
