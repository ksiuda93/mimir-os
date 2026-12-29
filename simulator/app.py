"""Run from the repository root with make sim."""
import ctypes
import sys
import time
from pathlib import Path

lib = ctypes.CDLL(str(Path(__file__).resolve().parents[1] / "build/face.so"))
lib.audio_preview.argtypes = [ctypes.c_int]
lib.audio_preview.restype = None
render = lib.render
lib.touch.argtypes = [ctypes.c_uint, ctypes.c_int, ctypes.c_int, ctypes.c_int]
lib.touch.restype = None
render.argtypes = [ctypes.c_uint, ctypes.c_int, ctypes.c_int, ctypes.c_void_p]
render.restype = ctypes.c_int
pixels = ctypes.create_string_buffer(320 * 240 * 3)
modes = "Boot Idle Listen Think Speak Happy Surprise Alert Sleep Offline Error Purr Wink Yawn Curious".split()

if "--check" in sys.argv:
    for i in range(len(modes)):
        render(i * 1000, 1, i, pixels)
        assert any(pixels.raw)
    for value in [-2, -1, 0, 60, 101]:
        lib.audio_preview(value)
        render(30000, 1, -1, pixels)
        index = 3*(16*320+300)
        assert pixels.raw[index] > 0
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
voice = tk.IntVar(value=0)
mute = tk.BooleanVar(value=False)
ttk.Label(controls, text="Mock speech").grid(row=1, column=0)
ttk.Scale(controls, from_=0, to=100, variable=voice).grid(row=1, column=1)
ttk.Checkbutton(controls, text="Mute", variable=mute).grid(row=1, column=2)
start = time.monotonic()
offset = 0


def now():
    return int((time.monotonic()-start)*1000)+offset


def touch(event, kind):
    mode.current(0)
    lib.touch(now(), kind, event.x, event.y)


def leave():
    global offset
    present.set(False)
    mode.current(0)
    offset += 120001


def tick():
    lib.audio_preview(-1 if mute.get() else voice.get())
    level = render(now(), present.get(), mode.current()-1, pixels)
    root.title(f"MimirOS  /  BOX-3   ·   {level}%")
    screen.image = tk.PhotoImage(data=b"P6\n320 240\n255\n"+pixels.raw, format="PPM")
    screen.configure(image=screen.image)
    root.after(33, tick)


ttk.Button(controls, text="Away +2 min", command=leave).grid(row=0, column=2)
screen.bind("<Button-1>", lambda e: touch(e, 0))
screen.bind("<B1-Motion>", lambda e: touch(e, 1))
screen.bind("<ButtonRelease-1>", lambda e: touch(e, 2))
tick()
if "--smoke" in sys.argv:
    root.update()
    assert screen.image.width() == 320 and screen.image.height() == 240
    leave()
    tick()
    screen.event_generate("<Button-1>", x=160, y=80)
    screen.event_generate("<Motion>", state=0x100, x=160, y=180, when="now")
    screen.event_generate("<ButtonRelease-1>", x=160, y=180)
    level = render(now(), 0, -1, pixels)
    assert level == 30, level
    tick()
    root.after(100, root.destroy)
root.mainloop()
