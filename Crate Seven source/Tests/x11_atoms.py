"""Creates the window-manager labels a bare test display lacks, then runs a command. Linux test helper only."""
import ctypes, subprocess, sys
x = ctypes.CDLL('libX11.so.6'); x.XOpenDisplay.restype = ctypes.c_void_p; d = x.XOpenDisplay(None)
for a in ('WM_PROTOCOLS WM_TAKE_FOCUS WM_DELETE_WINDOW WM_CHANGE_STATE WM_STATE _NET_WM_PING _NET_WM_WINDOW_TYPE _NET_WM_WINDOW_TYPE_NORMAL _NET_WM_WINDOW_TYPE_COMBO '
          '_KDE_NET_WM_WINDOW_TYPE_OVERRIDE _NET_WM_STATE _NET_WM_STATE_HIDDEN _MOTIF_WM_HINTS _NET_WM_ALLOWED_ACTIONS _NET_FRAME_EXTENTS _NET_WM_STATE_FULLSCREEN').split():
    x.XInternAtom(ctypes.c_void_p(d), a.encode(), 0)
x.XSync(ctypes.c_void_p(d), 0); sys.exit(subprocess.call(sys.argv[1:]))
