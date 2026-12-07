#!/usr/bin/env python3

import time
import serial
import threading

import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation

MAX_LIST_LEN = 500

SERIAL_PORT = "/dev/ttyACM0"
BAUD = 115200
NUM_FIELDS = 2
LABELS = ["Left RPM", "Right RPM"]

def main():

    # TODO: Open your serial port
    ser = serial.Serial(SERIAL_PORT, BAUD, timeout=1)
    series = [[] for x in range(NUM_FIELDS)]
    lock = threading.Lock()

    # TODO: Read from serial
    def read_serial():
        while True:
            line = ser.readline().decode(errors="ignore").strip()
            fields = line.split(",")
            if len(fields) != NUM_FIELDS:
                continue
            # check that all fields are numbers
            all_numbers = True
            for f in fields:
                digits = f
                if f.startswith("-"):
                    digits = f[1:]
                if not digits.isdigit():
                    all_numbers = False
            if not all_numbers:
                continue
            values = [int(f) for f in fields]
            with lock:
                for buf, value in zip(series, values): # pairs series[i] with values[i]
                    buf.append(value)
                    if len(buf) > MAX_LIST_LEN:
                        buf.pop(0) # remove oldest value
    threading.Thread(target=read_serial).start()

    # TODO: Generate plots via matplotlib
    fig, ax = plt.subplots()
    lines = [ax.plot([], [], label=name)[0] for name in LABELS]
    ax.set_ylabel("Speed (RPM)")
    ax.legend(loc="upper left")
    ax.set_xlim(0, MAX_LIST_LEN)
    ax.set_ylim(-100, 100)

    def update(frame):
        with lock:
            data = [list(buf) for buf in series]
        for line, ys in zip(lines, data):
            line.set_data(range(len(ys)), ys)
        ax.relim()
        ax.autoscale_view(scalex=False)
        return lines
    
    anim = FuncAnimation(fig, update, interval=50, cache_frame_data=False)
    plt.show()


if __name__ == "__main__":
    main()