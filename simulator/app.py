"""Run from the repository root with make sim."""
import ctypes
import sys
import time
from pathlib import Path

render = ctypes.CDLL(str(Path(__file__).resolve().parents[1] / "build/face.so")).render
render.argtypes = [ctypes.c_uint, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_void_p]
render.restype = None
pixels = ctypes.create_string_buffer(320 * 240 * 3)
modes = "Boot Idle Listen Think Speak Happy Surprise Alert Sleep Offline Error".split()

if "--check" in sys.argv:
    for i in range(len(modes)):
        render(i * 1000, 1, 0, i, pixels)
        assert any(pixels.raw)
    sys.exit(0)

import tkinter as tk
from tkinter import ttk

root = tk.Tk()
root.title("MimirOS  /  BOX-3")
root.configure(bg="#10171e")
screen = tk.Label(root, bg="black", borderwidth=0, cursor="hand2")
screen.pack(padx=18, pady=18)
controls = ttk.Frame(root, padding=12)
controls.pack(fill="x")
mode = ttk.Combobox(controls, values=["Auto"] + modes, state="readonly", width=10)
mode.current(0)
mode.grid(row=0, column=0)
present = tk.BooleanVar(value=True)
ttk.Checkbutton(controls, text="Presence", variable=present).grid(row=0, column=1)
start = time.monotonic()
offset = 0
tap = False


def touch(event):
    global tap
    mode.current(0)
    tap = True


def leave():
    global offset
    present.set(False)
    mode.current(0)
    offset += 120001


def tick():
    global tap
    render(int((time.monotonic()-start)*1000)+offset, present.get(), tap,
           mode.current()-1, pixels)
    tap = False
    screen.image = tk.PhotoImage(data=b"P6\n320 240\n255\n"+pixels.raw, format="PPM")
    screen.configure(image=screen.image)
    root.after(33, tick)


ttk.Button(controls, text="Away +2 min", command=leave).grid(row=0, column=2)
screen.bind("<Button-1>", touch)
tick()
if "--smoke" in sys.argv:
    root.update()
    assert screen.image.width() == 320 and screen.image.height() == 240
    leave()
    tick()
    touch(None)
    tick()
    root.after(100, root.destroy)
root.mainloop()
