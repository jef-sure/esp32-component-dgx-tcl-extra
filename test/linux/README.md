# The component on the computer

A program for the `linux` target of ESP-IDF and `run.py`, which runs its scripts. Pseudo-terminals stand in for serial ports: a loopback, UART 1 and UART 2 connected to each other (RS-485 and Modbus RTU), a port that is not there, one whose other end goes away and one nobody reads. The network checks talk to themselves over the loopback interface, and `run.py` is a client that reads slowly, one that leaves in the middle of an answer, a server of HTTPS, and a radio station, which also redirects, gives playlists, breaks off and refuses. The sets for the peripherals of a chip answer as with nothing connected to them. What `i2s_tx` and `pwm_audio` play SDL writes to a file, where `run.py` looks for every sample; they play once more without an audio device. The mixer plays through both of them, and the sound recorded in its bank is found in the same file; the MP3 player plays a tone, whose length, pitch and volume are measured there at three sample rates. The build packs `test/firmware/main/res` into a file, which stands for the partition of a chip. Most of the scripts are those of `test/firmware`. DGX is taken from a checkout beside this one, and so is fm-synthesizer when there is one, else from the registry; SDL2 and `pkg-config` must be installed, and `openssl` for `run.py`. The checks use the TCP ports 1502, 8080 to 8091, 18883 and 18884.

```sh
idf.py --preview build
python3 run.py build/dgx_tcl_extra_linux.elf
```
