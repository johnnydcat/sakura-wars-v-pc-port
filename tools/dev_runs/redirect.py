#!/usr/bin/env python3
"""Keep the X window(s) of process PID composite-redirected (offscreen backing pixmap), so that
`import -window` captures them even when other windows cover them. Runs until the process exits."""
import ctypes, ctypes.util, os, sys, time

pid = int(sys.argv[1])
X = ctypes.cdll.LoadLibrary("libX11.so.6")
XC = ctypes.cdll.LoadLibrary("libXcomposite.so.1")
X.XOpenDisplay.restype = ctypes.c_void_p
X.XDefaultRootWindow.restype = ctypes.c_ulong
X.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
X.XInternAtom.restype = ctypes.c_ulong
X.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
X.XQueryTree.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong),
                         ctypes.POINTER(ctypes.POINTER(ctypes.c_ulong)), ctypes.POINTER(ctypes.c_uint)]
X.XGetWindowProperty.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_long, ctypes.c_long, ctypes.c_int,
                                 ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_int),
                                 ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong),
                                 ctypes.POINTER(ctypes.c_void_p)]
X.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]
XC.XCompositeRedirectWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int]
d = X.XOpenDisplay(None)
root = X.XDefaultRootWindow(d)
apid = X.XInternAtom(d, b"_NET_WM_PID", 0)


def wpid(w):
    t = ctypes.c_ulong(); f = ctypes.c_int(); n = ctypes.c_ulong(); a = ctypes.c_ulong(); p = ctypes.c_void_p()
    if X.XGetWindowProperty(d, w, apid, 0, 1, 0, 0, ctypes.byref(t), ctypes.byref(f), ctypes.byref(n), ctypes.byref(a),
                            ctypes.byref(p)) != 0 or not p.value or n.value == 0:
        return None
    return ctypes.cast(p, ctypes.POINTER(ctypes.c_uint32))[0]


def walk(w, out):
    r = ctypes.c_ulong(); par = ctypes.c_ulong(); ch = ctypes.POINTER(ctypes.c_ulong)(); n = ctypes.c_uint()
    if not X.XQueryTree(d, w, ctypes.byref(r), ctypes.byref(par), ctypes.byref(ch), ctypes.byref(n)):
        return
    for i in range(n.value):
        c = ch[i]
        if wpid(c) == pid:
            out.append(c)
        walk(c, out)


done = set()
while os.path.exists(f"/proc/{pid}"):
    ws = []
    walk(root, ws)
    for w in ws:
        if w not in done:
            XC.XCompositeRedirectWindow(d, w, 0)  # CompositeRedirectAutomatic
            X.XSync(d, 0)
            done.add(w)
            print(f"redirected 0x{w:x}", flush=True)
    time.sleep(0.5)
