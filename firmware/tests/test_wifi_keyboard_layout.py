"""Source-level layout regression guard; real LVGL rendering still needs ESP32 testing."""
from pathlib import Path
import re
ui = (Path(__file__).resolve().parents[1] / "src" / "net_ui.inc").read_text()
root = re.search(r"lv_obj_set_size\(menuRoot,(\d+),(\d+)\)", ui)
entry = re.search(r"lv_obj_set_pos\(entry,(\d+),(\d+)\);lv_obj_set_size\(entry,(\d+),(\d+)\)", ui)
kb = re.search(r"lv_obj_set_size\(kb,(\d+),(\d+)\)", ui)
assert root and entry and kb
w, h = map(int, root.groups())
ex, ey, ew, eh = map(int, entry.groups())
kw, kh = map(int, kb.groups())
assert (w,h) == (480,272)
assert "lv_obj_set_style_border_width(menuRoot,0,0)" in ui
assert "lv_obj_set_style_pad_all(menuRoot,0,0)" in ui
assert "lv_obj_align(kb,LV_ALIGN_BOTTOM_MID,0,0)" in ui
assert "lv_obj_set_pos(kb" not in ui
assert "lv_obj_set_y(kb" not in ui
assert "page==MenuPage::Hidden||page==MenuPage::Password" in ui
assert "lv_keyboard_set_textarea(kb,entry)" in ui
assert "lv_textarea_set_password_mode(entry,true)" in ui
ky = h-kh
kx = (w-kw)//2
assert 0 <= kx and kx+kw <= w and 0 <= ky and ky+kh <= h
assert ex >= 0 and ex+ew <= w and ey+eh <= ky
assert kh >= 4*40  # Space for four touch-friendly rows, before theme gaps.
print(f"Wi-Fi keyboard source geometry: {kw}x{kh} at ({kx},{ky}), ends at ({kx+kw-1},{ky+kh-1}); entry ends at y={ey+eh-1}.")

# All five Preferences buttons fit without scrolling, including USB update.
prefs=ui.split("}else if(page==MenuPage::Preferences){",1)[1].split("}else if(page==MenuPage::BootConfirm){",1)[0]
buttons=[tuple(map(int,m)) for m in re.findall(r",([0-9]+),([0-9]+),([0-9]+),([0-9]+),([0-9]+)\);",prefs)]
assert len(buttons)==5 and {b[4] for b in buttons}=={19,20,21,23,25}
last=32
for x,y,bw,bh,action in buttons:
    assert x>=0 and x+bw<=480 and y>=last and y+bh<=272
    last=y+bh
print("PASS five Preferences buttons fit within 480x272, including temperature toggle and USB update")
