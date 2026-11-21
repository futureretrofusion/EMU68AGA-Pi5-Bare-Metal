#!/usr/bin/env python3
"""Capture Raspberry Pi 5 native Emu68 debug-UART FRFLOG19 text.
Connection: Pi 5 debug header via compatible 3.3V UART USB adapter / Pi Debug Probe.
Usage: python3 capture_pi5_emu68.py /dev/ttyUSB0 [115200]
Output: ~/Downloads/EMU68_PI5_LOGS/<timestamp>.log (raw bytes preserved).
Requires no third-party Python packages.
"""
import os, sys, time, datetime, termios, select, pathlib
if len(sys.argv)<2:
    raise SystemExit("Usage: python3 capture_pi5_emu68.py /dev/ttyUSB0 [baud]")
device=sys.argv[1]
baud=int(sys.argv[2]) if len(sys.argv)>2 else 115200
rates={9600:termios.B9600,19200:termios.B19200,38400:termios.B38400,57600:termios.B57600,115200:termios.B115200,230400:termios.B230400,460800:termios.B460800,921600:termios.B921600}
if baud not in rates:raise SystemExit("Unsupported baud rate")
output=pathlib.Path.home()/"Downloads"/"EMU68_PI5_LOGS"
output.mkdir(parents=True,exist_ok=True)
path=output/(datetime.datetime.now().strftime("emu68_pi5_%Y%m%d_%H%M%S")+".log")
fd=os.open(device,os.O_RDONLY|os.O_NOCTTY|os.O_NONBLOCK)
try:
    attrs=termios.tcgetattr(fd)
    attrs[0]=termios.IGNPAR
    attrs[1]=0
    attrs[2]=termios.CS8|termios.CREAD|termios.CLOCAL
    attrs[3]=0
    attrs[4]=attrs[5]=rates[baud]
    attrs[6][termios.VMIN]=0
    attrs[6][termios.VTIME]=0
    termios.tcsetattr(fd,termios.TCSANOW,attrs)
    print("Capturing",device,"at",baud,"baud into",path,flush=True)
    with open(path,"ab",buffering=0) as f:
        while True:
            ready,_,_=select.select([fd],[],[],1.0)
            if not ready:continue
            try:data=os.read(fd,4096)
            except BlockingIOError:continue
            if data:
                f.write(data)
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
except KeyboardInterrupt:
    print("\nSaved",path)
finally:
    os.close(fd)
