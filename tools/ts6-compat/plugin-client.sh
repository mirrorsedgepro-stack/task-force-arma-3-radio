#!/bin/bash
# Inside the container: TeamSpeak 3 for Windows as $ME on $SERVER, plus the stand-in for Arma.
export DISPLAY=:1 XDG_RUNTIME_DIR=/tmp/run
W="box64 /opt/wine/bin/wine"
mkdir -p $XDG_RUNTIME_DIR; chmod 700 $XDG_RUNTIME_DIR
Xvfb :1 -screen 0 1024x768x24 &
pulseaudio --start --exit-idle-time=-1
pactl load-module module-null-sink sink_name=mic >/dev/null; pactl load-module module-null-sink sink_name=ears >/dev/null
pactl set-default-source mic.monitor; pactl set-default-sink ears
if [ -n "${TALKS:-}" ]; then # speech, because voice activation takes a steady tone for noise
    espeak-ng -a 180 -w /tmp/speech.wav "Alpha, this is bravo. Contact north, two hundred metres, moving east along the road. Request support on this frequency. How copy, over."
    while paplay -d mic /tmp/speech.wav; do :; done &
fi
C=/ts3/config; mkdir -p $C   # the unpacked client keeps its settings beside itself
# The client's first start stops at TeamSpeak's terms (version 5); running this test accepts them.
sqlite3 $C/settings.db "CREATE TABLE General (timestamp integer unsigned NOT NULL, key varchar NOT NULL UNIQUE, value varchar);
  INSERT INTO General VALUES (1, 'LastShownLicense', '5'), (1, 'LicenseVersion', '5');"
# TFAR writes its message logs to %APPDATA%\TS3Client
L=$WINEPREFIX/drive_c/users/$USER/AppData/Roaming/TS3Client; mkdir -p /out/$ME-logs $(dirname $L); rm -rf $L; ln -s /out/$ME-logs $L
cd /ts3 && $W ts3client_win64.exe "ts3server://$SERVER?nickname=lobby_$ME" &
exec $W /fakegame.exe "$ME" "$OTHER" 'Z:\out'
