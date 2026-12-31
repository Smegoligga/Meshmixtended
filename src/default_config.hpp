#pragma once
inline constexpr char kDefaultConfig[] =
R"(; Meshmixtended settings. Save, then tray icon > Reload settings.

[App]
; Blank = find it automatically.
MeshmixerPath=
Maximise=1
; Every tool window opens with the settings you last used in it.
RememberTools=1
; Meshmixer or Meshmixtended: whose icon the window, the taskbar and scan files show.
Icon=Meshmixer

[Meshmixer]
; Written into Meshmixer's own meshmixer.ini before it starts (first use makes a backup).
; Stock Meshmixer reads the same file, so these apply there too.
; Format: Section/Key=value. Remove the ; to use one.
; SaveToolSettings is Meshmixer's own switch for keeping tool settings. It is off by default.
Options/SaveToolSettings=true
;Options/AutoSaveIntervalSeconds=60
;Options/ScreenScalingOverride=1.25

[ToolDefaults]
; What a tool starts with. Format: tool.parameter=value. Lengths take mm: -10mm (scene set to mm).
; Other decimals need a point: 0.5, 1.0. Remembered settings win over these; extrude's offset is
; never remembered, so Extrude always starts at the value here.
; extrude: offset, harden, density, endType 0=Offset 1=Flat, directionType 0=Normal 1=Constant 2=X 3=Y 4=Z
extrude.offset=-10mm
extrude.directionType=3
extrude.endType=1

[Actions]
; Key = Name | step; step; step       Use - for no key. Keys can also be changed in Meshmixer: Preferences > Keybinds.
; Steps: require selection, select all, select optimizeBoundary, begin TOOL, set PARAMETER VALUE,
;        accept, cancel, cancel-if PARAMETER, compact, reopen, snapshot
F6=Safe extrude | cancel-if endType; require selection; select optimizeBoundary; begin extrude
F7=Save and reopen in place | cancel-if endType; reopen
F8=Extrude whole scan | cancel-if endType; select all; select optimizeBoundary; begin extrude
F9=Save a snapshot | snapshot
Ctrl+F7=Compact all meshes | cancel-if endType; compact
-=Open Make Solid | begin makeSolid
-=Open Hollow | begin hollow
-=Open Plane Cut | begin planeCut
-=Open Inspector | begin inspector
-=Open Separate Shells | begin separateShells
-=Open Generate Face Groups | begin generateFaceGroups
)";
