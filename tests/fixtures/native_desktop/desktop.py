"""Desktop test presenters for the RGB output of the same Meo consumer."""
from contextlib import ExitStack
import ctypes as c
import os
from pathlib import Path
import sys
import time


def windows(rgb):
    import tkinter as tk

    window = tk.Tk()
    try:
        window.withdraw()
        window.overrideredirect(True)
        image = tk.PhotoImage(master=window, data=f"P6\n{W} {H}\n255\n".encode() + rgb, format="PPM")
        label = tk.Label(window, image=image, borderwidth=0, highlightthickness=0)
        label.pack()
        window.deiconify()
        window.update()
        if not label.winfo_viewable() or tuple(image.get(8, 8)) != tuple(rgb[3*(8*W+8):3*(8*W+9)]):
            raise RuntimeError("Tk frame did not map")
        window.after(350, window.quit)
        window.mainloop()
    finally:
        window.destroy()


def linux(rgb):
    # WSLg supplies libX11 even on installations without the development headers.
    # Use a local display only. Paint spans, then check a pixel in the server pixmap.
    if not os.environ.get("DISPLAY", "").startswith(":"):
        raise RuntimeError("expected a local X11 display")
    lib = c.CDLL("libX11.so.6")
    ptr, word, num = c.c_void_p, c.c_ulong, c.c_int

    def call(name, result, *types):
        f = getattr(lib, "X" + name)
        f.argtypes, f.restype = types, result
        return f

    with ExitStack() as stack:
        display = call("OpenDisplay", ptr, c.c_char_p)(None)
        if not display:
            raise RuntimeError("no X11 display")
        stack.callback(call("CloseDisplay", num, ptr), display)
        screen = call("DefaultScreen", num, ptr)(display)
        root = call("RootWindow", word, ptr, num)(display, screen)
        depth = call("DefaultDepth", num, ptr, num)(display, screen)
        if depth not in (24, 32):
            raise RuntimeError("expected true color")
        create = call("CreateSimpleWindow", word, ptr, word, num, num, num, num, num, word, word)
        win = create(display, root, 10, 10, W, H, 0, 0, 0)
        stack.callback(call("DestroyWindow", num, ptr, word), display, win)
        canvas = call("CreatePixmap", word, ptr, word, num, num, num)(display, win, W, H, depth)
        stack.callback(call("FreePixmap", num, ptr, word), display, canvas)
        gc = call("CreateGC", ptr, ptr, word, word, ptr)(display, canvas, 0, None)
        if not gc:
            raise RuntimeError("no graphics context")
        stack.callback(call("FreeGC", num, ptr, ptr), display, gc)
        color = call("SetForeground", num, ptr, ptr, word)
        paint = call("FillRectangle", num, ptr, word, ptr, num, num, num, num)
        for y in range(H):
            x = 0
            while x < W:
                at = (y * W + x) * 3
                pixel = rgb[at:at+3]
                start = x
                while x < W and rgb[at:at+3] == pixel:
                    at += 3
                    x += 1
                color(display, gc, int.from_bytes(pixel, "big"))
                paint(display, canvas, gc, start, y, x - start, 1)
        image = call("GetImage", ptr, ptr, word, num, num, num, num, word, num)(
            display, canvas, 8, 8, 1, 1, 0xffffff, 2)
        if not image:
            raise RuntimeError("no pixmap image")
        stack.callback(call("DestroyImage", num, ptr), image)
        if call("GetPixel", word, ptr, num, num)(image, 0, 0) != int.from_bytes(rgb[3*(8*W+8):3*(8*W+9)], "big"):
            raise RuntimeError("pixmap readback failed")
        call("StoreName", num, ptr, word, c.c_char_p)(display, win, b"Meo panel")
        call("SetWindowBackgroundPixmap", num, ptr, word, word)(display, win, canvas)
        call("SelectInput", num, ptr, word, c.c_long)(display, win, 1 << 15)
        call("MapWindow", num, ptr, word)(display, win)
        event = (c.c_long * 24)()
        call("WindowEvent", num, ptr, word, c.c_long, ptr)(display, win, 1 << 15, event)
        call("Sync", num, ptr, num)(display, 0)
        time.sleep(0.35)


if __name__ == "__main__":
    W, H = int(sys.argv[2]), int(sys.argv[3])
    rgb = Path(sys.argv[1]).read_bytes()
    if len(rgb) != W * H * 3:
        raise RuntimeError("incomplete RGB input")
    (windows if os.name == "nt" else linux)(rgb)
    print("displayed")
