#pragma once

/* Sets any speed on an open serial port, both ways. 0, or -1 with errno: ERANGE when the port does not run at it. */
int host_uart_speed(int fd, int baud);
