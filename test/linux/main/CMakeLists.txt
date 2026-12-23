idf_component_register(SRCS "main.c" PRIV_REQUIRES esp_partition)
set(shared ../../firmware/main)
# a module for each program of run.py, named by its first script
dgx_tcl_need(unconnected.tcl ${shared}/uart_rs485_checks.tcl ${shared}/modbus_rtu_checks.tcl)
dgx_tcl_need(storage.tcl ${shared}/nvs_checks.tcl)
dgx_tcl_need(${shared}/uart_loopback.tcl ${shared}/uart_only.tcl)
dgx_tcl_need(pair.tcl ${shared}/uart_loopback.tcl ${shared}/pair_modbus_rtu.tcl pair_rs485.tcl)
dgx_tcl_need(port_errors.tcl)
dgx_tcl_need(cut_wire.tcl)
