#!/bin/bash
# Inside the client container: start screen and sound, connect to $SERVER as $PROBE_NAME.
export DISPLAY=:1 XDG_RUNTIME_DIR=/tmp/run LD_LIBRARY_PATH=/ts3 QTWEBENGINE_DISABLE_SANDBOX=1
mkdir -p $XDG_RUNTIME_DIR ~/.ts3client
# The client's first start stops at TeamSpeak's terms (version 5); running this test accepts them.
sqlite3 ~/.ts3client/settings.db "CREATE TABLE General (timestamp integer unsigned NOT NULL, key varchar NOT NULL UNIQUE, value varchar);
  INSERT INTO General VALUES (1, 'LastShownLicense', '5'), (1, 'LicenseVersion', '5');"
Xvfb :1 -screen 0 1024x768x24 & 
pulseaudio --start --exit-idle-time=-1
pactl load-module module-null-sink sink_name=mic >/dev/null   # its monitor is the microphone
pactl load-module module-null-sink sink_name=ears >/dev/null
pactl set-default-source mic.monitor; pactl set-default-sink ears
pactl load-module module-sine sink=mic frequency=440 >/dev/null
cd /ts3 && exec ./ts3client_linux_amd64 "ts3server://$SERVER?nickname=$PROBE_NAME"
