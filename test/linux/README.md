# The component on the computer

A program for the `linux` target of ESP-IDF and `run.py`, which runs its scripts with pseudo-terminals in place of serial ports: a loopback, UART 1 and UART 2 connected to each other (RS-485 and Modbus RTU), a port that is not there, one whose other end goes away and one nobody reads. The scripts of the wired checks are those of `test/firmware`. DGX is taken from a checkout beside this one; SDL2 and `pkg-config` must be installed.

```sh
idf.py --preview build
python3 run.py build/dgx_tcl_extra_linux.elf
```
