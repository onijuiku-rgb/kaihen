// SPDX-License-Identifier: GPL-2.0-only
//
// kaiHEN Reloader: start/stop/restart kaiHEN plugins and reload kaiHEN itself without restarting the console.
//
// Uses HEN homebrew commands 100-103 (plugins) and 105-107 (reload), added upstream in Dec 2026 (kaiHEN protocol 14,
// ouncebrew/kaihen 3d6a75f + a79ce7d). An older HEN answers KAIHEN_RESULT_UNKNOWN_COMMAND: the first install of a
// HEN that can reload still needs one console restart.
//
// A reload replaces HEN and RO with sdmc:/kaihen/bin/hen/main and sdmc:/kaihen/bin/ro/main. Afterwards every session
// from the old HEN is gone (this app's service manager included), so the app must end its process (back to the HOME
// Menu), never return to hbloader.

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <switch.h>

// By path: the devkit's installed kaihen.h comes first on the include path and may be older.
#include "../../libkaihen/include/kaihen.h"

#define MAX_PLUGINS 32

static char g_names[MAX_PLUGINS][HEN_PLUGIN_NAME_SIZE];
static int g_count;
static int g_sel;
static char g_msg[512];

static const char* pluginStateName(u32 s) {
    switch (s) {
    case HenPluginState_Stopped: return "stopped";
    case HenPluginState_Running: return "running";
    case HenPluginState_Unknown: return "running (boot, pid unknown)";
    case HenPluginState_Closing: return "closing";
    default: return "?";
    }
}

static const char* pluginStageName(u32 s) {
    static const char* n[] = {"none", "open PM", "package", "stop", "launch", "restore loader",
                              "start", "handoff", "ready", "done"};
    return s < sizeof(n) / sizeof(*n) ? n[s] : "?";
}

static const char* pluginOutcomeName(u32 o) {
    static const char* n[] = {"none", "stopped", "running", "running + published service",
                              "NOT ready after 5 s", "running, HEN service list full"};
    return o < sizeof(n) / sizeof(*n) ? n[o] : "?";
}

static const char* reloadPhaseName(u32 p) {
    static const char* n[] = {"none", "waiting for the game to close", "starting new HEN", "FAILED",
                              "new HEN: starting plugins", "finished"};
    return p < sizeof(n) / sizeof(*n) ? n[p] : "?";
}

static const char* reloadStageName(u32 s) {
    static const char* n[] = {"none", "check RO (too old = restart console)", "start new HEN", "handover",
                              "check idle", "remove LayeredFS", "stop plugins", "switch RO", "finish",
                              "replace RO"};
    return s < sizeof(n) / sizeof(*n) ? n[s] : "?";
}

static void scanPlugins(void) {
    g_count = 0;
    DIR* d = opendir("sdmc:/kaihen/plugins");
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)) && g_count < MAX_PLUGINS) {
        size_t len = strlen(e->d_name);
        if (e->d_name[0] == '.') continue;
        if (e->d_type == DT_DIR) {
            // kaiHEN since bdaf2b5 (Dec 2026) keeps each plugin at plugins/<name>/<name>.nso.
            char path[600];
            struct stat st;
            snprintf(path, sizeof(path), "sdmc:/kaihen/plugins/%s/%s.nso", e->d_name, e->d_name);
            if (stat(path, &st) != 0) continue;
        } else {
            // A .nso directly in plugins/: an older kaiHEN, or a new file that kaiHEN has not moved yet.
            if (len <= 4 || strcasecmp(e->d_name + len - 4, ".nso") != 0) continue;
            len -= 4;
        }
        if (len >= HEN_PLUGIN_NAME_SIZE) continue;
        char name[HEN_PLUGIN_NAME_SIZE] = {0};
        memcpy(name, e->d_name, len);
        bool listed = false;
        for (int i = 0; i < g_count; i++) listed |= strcmp(g_names[i], name) == 0;
        if (listed) continue;
        memcpy(g_names[g_count++], name, sizeof(name));
    }
    closedir(d);
    if (g_sel >= g_count) g_sel = g_count ? g_count - 1 : 0;
}

static HenPluginName nameAt(int i) {
    HenPluginName n;
    memset(&n, 0, sizeof(n));
    memcpy(n.name, g_names[i], HEN_PLUGIN_NAME_SIZE - 1);
    return n;
}

static bool tooOld(Result rc) { return rc == KAIHEN_RESULT_UNKNOWN_COMMAND; }

