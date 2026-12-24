#!/usr/bin/env python3
"""Install / remove the Project 6 in-game changes (F9 tint, F7 hair probe, F6 AO preview) in a game folder.

  python p6_mod.py status  --game "<game folder>"
  python p6_mod.py enable  --game "<game folder>"
  python p6_mod.py disable --game "<game folder>"

enable : copies the mod files into <game>\\ShaderFixes and adds one include line
         per mod ini under [Include] in d3dx.ini
         (after making a timestamped backup, once per change).
disable: removes those lines. Files stay in ShaderFixes (harmless without the line);
         add --remove-files to delete them too.
Nothing else in d3dx.ini is touched. Line endings of d3dx.ini are preserved.
"""
import argparse, datetime, os, shutil, sys

LINES = ["include = ShaderFixes\\p6_tint.ini", "include = ShaderFixes\\p6_hair.ini", "include = ShaderFixes\\p6_ao.ini", "include = ShaderFixes\\p6_gao.ini"]
FILES = ["p6_tint.ini", "p6_mod_fullscreen_vs.hlsl", "p6_tint_ps.hlsl", "p6_hair.ini", "p6_hair_ps.hlsl", "p6_ao.ini", "p6_ao_ps.hlsl", "p6_gao.ini", "p6_gao_ps.hlsl", "p6_gao_apply_ps.hlsl", "p6_gao_mark_ps.hlsl", "p6_gao_show_ps.hlsl"]


def read(path):
    with open(path, "rb") as f:
        raw = f.read()
    return raw.decode("utf-8", errors="surrogateescape")


def write(path, text):
    with open(path, "wb") as f:
        f.write(text.encode("utf-8", errors="surrogateescape"))


def present(text):
    have = {l.strip().lower() for l in text.splitlines()}
    return [x for x in LINES if x.lower() in have]


def backup(ini):
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    dst = ini + ".bak-p6mod-" + stamp
    shutil.copy2(ini, dst)
    print("backup:", dst)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["status", "enable", "disable"])
    ap.add_argument("--game", required=True)
    ap.add_argument("--remove-files", action="store_true")
    a = ap.parse_args()
    ini = os.path.join(a.game, "d3dx.ini")
    sf = os.path.join(a.game, "ShaderFixes")
    if not os.path.isfile(ini):
        sys.exit("d3dx.ini not found in " + a.game)
    text = read(ini)
    here = os.path.dirname(os.path.abspath(__file__))

    if a.cmd == "status":
        print("include lines present:", present(text) or "none")
        for f in FILES:
            print("  ShaderFixes\\" + f, "exists:", os.path.isfile(os.path.join(sf, f)))
        return

    nl = "\r\n" if "\r\n" in text else "\n"
    if a.cmd == "enable":
        if not os.path.isdir(sf):
            sys.exit("ShaderFixes folder not found in " + a.game)
        for f in FILES:
            shutil.copy2(os.path.join(here, f), os.path.join(sf, f))
        missing = [x for x in LINES if x not in present(text)]
        if not missing:
            print("enabled (include lines already present; files refreshed)")
            return
        lines = text.split(nl)
        for i, l in enumerate(lines):
            if l.strip().lower() == "[include]":
                lines[i + 1:i + 1] = missing
                break
        else:
            sys.exit("[Include] section not found in d3dx.ini; nothing changed")
        backup(ini)
        write(ini, nl.join(lines))
        print("enabled. Start the game; F9 = tint, F7 = hair views, F6 = AO preview, F5 = AO in game.")
    else:
        if present(text):
            gone = {x.lower() for x in LINES}
            lines = [l for l in text.split(nl) if l.strip().lower() not in gone]
            backup(ini)
            write(ini, nl.join(lines))
            print("disabled (include lines removed)")
        else:
            print("include lines were not present; nothing changed")
        if a.remove_files:
            for f in FILES:
                p = os.path.join(sf, f)
                if os.path.isfile(p):
                    os.remove(p)
                    print("removed", p)


if __name__ == "__main__":
    main()
