#!/usr/bin/env python3
"""AAL: per-game Anti-Lag toggle + display color control for X11/XFCE. Run with --daemon for color/night shift at login."""
import json, re, shutil, subprocess, sys, time
from pathlib import Path
CFG = Path.home() / ".config/aal"; GAMES = CFG / "games.conf"; COLOR = CFG / "color.json"
CFG.mkdir(parents=True, exist_ok=True)
DEF = dict(saturation=1.0, brightness=1.0, gamma=1.0, temp=6500, night_on=False, auto=False, start="21:00", end="07:00", night_temp=3400)

def load_color():
    try: return {**DEF, **json.loads(COLOR.read_text())}
    except Exception: return dict(DEF)

def kelvin_rgb(k):  # Tanner Helland approximation
    t = k / 100
    r = 1.0 if t <= 66 else min(1, max(0, 329.7 * ((t - 60) ** -0.1332) / 255))
    g = (99.47 * __import__("math").log(t) - 161.12) / 255 if t <= 66 else 288.12 * ((t - 60) ** -0.0755) / 255
    b = 1.0 if t >= 66 else 0.0 if t <= 19 else (138.52 * __import__("math").log(t - 10) - 305.04) / 255
    return tuple(min(1, max(0.05, x)) for x in (r, g, b))

def outputs():
    out = subprocess.run(["xrandr", "--query"], capture_output=True, text=True).stdout
    return re.findall(r"^(\S+) connected", out, re.M)

def is_night(c):
    if not c["auto"]: return c["night_on"]
    n = time.strftime("%H:%M"); s, e = c["start"], c["end"]
    return (s <= n or n < e) if s > e else (s <= n < e)

_last_sat = [1.0]
def apply(c=None):
    c = c or load_color()
    k = c["night_temp"] if is_night(c) else c["temp"]
    r, g, b = kelvin_rgb(k); gm = c["gamma"]
    vib, sat = shutil.which("vibrant-cli"), float(c["saturation"])
    for o in outputs():
        subprocess.run(["xrandr", "--output", o, "--brightness", str(c["brightness"]),
                        "--gamma", f"{r*gm:.3f}:{g*gm:.3f}:{b*gm:.3f}"], capture_output=True)
        if vib and (sat != 1.0 or _last_sat[0] != 1.0):  # saturation via the CTM (libvibrant)
            subprocess.run([vib, o, f"{sat:.2f}"], capture_output=True)
    _last_sat[0] = sat

def steam_games():
    roots = [Path.home() / p for p in (".local/share/Steam", ".steam/steam", ".var/app/com.valvesoftware.Steam/.local/share/Steam")]
    libs = set()
    for r in roots:
        v = r / "steamapps/libraryfolders.vdf"
        if v.exists():
            libs.add(r / "steamapps"); libs |= {Path(p) / "steamapps" for p in re.findall(r'"path"\s+"([^"]+)"', v.read_text())}
    games = {}
    for lib in libs:
        for m in lib.glob("appmanifest_*.acf"):
            t = m.read_text(errors="ignore"); i = re.search(r'"appid"\s+"(\d+)"', t); n = re.search(r'"name"\s+"([^"]+)"', t)
            if i and n and not re.match(r"Proton|Steam Linux Runtime|Steamworks", n.group(1)): games[i.group(1)] = n.group(1)
    return dict(sorted(games.items(), key=lambda kv: kv[1].lower()))

def read_games():
    st = dict(depth=2, all=False, keys=set())
    if GAMES.exists():
        for l in GAMES.read_text().split("\n"):
            if l.startswith("depth:"): st["depth"] = int(l[6:] or 2)
            elif l == "all": st["all"] = True
            elif l.startswith(("steam:", "exe:")): st["keys"].add(l)
    return st

def write_games(st):
    lines = [f"depth:{st['depth']}"] + (["all"] if st["all"] else []) + sorted(st["keys"])
    GAMES.write_text("\n".join(lines) + "\n")

