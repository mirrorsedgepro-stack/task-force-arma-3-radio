/* Probe plugin: makes the same client API calls TFAR makes and logs what comes back from the server.
 * Two clients run it; each one checks the other. Output: /out/$PROBE_NAME.log, lines "OK <check>" / "BAD <check>". */
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "public_errors.h"
#include "public_definitions.h"
#include "public_rare_definitions.h"
#include "plugin_definitions.h"
#include "ts3_functions.h"

#define EXPORT __attribute__((visibility("default")))
#define CHANNEL "TaskForceRadio"
#define PASSWORD "123"
#define BURST 20

static struct TS3Functions ts3;
static char pluginID[128];
static uint64 server;
static volatile anyID other;
static volatile int channelCmds, burstCmds, clientCmds;
static volatile unsigned long voiced; /* non-silent sample frames decoded from the other client */
static int started;

static void out(const char* fmt, ...) {
    char path[256];
    snprintf(path, sizeof path, "/out/%s.log", getenv("PROBE_NAME"));
    FILE* f = fopen(path, "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}
static void check(int ok, const char* what) { out("%s %s", ok ? "OK" : "BAD", what); }
static void call(unsigned int err, const char* what) { out("%s call %s (error %u)", err == ERROR_ok ? "OK" : "BAD", what, err); }

static char* var(anyID id, size_t flag) {
    static char buf[4096];
    char* s = NULL;
    buf[0] = 0;
    if (ts3.getClientVariableAsString(server, id, flag, &s) == ERROR_ok) {
        snprintf(buf, sizeof buf, "%s", s);
        ts3.freeMemory(s);
    }
    return buf;
}

static anyID findOther(anyID me, uint64 channel) {
    anyID *list, found = 0;
    if (ts3.getChannelClientList(server, channel, &list) != ERROR_ok) return 0;
    for (int i = 0; list[i]; i++)
        if (list[i] != me) found = list[i];
    ts3.freeMemory(list);
    return found;
}

static unsigned long voiceOver(int seconds) {
    unsigned long before = voiced;
    sleep(seconds);
    return voiced - before;
}

static void* run(void* unused) {
    anyID me = 0;
    uint64 *channels, target = 0, now = 0;
    char *s, nick[64];
    const char* name = getenv("PROBE_NAME");

    sleep(2);
    if (ts3.getServerVariableAsString(server, VIRTUALSERVER_VERSION, &s) == ERROR_ok) { out("server version %s", s); ts3.freeMemory(s); }
    if (ts3.getServerVariableAsString(server, VIRTUALSERVER_UNIQUE_IDENTIFIER, &s) == ERROR_ok) { check(*s != 0, "server unique id"); ts3.freeMemory(s); }
    call(ts3.getClientID(server, &me), "getClientID");
    call(ts3.systemset3DSettings(server, 1.0f, 1.0f), "systemset3DSettings");

    /* setMyNicknameToGameName, setMyMetaData */
    snprintf(nick, sizeof nick, "Game %s", name);
    call(ts3.setClientSelfVariableAsString(server, CLIENT_NICKNAME, nick), "set nickname");
    call(ts3.setClientSelfVariableAsString(server, CLIENT_META_DATA, "<TFAR>probe</TFAR>"), "set metadata");
    call(ts3.flushClientSelfUpdates(server, NULL), "flush nickname and metadata");

    /* moveToSeriousChannel */
    if (ts3.getChannelList(server, &channels) == ERROR_ok) {
        for (int i = 0; channels[i]; i++) {
            if (ts3.getChannelVariableAsString(server, channels[i], CHANNEL_NAME, &s) != ERROR_ok) continue;
            if (!strcmp(s, CHANNEL)) target = channels[i];
            ts3.freeMemory(s);
        }
        ts3.freeMemory(channels);
    }
    check(target != 0, "found channel " CHANNEL);
    call(ts3.requestClientMove(server, me, target, PASSWORD, NULL), "requestClientMove");
    sleep(2);
    ts3.getChannelOfClient(server, me, &now);
    check(now == target, "moved into password protected channel");

    for (int i = 0; i < 90 && !(other = findOther(me, target)); i++) sleep(1);
    check(other != 0, "other client visible in channel");
    if (!other) { out("DONE"); return NULL; }
    sleep(4); /* both sides are in the channel and know each other */

    snprintf(nick, sizeof nick, "Game %s", !strcmp(name, "alpha") ? "bravo" : "alpha");
    check(!strcmp(var(other, CLIENT_NICKNAME), nick), "other client's changed nickname");
    check(strstr(var(other, CLIENT_META_DATA), "<TFAR>probe</TFAR>") != NULL, "other client's metadata");

    /* plugin commands: whole channel, one client, and a burst like many radios keyed at once */
    ts3.sendPluginCommand(server, pluginID, "VOLUME\tprobe\t20\ttrue", PluginCommandTarget_CURRENT_CHANNEL, NULL, NULL);
    anyID ids[2] = {other, 0};
    ts3.sendPluginCommand(server, pluginID, "REQVOL\t1", PluginCommandTarget_CLIENT, ids, NULL);
    sleep(3);
    for (int i = 0; i < BURST; i++)
        ts3.sendPluginCommand(server, pluginID, "TANGENT\tPRESSED\t100.0|7|0\t5000\tdigital\t1\t1\t1\tprobe", PluginCommandTarget_CURRENT_CHANNEL, NULL, NULL);
    sleep(6);
    check(channelCmds == 1, "plugin command to current channel");
    check(clientCmds == 1, "plugin command to one client");
    out("%s plugin command burst %d of %d", burstCmds == BURST ? "OK" : "BAD", burstCmds, BURST);

    /* voice */
    call(ts3.setPreProcessorConfigValue(server, "vad", "false"), "disable voice activation");
    call(ts3.setClientSelfVariableAsInt(server, CLIENT_INPUT_DEACTIVATED, INPUT_ACTIVE), "key microphone");
    ts3.flushClientSelfUpdates(server, NULL);
    TS3_VECTOR zero = {0, 0, 0};
    call(ts3.channelset3DAttributes(server, other, &zero), "channelset3DAttributes");
    sleep(4);
    unsigned long n = voiceOver(8);
    out("voiced frames in 8 s: %lu", n);
    check(n > 48000, "voice from other client reaches the plugin");

    /* setClientMute */
    call(ts3.requestMuteClients(server, ids, NULL), "requestMuteClients");
    sleep(3);
    n = voiceOver(4);
    out("voiced frames in 4 s while muted: %lu", n);
    check(n == 0, "muted client is silent");
    call(ts3.requestUnmuteClients(server, ids, NULL), "requestUnmuteClients");
    sleep(3);
    check(voiceOver(4) > 24000, "unmuted client is heard again");
    sleep(8); /* keep talking until the other side has finished too */
    out("DONE");
    return NULL;
}

EXPORT const char* ts3plugin_name() { return "TFAR TS6 probe"; }
EXPORT const char* ts3plugin_version() { return "1"; }
EXPORT int ts3plugin_apiVersion() { return 26; } /* what TFAR returns for client 3.6 */
EXPORT const char* ts3plugin_author() { return "TFAR"; }
EXPORT const char* ts3plugin_description() { return "Checks what TFAR needs from the server"; }
EXPORT void ts3plugin_setFunctionPointers(const struct TS3Functions f) { ts3 = f; }
EXPORT int ts3plugin_init() { out("plugin loaded"); return 0; }
EXPORT void ts3plugin_shutdown() {}
EXPORT int ts3plugin_requestAutoload() { return 1; }
EXPORT void ts3plugin_registerPluginID(const char* id) { snprintf(pluginID, sizeof pluginID, "%s", id); }

EXPORT void ts3plugin_onConnectStatusChangeEvent(uint64 sch, int status, unsigned int error) {
    out("connect status %d error %u", status, error);
    if (status != STATUS_CONNECTION_ESTABLISHED || started) return;
    started = 1;
    server = sch;
    pthread_t t;
    pthread_create(&t, NULL, run, NULL);
}
EXPORT int ts3plugin_onServerErrorEvent(uint64 sch, const char* msg, unsigned int error, const char* rc, const char* extra) {
    if (error != ERROR_ok && error != ERROR_ok_no_update) out("server error %u %s %s", error, msg, extra ? extra : "");
    return 0;
}
EXPORT void ts3plugin_onPluginCommandEvent(uint64 sch, const char* name, const char* cmd, anyID from, const char* fromName, const char* fromUid) {
    if (from != other) return; /* own commands are echoed on channel sends */
    if (!strncmp(cmd, "VOLUME", 6)) channelCmds++;
    else if (!strncmp(cmd, "REQVOL", 6)) clientCmds++;
    else if (!strncmp(cmd, "TANGENT", 7)) burstCmds++;
}
EXPORT void ts3plugin_onEditPostProcessVoiceDataEvent(uint64 sch, anyID id, short* samples, int count, int channels, const unsigned int* speakers, unsigned int* fill) {
    if (id != other) return;
    for (int i = 0; i < count; i++)
        if (abs(samples[i * channels]) > 200) voiced++;
}
