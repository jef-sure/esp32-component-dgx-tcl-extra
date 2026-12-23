/* A file of its own: the structure of Linux that takes any speed does not go together with <termios.h>. */
#include <errno.h>
#include <stdlib.h>
#include "uart_speed.h"

#ifdef __linux__
#include <asm/termbits.h>
#include <sys/ioctl.h>

int host_uart_speed(int fd, int baud)
{
    struct termios2 line;
    if (ioctl(fd, TCGETS2, &line) != 0) return -1;
    line.c_cflag &= ~(CBAUD | CBAUD << IBSHIFT);
    line.c_cflag |= BOTHER | BOTHER << IBSHIFT;
    line.c_ispeed = line.c_ospeed = (speed_t)baud;
    if (ioctl(fd, TCSETS2, &line) != 0 || ioctl(fd, TCGETS2, &line) != 0) return -1;
    /* An adapter that has no such speed keeps another one and tells so here; a UART bears an error of 3%. */
    if (llabs((long long)line.c_ospeed - baud) * 100 > (long long)baud * 3) {
        errno = ERANGE;
        return -1;
    }
    return 0;
}

#else
#include <termios.h>
#ifdef __APPLE__
#include <sys/ioctl.h>
#include <IOKit/serial/ioss.h>
#endif

int host_uart_speed(int fd, int baud)
{
    struct termios line;
    if (tcgetattr(fd, &line) != 0) return -1;
    if (cfsetspeed(&line, (speed_t)baud) == 0 && tcsetattr(fd, TCSANOW, &line) == 0) return 0;
#ifdef IOSSIOSPEED
    speed_t speed = (speed_t)baud;
    return ioctl(fd, IOSSIOSPEED, &speed);
#else
    return -1;
#endif
}
#endif
