# A real TeamSpeak 3 client (linux/amd64) with the probe plugin, on a virtual screen and sound card.
FROM --platform=linux/amd64 debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
      ca-certificates curl gcc libc6-dev sqlite3 xvfb xdotool imagemagick pulseaudio pulseaudio-utils \
      libglib2.0-0 libnss3 libxcursor1 libxcomposite1 libxdamage1 libxrandr2 libxi6 libxtst6 libasound2 libpci3 \
      libxslt1.1 libegl1 libgl1 libxkbcommon0 libxkbcommon-x11-0 libfontconfig1 libdbus-1-3 libevent-2.1-7 libxss1 \
      libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-xinerama0 \
      fonts-dejavu-core && rm -rf /var/lib/apt/lists/*
ARG TS3=3.6.2
RUN curl -fsSL -o /tmp/c.run https://files.teamspeak-services.com/releases/client/$TS3/TeamSpeak3-Client-linux_amd64-$TS3.run \
 && mkdir /ts3 && tail -n +$(($(sed -n 's/^skip="\(.*\)"$/\1/p;/^skip=/q' /tmp/c.run)+1)) /tmp/c.run | tar xz -C /ts3 && rm /tmp/c.run \
 # the first-start tour is a web page whose engine crashes under x86 emulation
 && rm -r /ts3/html/teamspeak5_intro
COPY ts/include /sdk
COPY tools/ts6-compat/probe.c /probe.c
RUN mkdir -p /ts3/plugins && gcc -O2 -Wall -shared -fPIC -I/sdk -o /ts3/plugins/probe_linux_amd64.so /probe.c
COPY tools/ts6-compat/client.sh /client.sh
RUN useradd -m ts
USER ts
CMD ["bash", "/client.sh"]
