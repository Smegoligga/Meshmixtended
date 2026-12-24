# Meshmixtended

Fixes and extras for Autodesk Meshmixer 3.5.474 on Windows. It runs on top of your own copy of Meshmixer. It has none of Autodesk's files in it and never changes `meshmixer.exe`, so the stock program stays as it was.

Not made or endorsed by Autodesk.

## Use

Download: [Meshmixtended-test2.zip](https://github.com/Smegoligga/Meshmixtended/raw/main/download/Meshmixtended-test2.zip)

1. Close every Meshmixer window.
2. Unzip it and put `Meshmixtended.exe` and `MeshmixtendedCore.dll` in the same folder, anywhere.
3. Run `Meshmixtended.exe`. Dropping a scan on it opens the scan.

Start Meshmixer from its normal shortcut to use the stock version. The fixes only apply to version 3.5.474.

## Fixed

- Crash when Make Solid runs more than once on some scans.
- Crash when Escape is pressed while Meshmixer is still working on something.
- Large STL files open faster: 2.3 million triangles went from 38 to 8 seconds on the test machine.

## Added

- Opens maximised.
- Tool windows open with the settings last used in them. Extrude always starts at -10 mm, and at Y axis and Flat until you pick something else.
- Sculpt stays on Volume or Surface, whichever was used last.
- An imported stencil is selected right away, and the import window remembers its folder.
- Export opens in the folder the scan came from.
- Preferences has a Keybinds tab: search, change, unbind, reset one or reset all.

| Key | Does |
|---|---|
| F6 | Cleans the edge of the selection, then opens Extrude |
| F7 | Saves the scene and opens it again. Clears undo, so use Save As afterwards |
| F8 | Selects the whole scan, cleans the edge, opens Extrude |
| F9 | Saves a snapshot to `Documents\Meshmixtended` |
| Ctrl+F7 | Compacts all meshes |

Starting values and the keys above are in the tray icon > Open settings.

## Known problems

- A selection sometimes turns purple and Extrude does nothing. The cause isn't known yet. F7 gets out of it.

## What it changes on the PC

- `%APPDATA%\Autodesk\meshmixer.ini`: turns on Meshmixer's own `SaveToolSettings`, and its local control port while Meshmixtended runs. The first version is kept next to it as `meshmixer.ini.before-meshmixtended`.
- Its own files are in `%APPDATA%\Meshmixtended` and `Documents\Meshmixtended`.

To remove it, delete the two program files and those two folders.

## Build

Needs Python on Linux or WSL.

```
pip install ziglang==0.17.1
sh build.sh
```

The tests in `tests/` run under Wine. `third_party/mm-api` is Autodesk's MIT-licensed sample code and is only used by them.
