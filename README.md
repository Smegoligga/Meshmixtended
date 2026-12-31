# Meshmixtended

Fixes and extras for Autodesk Meshmixer 3.5.474 on Windows. It runs on top of your own copy of Meshmixer. It has none of Autodesk's files in it and never changes `meshmixer.exe`, so the stock program stays as it was.

Not made or endorsed by Autodesk.

## Use

Download: [Meshmixtended-test7.zip](https://github.com/Smegoligga/Meshmixtended/raw/main/download/Meshmixtended-test7.zip)

1. Unzip it and put `Meshmixtended.exe` and `MeshmixtendedCore.dll` in the same folder, anywhere.
2. Run `Meshmixtended.exe`. Dropping a scan on it opens the scan.

To open scans with it by double click: right-click an STL file > Open with > Choose another app > Meshmixtended, and tick Always. It is in that list once it has been started. If the title bar says Autodesk Meshmixer, the scan opened in the stock version and none of this applies.

If Meshmixer is pinned to the taskbar, the first start asks whether that icon should open Meshmixtended. The tray icon's menu changes it at any time. Change it back there before deleting Meshmixtended.

Start Meshmixer from any other shortcut to use the stock version. Both can be open together. The fixes only apply to version 3.5.474.

## Fixed

- Crash when Make Solid runs more than once on some scans.
- Crash when Escape is pressed while Meshmixer is still working on something.
- Crash when a tool is started, accepted or cancelled while another one is closing, such as key 1 after Make Solid.
- Crash with the stencil brush after everything was deleted.
- Crash when Make Solid starts with nothing to work on, or when the accuracy needs more memory than the PC has. The accuracy is only lowered when it would not have fit, and a message says so.
- The scan turning purple or dark red, with Extrude doing nothing. It happened when the edge of the selection touched itself at a single corner, such as two holes that meet at a point, or when only part of the scan was selected and it reached the open edge. Such a part is now extruded from one row of triangles inside the edge.
- Models turning pink and inside out after Extrude. X, Y and Z ignored which way the scan faces, so a jaw with its teeth down got its base pushed through the teeth. A negative offset now always puts the base behind the scan.
- Bridge and Handle saying "unknown fatal error" when they only needed a different selection. The message now says what to select.
- Lag with the stencil brush (Sculpt > Surface). Moving the mouse no longer recalculates the brush. It only does that while painting.
- Large STL files open faster: 2.3 million triangles went from 38 to 8 seconds on the test machine.

## Added

- Opens maximised.
- Tool windows open with the settings last used in them. There is no button for it, they are kept as you change them. Extrude always starts at -10 mm, and at Y axis and Flat until you pick something else.
- Sculpt stays on Volume or Surface, whichever was used last.
- An imported stencil is selected right away, and the import window remembers its folder.
- Export opens in the folder the scan came from.
- Gives memory it no longer needs back to Windows when you switch to another program.
- Shows Meshmixer's own icon, read from your copy. `Icon=Meshmixtended` in the settings gives it its own.
- Preferences has a Keybinds tab: search, change, unbind, reset one or reset all.

| Key | Does |
|---|---|
| F6 | Cleans the edge of the selection, then opens Extrude |
| F7 | Saves the scene and opens it again. Clears undo, so use Save As afterwards |
| F8 | Selects the whole scan, cleans the edge, opens Extrude |
| F9 | Saves a snapshot to `Documents\Meshmixtended` |
| Ctrl+F7 | Compacts all meshes |

Starting values and the keys above are in the tray icon > Open settings.

## If it uses a lot of memory

- Make Solid keeps the original scan as a hidden object. Delete the ones you don't need in the object list (Ctrl+Shift+O).
- Actions > Discard Undo History frees the undo steps.

## Known problems

- A base over holes that touch has a few overlapping edges at that point. Make Solid cleans them up.

If it crashes, the message says where, and `%APPDATA%\Meshmixtended\crash.txt` has the rest. That file has program addresses only, no file names.

## What it changes on the PC

- `%APPDATA%\Autodesk\meshmixer.ini`: turns on Meshmixer's own `SaveToolSettings`, and its local control port while Meshmixtended runs. The first version is kept next to it as `meshmixer.ini.before-meshmixtended`.
- Adds itself to the Open with list for STL, OBJ, PLY and MIX files, for the current user.
- Its own files are in `%APPDATA%\Meshmixtended` and `Documents\Meshmixtended`.

To remove it, delete the two program files and those two folders.

## Build

Needs Python on Linux or WSL.

```
pip install ziglang==0.17.1
sh build.sh
```

The tests in `tests/` run under Wine. `third_party/mm-api` is Autodesk's MIT-licensed sample code and is only used by them.
