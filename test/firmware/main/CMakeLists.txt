idf_component_register(SRCS "main.c")
dgx_tcl_need(peripherals.tcl KEEP adc pwm i2c_bus i2c_device spi_bus spi_device uart)