static void draw(Service* hen) {
    consoleClear();
    printf("kaiHEN Reloader " APP_VERSION "\n\n");
    printf("Plugins in sdmc:/kaihen/plugins (%d):\n", g_count);
    if (!g_count) printf("  (none)\n");
    for (int i = 0; i < g_count; i++) {
        HenPluginName n = nameAt(i);
        HenPluginProcess p = {0};
        Result rc = henGetPluginProcess(hen, &n, &p);
        char state[64];
        if (R_FAILED(rc))
            snprintf(state, sizeof(state), tooOld(rc) ? "kaiHEN too old" : "error 0x%x", rc);
        else if (p.process_id)
            snprintf(state, sizeof(state), "%s, pid %lu", pluginStateName(p.state), p.process_id);
        else
            snprintf(state, sizeof(state), "%s", pluginStateName(p.state));
        printf(" %s %-28s %s\n", i == g_sel ? ">" : " ", n.name, state);
    }
    printf("\nUp/Down select   A restart   X start   Y stop\n");
    printf("hold ZL with A/Y = force (no clean exit)\n");
    printf("L+R  reload kaiHEN from sdmc:/kaihen/bin (hen + ro)\n");
    printf("-    rescan        +  exit\n\n");
    printf("%s\n", g_msg);
    consoleUpdate(NULL);
}

static void runPluginAction(Service* hen, PadState* pad, HenPluginAction action) {
    if (!g_count) return;
    HenPluginName n = nameAt(g_sel);
    Result rc = henRunPluginAction(hen, &n, action);
    if (R_FAILED(rc)) {
        snprintf(g_msg, sizeof(g_msg), tooOld(rc)
                     ? "This kaiHEN has no plugin commands: install the new build and restart once."
                     : "RunPluginAction(%s) failed: 0x%x", n.name, rc);
        return;
    }
    HenPluginActionStatus st = {0};
    for (int i = 0; i < 300; i++) { // 30 s: HEN gives a plugin 5 s to close, more while a game launches
        rc = henGetPluginActionStatus(hen, &st);
        if (R_FAILED(rc) || st.phase == HenPluginActionPhase_Finished) break;
        consoleClear();
        printf("%s: %s, stage %s...\n", n.name, st.phase == HenPluginActionPhase_Waiting
                   ? "waiting for a game launch to finish" : "running", pluginStageName(st.stage));
        consoleUpdate(NULL);
        padUpdate(pad);
        svcSleepThread(100000000ULL);
    }
    if (R_FAILED(rc))
        snprintf(g_msg, sizeof(g_msg), "GetPluginActionStatus failed: 0x%x", rc);
    else if (st.phase != HenPluginActionPhase_Finished)
        snprintf(g_msg, sizeof(g_msg), "%s: still not finished after 30 s (stage %s)", n.name,
                 pluginStageName(st.stage));
    else
        snprintf(g_msg, sizeof(g_msg), "%s: %s (result 0x%x, stage %s, pid %lu)", n.name,
                 pluginOutcomeName(st.outcome), st.result, pluginStageName(st.stage), st.process_id);
}

static void showReload(const HenReloadStatus* st, const char* who) {
    consoleClear();
    printf("Reloading kaiHEN... do not press HOME.\n\n");
    printf("asked: %s\nphase: %s\nstage: %s\nresult: 0x%x\n", who, reloadPhaseName(st->phase),
           reloadStageName(st->stage), st->result);
    consoleUpdate(NULL);
}

// Never returns: after a reload (good or failed past the point of no return) the process must end.
static void endProcess(PadState* pad, const char* text) {
    printf("\n%s\n\nPress + to close (back to the HOME Menu).\n", text);
    consoleUpdate(NULL);
    while (appletMainLoop()) {
        padUpdate(pad);
        if (padGetButtonsDown(pad) & HidNpadButton_Plus) break;
        svcSleepThread(16000000ULL);
    }
    consoleExit(NULL);
    svcExitProcess(); // not exit(): hbloader's sessions with the old HEN are gone
}

