#!/bin/bash
# Failure paths: port closed, export that writes nothing, crash of Meshmixer.
export WINEDEBUG=-all; T=$1; C=$WINEPREFIX/drive_c; U=$(ls -d $C/users/*/AppData/Roaming | grep -v Public | head -1); A="$U/Meshmixtended"
openbox >/dev/null 2>&1 &
run() { echo "##### $1"; rm -f $C/fake.* "$A/log.txt" "$A/remembered.txt"; shift; env "$@" wine ./Meshmixtended.exe & sleep 4; }
finish() { touch $C/fake.quit; sleep 3; cat "$A/log.txt"; }
run "port closed" FAKE_DEAF=1; wine $T/poke.exe menu 104; sleep 7; finish
run "export writes nothing: must not open anything" FAKE_NOEXPORT=1; wine $T/poke.exe menu 101; sleep 2; grep -E "export|open" $C/fake.log; wineserver -k; sleep 1
run "crash" X=1; touch $C/fake.crash; sleep 3; cat "$A/log.txt"; wineserver -k
