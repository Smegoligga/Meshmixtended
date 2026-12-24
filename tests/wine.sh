#!/bin/bash
# End-to-end run under Wine + Xvfb against fake_meshmixer. Usage: wine.sh <dir with meshmixer.exe, poke.exe>
export WINEDEBUG=-all; T=$1; C=$WINEPREFIX/drive_c; U=$(ls -d $C/users/*/AppData/Roaming | grep -v Public | head -1); A="$U/Meshmixtended"
rm -rf "$A" $C/fake.* ; openbox >/dev/null 2>&1 &
M=./Meshmixtended.exe; poke() { wine $T/poke.exe "$@"; }; do_() { echo "$*" > $C/fake.tmp; mv $C/fake.tmp $C/fake.do; sleep 2; }
mark() { echo "=== $*" >> $C/fake.log; }
mkdir -p "$A"; sed -n '/R"(/,/^)"/p' src/default_config.hpp | sed '1s/.*R"(//;$d' | sed "s#^MeshmixerPath=#MeshmixerPath=Z:${T//\//\\\\}\\\\meshmixer.exe#" > "$A/Meshmixtended.ini"
wine $M "a b.stl" & sleep 5
mark "own D key: open extrude"; do_ open extrude
mark "user picks Z axis"; do_ user directionType 4; do_ close; cat "$A/remembered.txt" | sed 's/^/   saved /'
mark "open extrude again: expect Z"; do_ open extrude; do_ close
mark "extract must not match"; do_ open extract; do_ close
mark "F6 with no selection"; poke key 117; sleep 2
mark "F8"; poke key 119; sleep 2
mark "F6 while extrude is open"; poke key 117; sleep 2
mark "F7"; poke key 118; sleep 4
mark "Ctrl+F7 via menu"; poke menu 104; sleep 2
mark "second launch"; wine $M c.stl; sleep 2
mark "quit both"; touch $C/fake.quit; sleep 1; touch $C/fake.quit; sleep 3
poke wait; pgrep -f Meshmixtended.exe >/dev/null && echo "STILL RUNNING" || echo "mod exited with Meshmixer"
cat $C/fake.log; echo "--- mod log"; cat "$A/log.txt"; wineserver -k