static void reloadHen(Service* hen, PadState* pad) {
    consoleClear();
    printf("Reload kaiHEN?\n\nHEN and RO are replaced by sdmc:/kaihen/bin/hen/main and ro/main,\n");
    printf("LayeredFS is reinstalled and the plugins restart. This app closes after.\n");
    printf("Close any running game first.\n\nA = reload   B = cancel\n");
    consoleUpdate(NULL);
    for (;;) {
        padUpdate(pad);
        u64 k = padGetButtonsDown(pad);
        if (k & HidNpadButton_B) return;
        if (k & HidNpadButton_A) break;
        svcSleepThread(16000000ULL);
    }

    Service next = {0};
    Result rc = henReloadFromApplication(hen, &next);
    if (R_FAILED(rc)) {
        snprintf(g_msg, sizeof(g_msg), tooOld(rc)
                     ? "This kaiHEN can't reload. Copy the new hen/ro to sdmc:/kaihen/bin and restart once."
                     : "ReloadHenFromApplication failed: 0x%x (nothing changed)", rc);
        return;
    }

    // Poll the old HEN until it exits (its session then fails), then the new one. Requests on `next` wait until the
    // new HEN has started.
    HenReloadStatus st = {0};
    bool onNew = false;
    for (int i = 0; i < 1200; i++) { // 2 min
        rc = henGetReloadStatus(onNew ? &next : hen, &st);
        if (R_FAILED(rc)) {
            if (onNew) {
                serviceClose(&next);
                char t[160];
                snprintf(t, sizeof(t), "The new HEN didn't answer (0x%x).\nSee sdmc:/kaihen/hen-reload.txt; "
                         "restart the console if homebrew stops working.", rc);
                endProcess(pad, t);
            }
            onNew = true; // old HEN exited
            continue;
        }
        showReload(&st, onNew ? "new HEN" : "old HEN");
        if (st.phase == HenReloadPhase_Failed) {
            if (onNew || st.stage == HenReloadStage_ReplaceRo)
                endProcess(pad, "Reload FAILED after the switch: restart the console.\nDetails: sdmc:/kaihen/hen-reload.txt");
            serviceClose(&next);
            snprintf(g_msg, sizeof(g_msg), "Reload failed at stage '%s' (0x%x); the old kaiHEN keeps running.",
                     reloadStageName(st.stage), st.result);
            return;
        }
        if (onNew && st.phase == HenReloadPhase_Finished) {
            char t[200];
            snprintf(t, sizeof(t), "Reload #%u done: %u plugin(s) started, %u failed.%s", st.reload_count,
                     st.plugins_started, st.plugins_failed,
                     R_FAILED(st.result) ? "\nNote: the old RO still runs (see hen-reload.txt)." : "");
            endProcess(pad, t);
        }
        svcSleepThread(100000000ULL);
    }
    endProcess(pad, "Reload still not finished after 2 minutes.\nSee sdmc:/kaihen/hen-reload.txt.");
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    Service ro = {0}, hen = {0};
    Result rc = kaihenGetRoSession(&ro);
    if (R_SUCCEEDED(rc)) rc = kaihenOpenHomebrewSession(&ro, &hen);
    if (R_FAILED(rc)) {
        printf("No kaiHEN session (0x%x). Start this from hbmenu under kaiHEN.\n\nPress + to exit.\n", rc);
        consoleUpdate(NULL);
        while (appletMainLoop()) {
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
            svcSleepThread(16000000ULL);
        }
        consoleExit(NULL);
        return 0;
    }

    scanPlugins();
    snprintf(g_msg, sizeof(g_msg), "Ready.");
    bool dirty = true;
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 k = padGetButtonsDown(&pad);
        u64 held = padGetButtons(&pad);
        bool force = held & HidNpadButton_ZL;
        if (k & HidNpadButton_Plus) break;
        if (k & HidNpadButton_AnyUp && g_sel > 0) g_sel--, dirty = true;
        if (k & HidNpadButton_AnyDown && g_sel + 1 < g_count) g_sel++, dirty = true;
        if (k & HidNpadButton_Minus) scanPlugins(), snprintf(g_msg, sizeof(g_msg), "Rescanned."), dirty = true;
        if (k & HidNpadButton_A)
            runPluginAction(&hen, &pad, force ? HenPluginAction_ForceRestart : HenPluginAction_Restart), dirty = true;
        if (k & HidNpadButton_X) runPluginAction(&hen, &pad, HenPluginAction_Start), dirty = true;
        if (k & HidNpadButton_Y)
            runPluginAction(&hen, &pad, force ? HenPluginAction_ForceStop : HenPluginAction_Stop), dirty = true;
        if ((k & (HidNpadButton_L | HidNpadButton_R)) && (held & HidNpadButton_L) && (held & HidNpadButton_R))
            reloadHen(&hen, &pad), dirty = true;
        if (dirty) draw(&hen), dirty = false;
        svcSleepThread(16000000ULL);
    }
    serviceClose(&hen);
    consoleExit(NULL);
    return 0;
}