def gui():
    import gi; gi.require_version("Gtk", "3.0"); from gi.repository import Gtk
    st, col = read_games(), load_color()
    win = Gtk.Window(title="AAL - Anti-Lag & Color"); win.set_default_size(520, 560); win.connect("destroy", Gtk.main_quit)
    nb = Gtk.Notebook(); win.add(nb)
    # Games tab
    box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8, margin=10); nb.append_page(box, Gtk.Label(label="Anti-Lag"))
    allsw = Gtk.CheckButton(label="Enable for ALL Vulkan games (system-wide)"); allsw.set_active(st["all"]); box.pack_start(allsw, False, False, 0)
    dep = Gtk.SpinButton.new_with_range(1, 4, 1); dep.set_value(st["depth"])
    row = Gtk.Box(spacing=8); row.pack_start(Gtk.Label(label="Max frames in flight (1 = lowest latency)"), False, False, 0); row.pack_start(dep, False, False, 0); box.pack_start(row, False, False, 0)
    store = Gtk.ListStore(bool, str, str)
    for appid, name in steam_games().items(): store.append([f"steam:{appid}" in st["keys"], name, f"steam:{appid}"])
    for k in sorted(x for x in st["keys"] if x.startswith("exe:")): store.append([True, k[4:], k])
    tv = Gtk.TreeView(model=store); cell = Gtk.CellRendererToggle()
    def save(*_):
        st.update(all=allsw.get_active(), depth=int(dep.get_value()), keys={r[2] for r in store if r[0]}); write_games(st)
    def toggled(_, p): store[p][0] = not store[p][0]; save()
    cell.connect("toggled", toggled)
    tv.append_column(Gtk.TreeViewColumn("On", cell, active=0)); tv.append_column(Gtk.TreeViewColumn("Game", Gtk.CellRendererText(), text=1))
    sw = Gtk.ScrolledWindow(); sw.add(tv); box.pack_start(sw, True, True, 0)
    ent = Gtk.Entry(placeholder_text="Add non-Steam game by exe name, e.g. game.exe"); add = Gtk.Button(label="Add")
    def add_exe(_):
        t = ent.get_text().strip()
        if t: store.append([True, t, f"exe:{t}"]); ent.set_text(""); save()
    add.connect("clicked", add_exe); r2 = Gtk.Box(spacing=6); r2.pack_start(ent, True, True, 0); r2.pack_start(add, False, False, 0); box.pack_start(r2, False, False, 0)
    allsw.connect("toggled", save); dep.connect("value-changed", save)
    box.pack_start(Gtk.Label(label="Restart a game after changing its setting."), False, False, 0)
    # Display tab
    cb = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8, margin=10); nb.append_page(cb, Gtk.Label(label="Display"))
    def slider(label, key, lo, hi, step):
        cb.pack_start(Gtk.Label(label=label, xalign=0), False, False, 0)
        s = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, lo, hi, step); s.set_value(col[key]); s.set_value_pos(Gtk.PositionType.RIGHT)
        def ch(w): col[key] = w.get_value(); COLOR.write_text(json.dumps(col)); apply(col)
        s.connect("value-changed", ch); cb.pack_start(s, False, False, 0)
    if shutil.which("vibrant-cli"): slider("Saturation (1.0 = normal)", "saturation", 0.0, 2.0, 0.01)
    else: cb.pack_start(Gtk.Label(label="Saturation unavailable: vibrant-cli not found (re-run install.sh)", xalign=0), False, False, 0)
    slider("Brightness", "brightness", 0.3, 1.5, 0.01); slider("Gamma", "gamma", 0.5, 2.0, 0.01)
    slider("Color temperature (K)", "temp", 3000, 9000, 100)
    ns = Gtk.CheckButton(label="Night shift now"); ns.set_active(col["night_on"])
    au = Gtk.CheckButton(label="Night shift on a schedule"); au.set_active(col["auto"])
    def tog(_): col.update(night_on=ns.get_active(), auto=au.get_active()); COLOR.write_text(json.dumps(col)); apply(col)
    ns.connect("toggled", tog); au.connect("toggled", tog); cb.pack_start(ns, False, False, 0); cb.pack_start(au, False, False, 0)
    slider("Night temperature (K)", "night_temp", 2000, 6000, 100)
    sr = Gtk.Box(spacing=6)
    for lab, key in (("From", "start"), ("To", "end")):
        e = Gtk.Entry(text=col[key], width_chars=6); sr.pack_start(Gtk.Label(label=lab), False, False, 0); sr.pack_start(e, False, False, 0)
        e.connect("changed", lambda w, k=key: (col.update({k: w.get_text()}), COLOR.write_text(json.dumps(col))))
    cb.pack_start(sr, False, False, 0)
    rb = Gtk.Button(label="Reset"); rb.connect("clicked", lambda _: (COLOR.write_text(json.dumps(DEF)), apply(DEF)))
    cb.pack_start(rb, False, False, 0)
    win.show_all(); Gtk.main()

if __name__ == "__main__":
    if "--daemon" in sys.argv:
        while True: apply(); time.sleep(15)  # re-applies if a game resets the gamma ramp
    elif "--apply" in sys.argv: apply()
    else: gui()
