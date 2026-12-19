/* Stands in for Arma 3: feeds the real TFAR plugin through its shared memory, like task_force_radio_pipe does.
 * fakegame.exe ME OTHER DIR : each frame reads DIR\ME.cmd ("distance frequency pressed"), writes DIR\ME.status. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#pragma pack(push, 1)
typedef struct { uint32_t length; char data[2044]; } Msg;
typedef struct {
    uint32_t size; volatile uint16_t nextAsync; uint16_t pad;
    int64_t gameTick, pluginTick; /* 100 ns since 1970, MSVC's system_clock */
    uint8_t configNeedsRefresh, rest[103];
    Msg request, answer, async[300];
} Mem;
#pragma pack(pop)
_Static_assert(sizeof(Mem) == 128 + 302 * 2048, "must match SHAREDMEM_BUFSIZE");

static Mem* mem;
static HANDLE evReq, evResp, mtx;

static int64_t now(void) {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return ((int64_t)f.dwHighDateTime << 32 | f.dwLowDateTime) - 116444736000000000LL;
}
static void put(Msg* m, const char* s) { m->length = (uint32_t)strlen(s); memcpy(m->data, s, m->length); }

static void tell(const char* s) { /* a trailing ~ marks a command without an answer */
    char b[2048];
    snprintf(b, sizeof b, "%s~", s);
    WaitForSingleObject(mtx, INFINITE);
    mem->gameTick = now();
    if (mem->nextAsync < 299) put(&mem->async[mem->nextAsync++], b);
    ReleaseMutex(mtx);
    SetEvent(evReq);
}
static const char* ask(const char* s) {
    static char out[2048];
    out[0] = 0;
    WaitForSingleObject(mtx, INFINITE);
    mem->gameTick = now();
    put(&mem->request, s);
    ReleaseMutex(mtx);
    SetEvent(evReq);
    if (WaitForSingleObject(evResp, 1000) == WAIT_OBJECT_0 && mem->answer.length < sizeof mem->answer.data) {
        memcpy(out, mem->answer.data, mem->answer.length);
        out[mem->answer.length] = 0;
    }
    mem->answer.length = 0;
    ResetEvent(evResp);
    return out;
}

int main(int argc, char** argv) {
    const char *me = argv[1], *other = argv[2];
    char cmdPath[260], statusPath[260], b[2048];
    snprintf(cmdPath, sizeof cmdPath, "%s\\%s.cmd", argv[3], me);
    snprintf(statusPath, sizeof statusPath, "%s\\%s.status", argv[3], me);

    HANDLE map = NULL;
    while (!(map = OpenFileMappingA(FILE_MAP_WRITE, FALSE, "Local\\TFARSHAMEM"))) Sleep(200);
    evReq = OpenEventA(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, "Local\\TFARSHAMEM_EVTREQ");
    evResp = OpenEventA(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, "Local\\TFARSHAMEM_EVTRESP");
    mtx = OpenMutexA(SYNCHRONIZE, FALSE, "Local\\TFARSHAMEM_MTX");
    mem = MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, sizeof(Mem));
    if (!evReq || !evResp || !mtx || !mem) return 1;

    int distance = 10, freq = 100, pressed = 0, wasPressed = 0, wasFreq = 100;
    for (unsigned frame = 0;; frame++) {
        FILE* f = fopen(cmdPath, "r");
        if (f) { int d, q, p; if (fscanf(f, "%d %d %d", &d, &q, &p) == 3) distance = d, freq = q, pressed = p; fclose(f); }

        if (frame % 40 == 0) { /* the addon's settings */
            tell("SETCFG\tserious_channelName\tTaskForceRadio\tSTRING");
            tell("SETCFG\tserious_channelPassword\t123\tSTRING");
            tell("SETCFG\tmoveWhileTabbedOut\ttrue\tBOOL");
        }
        if (frame % 10 == 0) {
            snprintf(b, sizeof b, "FREQ\t[\"%d_x|7|0|TFAR_anprc152_1\"]\t[\"No_LR_Radio\"]\ttrue\t20\t%s\t0\t7\t1\t1\t20", freq, me);
            tell(b);
        }
        snprintf(b, sizeof b, "POS\t%s\t[0,0,0]\t[0,1,0]\ttrue\ttrue\ttrue\ttrue\tno\t0\t1\t0\tfalse\tfalse", me);
        tell(b);
        snprintf(b, sizeof b, "POS\t%s\t[%d,0,0]\t[0,1,0]\ttrue\ttrue\ttrue\ttrue\tno\t0\t1\t0\tfalse\tfalse", other, distance);
        tell(b);
        tell("DFRAME");
        if (pressed != wasPressed) {
            if (pressed) wasFreq = freq;
            snprintf(b, sizeof b, pressed ? "TANGENT\tPRESSED\t%d_x\t5000\tdigital\tTFAR_anprc152_1" : "TANGENT\tRELEASED\t%d_x\t5000\tdigital", wasFreq);
            tell(b);
            wasPressed = pressed;
        }
        if (frame % 5 == 0) {
            char ping[16], version[32], server[128], channel[128], bits[32];
            snprintf(ping, sizeof ping, "%s", ask("TS_INFO\tPING"));
            snprintf(version, sizeof version, "%s", ask("TS_INFO\tVERSION"));
            snprintf(server, sizeof server, "%s", ask("TS_INFO\tSERVER"));
            snprintf(channel, sizeof channel, "%s", ask("TS_INFO\tCHANNEL"));
            snprintf(b, sizeof b, "IS_SPEAKING_BULK\t%s\t%s", me, other);
            snprintf(bits, sizeof bits, "%s", ask(b));
            for (char* c = bits; *c; c++) if (*c == '\t') *c = ' ';
            if ((f = fopen(statusPath, "w"))) {
                fprintf(f, "%s|%s|%s|%s|%s\n", ping, version, server, channel, bits);
                fclose(f);
            }
        }
        Sleep(50);
    }
}
