#include "App.h"
#include "InstallManager.h"
#include "D3dxIniManager.h"
#include "HotkeyCapture.h"
#include "CatalogueManager.h"
#include "CaptureIndex.h"
#include "FolderPicker.h"
#include "StringUtil.h"

#include "../ThirdPartyLibs/imgui-lib/imgui/imgui.h"

#include <Windows.h>
#include <vector>
#include <string>
#include <cstring>
#include <cstdio>
#include <cctype>
#include <algorithm>

namespace Project6 {

namespace {

constexpr size_t kPathBufSize = 512;

// Source is resolved automatically from Payload\3DMigoto, not entered by
// hand - see RefreshDetect(). There's deliberately no UI control for it:
// once a real build ships inside Payload, this stops being something
// anyone needs to think about at all, and a visible-but-usually-empty
// field would just be a second way to do the one thing Payload already
// does. If a different build needs testing, swap what's in that folder.
char g_sourceBuf[kPathBufSize] = {};
char g_targetBuf[kPathBufSize] = {};

InstallInfo g_currentInfo;
bool g_infoValid = false;

std::vector<std::wstring> g_log;
bool g_scrollLogToBottom = false;

const ImVec4 kGood(0.35f, 0.80f, 0.35f, 1.0f);
const ImVec4 kWarn(0.90f, 0.55f, 0.20f, 1.0f);

void CopyToBuf(char* buf, size_t bufSize, const std::wstring& w) {
    std::string u = WideToUtf8(w);
    strncpy_s(buf, bufSize, u.c_str(), _TRUNCATE);
}

void PushLog(const std::wstring& line) {
    g_log.push_back(line);
    g_scrollLogToBottom = true;
}

void PushLog(const std::vector<std::wstring>& lines) {
    for (auto& l : lines) g_log.push_back(l);
    if (!lines.empty()) g_scrollLogToBottom = true;
}

// Shows a tooltip on hover of whatever widget was just drawn - used
// throughout the Config tab so nobody has to already know what "Hunting
// mode" or "Marking mode" means before they can use this app.
void HoverTip(const char* text) {
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", text);
    }
}

void RefreshDetect() {
    // Re-resolve Source from Payload\3DMigoto every refresh, not just at
    // startup - since there's no Browse button for it anymore, this is
    // now the only way a build dropped in after launch gets picked up
    // without restarting the app.
    std::wstring bundled = GetBundledPayloadDir();
    if (LooksLike3DMigotoBuildOutput(bundled)) {
        CopyToBuf(g_sourceBuf, sizeof(g_sourceBuf), bundled);
    } else {
        g_sourceBuf[0] = '\0';
    }

    if (g_targetBuf[0] == '\0') {
        g_infoValid = false;
        return;
    }
    g_currentInfo = DetectInstall(Utf8ToWide(g_targetBuf));
    g_infoValid = true;
}

// Everything that was the entire window before this became a tab. Keeping
// this as one function in App.cpp for now rather than splitting it into
// its own file - with a single tab, a whole Tabs/ folder would be
// premature structure for something that might still change shape.
void DrawSetupTab(void* hwnd) {
    ImGui::TextDisabled("3DMigoto install manager. Standalone - nothing here is injected into FFXIV.");
    ImGui::Spacing();

    ImGui::Text("FFXIV game folder");
    ImGui::SetNextItemWidth(-140.0f);
    if (ImGui::InputText("##target", g_targetBuf, sizeof(g_targetBuf))) {
        RefreshDetect();
    }
    ImGui::SameLine();
    if (ImGui::Button("Browse...##tgt", ImVec2(120, 0))) {
        std::wstring picked;
        if (PickFolder(hwnd, L"Select your FFXIV game folder", picked)) {
            CopyToBuf(g_targetBuf, sizeof(g_targetBuf), picked);
            RefreshDetect();
        }
    }
    bool targetValid = g_targetBuf[0] != '\0' && LooksLikeFFXIVFolder(Utf8ToWide(g_targetBuf));
    if (g_targetBuf[0] == '\0') {
        ImGui::TextDisabled("No path set yet.");
    } else if (targetValid) {
        ImGui::TextColored(kGood, "Looks valid (found ffxiv_dx11.exe)");
    } else {
        ImGui::TextColored(kWarn, "No ffxiv_dx11.exe found here - check the path");
    }
    if (ImGui::Button("Refresh status")) RefreshDetect();

    ImGui::Separator();

    bool sourceValid = g_sourceBuf[0] != '\0' &&
                        LooksLike3DMigotoBuildOutput(Utf8ToWide(g_sourceBuf));
    if (!sourceValid) {
        ImGui::TextColored(kWarn, "No 3DMigoto build found in Payload\\3DMigoto next to this exe.");
        ImGui::TextDisabled("Drop a built 3DMigoto output there to enable Install.");
        ImGui::Spacing();
    }

    if (!g_infoValid) {
        ImGui::TextDisabled("Pick a target folder to see install status.");
    } else if (g_currentInfo.manifestParseError) {
        ImGui::TextColored(kWarn,
            "A manifest exists here but couldn't be read cleanly. Not offering "
            "Install/Remove until this is checked by hand - see project6-companion-manifest.txt.");
    } else if (g_currentInfo.installed) {
        ImGui::TextColored(kGood, "Installed");
        ImGui::Text("Installed: %s", WideToUtf8(g_currentInfo.installedAtUtc).c_str());
        ImGui::Text("From: %s", WideToUtf8(g_currentInfo.sourceUsed).c_str());
        ImGui::Text("Tracking %zu item(s)", g_currentInfo.trackedEntries.size());
    } else {
        ImGui::TextDisabled("Not installed.");
    }

    ImGui::Spacing();

    bool infoUsable = g_infoValid && !g_currentInfo.manifestParseError;
    // A hash-verified existing installation can safely be replaced by InstallCore.
    bool canInstall = sourceValid && targetValid && infoUsable;
    bool canRemove = infoUsable && g_currentInfo.installed;

    const char* installLabel = g_currentInfo.installed ? "Reinstall" : "Install";
    if (!canInstall) ImGui::BeginDisabled();
    if (ImGui::Button(installLabel, ImVec2(120, 0))) {
        std::vector<std::wstring> lines;
        OpResult r = InstallCore(Utf8ToWide(g_sourceBuf), Utf8ToWide(g_targetBuf), &lines);
        PushLog(lines);
        PushLog((r.success ? std::wstring(L"[OK] ") : std::wstring(L"[FAILED] ")) + r.message);
        RefreshDetect();
    }
    if (!canInstall) ImGui::EndDisabled();

    ImGui::SameLine();

    if (!canRemove) ImGui::BeginDisabled();
    if (ImGui::Button("Remove", ImVec2(120, 0))) {
        std::vector<std::wstring> lines;
        OpResult r = RemoveCore(Utf8ToWide(g_targetBuf), &lines);
        PushLog(lines);
        PushLog((r.success ? std::wstring(L"[OK] ") : std::wstring(L"[FAILED] ")) + r.message);
        RefreshDetect();
    }
    if (!canRemove) ImGui::EndDisabled();

    ImGui::Separator();

    ImGui::TextDisabled("Log");
    ImGui::BeginChild("LogRegion", ImVec2(0, 160), true);
    for (auto& l : g_log) {
        ImGui::TextUnformatted(WideToUtf8(l).c_str());
    }
    if (g_scrollLogToBottom) {
        ImGui::SetScrollHereY(1.0f);
        g_scrollLogToBottom = false;
    }
    ImGui::EndChild();
}

// --- Config (d3dx.ini) tab --------------------------------------------
//
// A small curated panel, not a generic INI-form-generator - see
// README.md's "The d3dx.ini tab" for why most of the file has no sane
// form-control equivalent. Every control here does two things a raw
// text field can't: explains itself on hover, and for hotkeys, hides
// 3DMigoto's VK_ naming convention behind an actual "press a key" gesture
// instead of asking anyone to type it by hand.

LoadedIni g_ini;
bool g_iniAttempted = false;
std::wstring g_iniLoadedForTarget;
bool g_iniDirty = false;

int g_huntingChoice = 1;      // 0=off, 1=on, 2=on+soft-disabled
int g_markingChoice = 0;      // 0=skip, 1=original, 2=pink, 3=mono
bool g_hideCursor = false;
bool g_checkForeground = false;

// Full current raw values (e.g. "NO_MODIFIERS NO_VK_DECIMAL VK_ADD") -
// kept in full, not just the trailing key, so rebinding via
// DrawHotkeyCaptureButton can preserve any modifier/exclusion tokens
// already on that binding and only change the actual key.
std::wstring g_reloadFixesValue;
std::wstring g_screenshotValue;
std::wstring g_doneHuntingValue;

void SyncCuratedControlsFromIni() {
    std::wstring hunting = GetValue(g_ini, L"hunting");
    g_huntingChoice = (hunting == L"0") ? 0 : (hunting == L"2") ? 2 : 1;

    std::wstring marking = GetValue(g_ini, L"marking_mode");
    if (marking == L"original") g_markingChoice = 1;
    else if (marking == L"pink") g_markingChoice = 2;
    else if (marking == L"mono") g_markingChoice = 3;
    else g_markingChoice = 0;

    g_hideCursor = (GetValue(g_ini, L"hide_cursor") == L"1");
    g_checkForeground = (GetValue(g_ini, L"check_foreground_window") == L"1");

    g_reloadFixesValue = GetValue(g_ini, L"reload_fixes");
    g_screenshotValue = GetValue(g_ini, L"take_screenshot");
    g_doneHuntingValue = GetValue(g_ini, L"done_hunting");
}

void LoadIniIntoUI() {
    g_ini = LoadD3dxIni(Utf8ToWide(g_targetBuf));
    g_iniAttempted = true;
    g_iniLoadedForTarget = Utf8ToWide(g_targetBuf);
    g_iniDirty = false;
    if (g_ini.loaded) SyncCuratedControlsFromIni();
}

// Extracts the trailing key token from a hotkey value (e.g. "VK_ADD" from
// "NO_MODIFIERS NO_VK_DECIMAL VK_ADD") for display purposes.
std::wstring LastToken(const std::wstring& value) {
    size_t end = value.find_last_not_of(L" \t");
    if (end == std::wstring::npos) return std::wstring();
    size_t start = value.find_last_of(L" \t", end);
    return (start == std::wstring::npos) ? value.substr(0, end + 1) : value.substr(start + 1, end - start);
}

// One hotkey row: label, tooltip, the ini key name, and the cached full
// value to read/update. Draws the label, the capture button (showing the
// current key in plain terms, not "VK_xxx"), and the tooltip; on capture,
// preserves any modifier/exclusion tokens and rewrites the file.
void DrawHotkeyRow(const char* label, const char* tooltip, const wchar_t* iniKey, std::wstring& value) {
    ImGui::Text("%s", label);
    ImGui::SameLine(180);
    std::wstring newToken;
    std::string display = DisplayNameForVkToken(LastToken(value));
    // "##label" is a hidden ID suffix, not shown to the user - without it,
    // two hotkeys that happen to show the same key (e.g. both bound to
    // F10) would collide as the same ImGui widget, since Button() uses
    // its visible text as its ID by default.
    std::string buttonLabel = display + "##" + label;
    if (DrawHotkeyCaptureButton(label, buttonLabel.c_str(), &newToken)) {
        value = ReplaceHotkeyToken(value, newToken);
        SetValue(g_ini, iniKey, value);
        g_iniDirty = true;
    }
    HoverTip(tooltip);
}

void DrawConfigTab() {
    if (g_targetBuf[0] == '\0') {
        ImGui::TextDisabled("Set your FFXIV game folder on the Setup tab first.");
        return;
    }

    // Reload if the target changed since g_ini was last loaded (e.g. you
    // switched folders on the Setup tab) - not on every frame, and not
    // just because RefreshDetect() happened to run for an unrelated
    // reason with the *same* target, which would otherwise blow away
    // unsaved edits here just from clicking "Refresh status" over there.
    std::wstring currentTarget = Utf8ToWide(g_targetBuf);
    if (!g_iniAttempted || currentTarget != g_iniLoadedForTarget) {
        if (g_iniDirty) {
            PushLog(L"Switched FFXIV folder with unsaved d3dx.ini changes pending - "
                     L"those edits were not saved, and are now discarded.");
        }
        LoadIniIntoUI();
    }

    if (!g_ini.loaded) {
        ImGui::TextColored(kWarn, "%s", WideToUtf8(g_ini.loadError).c_str());
        ImGui::TextDisabled("Install 3DMigoto on the Setup tab first, or check the path there.");
        if (ImGui::Button("Try again")) LoadIniIntoUI();
        return;
    }

    ImGui::TextDisabled(
        "A handful of the settings that are actually simple toggles, wired directly "
        "into your real d3dx.ini. Hover any control for what it does.");
    ImGui::Spacing();

    const char* huntingOptions[] = { "Off (release mode)", "On", "On, soft-disabled (toggle with hotkey)" };
    if (ImGui::Combo("Hunting mode", &g_huntingChoice, huntingOptions, 3)) {
        SetValue(g_ini, L"hunting", g_huntingChoice == 0 ? L"0" : g_huntingChoice == 2 ? L"2" : L"1");
        g_iniDirty = true;
    }
    HoverTip(
        "Turns on 3DMigoto's shader-hunting mode - lets you interactively find and "
        "mark specific shaders while playing, which is how ShaderFixes get built in "
        "the first place. Off (\"Release\") skips that overhead and just applies "
        "whatever's already in ShaderFixes. \"Soft-disabled\" starts off but lets you "
        "flip it on with a hotkey without restarting.");

    const char* markingOptions[] = { "Skip", "Original", "Pink", "Mono" };
    if (ImGui::Combo("Marking mode", &g_markingChoice, markingOptions, 4)) {
        const wchar_t* vals[] = { L"skip", L"original", L"pink", L"mono" };
        SetValue(g_ini, L"marking_mode", vals[g_markingChoice]);
        g_iniDirty = true;
    }
    HoverTip(
        "When you mark a shader while hunting, this is what happens to it on screen "
        "so you can tell it's selected: Skip hides it, Original reverts it to "
        "unmodified, Pink flashes it bright pink, Mono turns off 3D stereo just for "
        "that shader.");

    if (ImGui::Checkbox("Hide hardware cursor", &g_hideCursor)) {
        SetValue(g_ini, L"hide_cursor", g_hideCursor ? L"1" : L"0");
        g_iniDirty = true;
    }
    HoverTip(
        "Hides the normal mouse cursor. Mostly relevant for 3D-stereo setups - most "
        "FFXIV setups can leave this off. Restart FFXIV after changing it.");

    if (ImGui::Checkbox("Only respond to hotkeys while FFXIV is focused", &g_checkForeground)) {
        SetValue(g_ini, L"check_foreground_window", g_checkForeground ? L"1" : L"0");
        g_iniDirty = true;
    }
    HoverTip(
        "Keeps the hotkeys below from firing by accident while you're alt-tabbed "
        "away from FFXIV doing something else.");

    ImGui::Spacing();
    ImGui::TextDisabled("Hotkeys - click, then press the key you want. No typing required.");

    DrawHotkeyRow("Reload fixes", "Re-reads everything in ShaderFixes without restarting "
        "FFXIV - the normal way to pick up a mod change you just saved.",
        L"reload_fixes", g_reloadFixesValue);
    DrawHotkeyRow("Screenshot", "Saves a screenshot via 3DMigoto directly, separately from "
        "FFXIV's own screenshot tool.",
        L"take_screenshot", g_screenshotValue);
    DrawHotkeyRow("Done hunting", "Turns hunting mode back off once you're finished finding "
        "or marking shaders for the session, without coming back here to change it.",
        L"done_hunting", g_doneHuntingValue);

    ImGui::Spacing();
    if (!g_iniDirty) ImGui::BeginDisabled();
    if (ImGui::Button("Save", ImVec2(120, 0))) {
        if (SaveD3dxIni(g_ini)) {
            g_iniDirty = false;
        }
    }
    if (!g_iniDirty) ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Reload from disk")) LoadIniIntoUI();
    if (g_iniDirty) {
        ImGui::SameLine();
        ImGui::TextColored(kWarn, "Unsaved changes");
    }

    ImGui::Separator();
    ImGui::TextDisabled("Everything else in d3dx.ini (read-only for now - edit directly in any text editor)");
    ImGui::BeginChild("RawIniRegion", ImVec2(0, 200), true);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.63f, 1.0f));
    for (auto& l : g_ini.lines) {
        ImGui::TextUnformatted(WideToUtf8(l.raw).c_str());
    }
    ImGui::PopStyleColor();
    ImGui::EndChild();
}

// --- Shader Catalogue tab ---------------------------------------------
//
// Read-only. Companion doesn't record anything here - the runtime's own
// recorder writes <target>\Project6\shader-catalogue.tsv as FFXIV plays;
// this is the first piece of the desktop app actually displaying real
// data pulled out of a live session, rather than only managing install
// state. Reloading re-reads the file, since it grows the more you play.

LoadedCatalogue g_catalogue;
bool g_catalogueAttempted = false;
std::wstring g_catalogueLoadedForTarget;
char g_catalogueFilter[128] = {};
int g_catalogueStageFilter = 0; // 0=all, 1..6 index into kStageFilterKeys
std::vector<int> g_catalogueView; // indices into g_catalogue.entries, filtered + sorted

const char* kStageFilterKeys[] = { "", "vs", "ps", "cs", "gs", "hs", "ds" };

std::string FormatByteSize(uint64_t bytes) {
    char buf[32];
    if (bytes < 1024ull) {
        snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ull * 1024) {
        snprintf(buf, sizeof(buf), "%.1f KB", bytes / 1024.0);
    } else {
        snprintf(buf, sizeof(buf), "%.1f MB", bytes / (1024.0 * 1024.0));
    }
    return buf;
}

std::string ToLowerCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
    return out;
}

void RebuildCatalogueView() {
    g_catalogueView.clear();
    g_catalogueView.reserve(g_catalogue.entries.size());
    std::string filterLower = ToLowerCopy(g_catalogueFilter);
    const char* stageWanted = kStageFilterKeys[g_catalogueStageFilter];

    for (size_t i = 0; i < g_catalogue.entries.size(); ++i) {
        const CatalogueEntry& e = g_catalogue.entries[i];
        if (g_catalogueStageFilter != 0 && e.stage != stageWanted) continue;
        if (!filterLower.empty() &&
            ToLowerCopy(e.hash).find(filterLower) == std::string::npos &&
            ToLowerCopy(e.pfHash).find(filterLower) == std::string::npos &&
            ToLowerCopy(e.pfcHash).find(filterLower) == std::string::npos) continue;
        g_catalogueView.push_back(static_cast<int>(i));
    }
}

void LoadCatalogueIntoUI() {
    g_catalogue = LoadShaderCatalogue(Utf8ToWide(g_targetBuf));
    g_catalogueAttempted = true;
    g_catalogueLoadedForTarget = Utf8ToWide(g_targetBuf);
    RebuildCatalogueView();
}

void DrawCatalogueTab() {
    if (g_targetBuf[0] == '\0') {
        ImGui::TextDisabled("Set your FFXIV game folder on the Setup tab first.");
        return;
    }

    // Reload on target change, same reasoning as the d3dx.ini tab - a
    // stale catalogue from a previously-viewed folder is worse than a
    // blank one.
    std::wstring currentTarget = Utf8ToWide(g_targetBuf);
    if (!g_catalogueAttempted || currentTarget != g_catalogueLoadedForTarget) {
        LoadCatalogueIntoUI();
    }

    if (!g_catalogue.loaded) {
        ImGui::TextDisabled("%s", WideToUtf8(g_catalogue.loadError).c_str());
        ImGui::TextDisabled(
            "This file comes from the runtime's shader-catalogue recorder, not from "
            "Companion itself - play a session with the runtime installed, then check again.");
        if (ImGui::Button("Check again")) LoadCatalogueIntoUI();
        return;
    }

    ImGui::Text("%zu unique shaders", g_catalogue.entries.size());
    if (g_catalogue.rawRowCount != g_catalogue.entries.size()) {
        ImGui::SameLine();
        ImGui::TextDisabled("(%zu creation events logged - some were re-logged across separate game launches)",
            g_catalogue.rawRowCount);
    }
    size_t withShape = 0;
    for (auto& e : g_catalogue.entries) if (e.hasShape) ++withShape;
    if (withShape != g_catalogue.entries.size()) {
        ImGui::TextDisabled(
            "%zu have structural shape data (resource/signature reflection); the rest were "
            "recorded before that existed, or couldn't be reflected.", withShape);
    }

    size_t stageCounts[6] = {};
    for (auto& e : g_catalogue.entries) {
        for (int s = 0; s < 6; ++s) {
            if (e.stage == kStageFilterKeys[s + 1]) { ++stageCounts[s]; break; }
        }
    }
    ImGui::TextDisabled("vs %zu   ps %zu   cs %zu   gs %zu   hs %zu   ds %zu",
        stageCounts[0], stageCounts[1], stageCounts[2], stageCounts[3], stageCounts[4], stageCounts[5]);
    if (g_catalogue.flowHashedCount > 0) {
        ImGui::TextDisabled("%zu have a flow hash (schema 5+): %zu distinct values; %zu of them share a flow hash with another shader.",
            g_catalogue.flowHashedCount, g_catalogue.flowDistinctCount, g_catalogue.flowSharedCount);
    }

    if (ImGui::Button("Reload")) LoadCatalogueIntoUI();
    HoverTip("Re-reads the file from disk - useful after playing more of the game.");

    ImGui::Separator();

    bool filterChanged = false;
    ImGui::SetNextItemWidth(260);
    if (ImGui::InputTextWithHint("##hashfilter", "Filter by hash / flow hash...", g_catalogueFilter, sizeof(g_catalogueFilter))) {
        filterChanged = true;
    }
    ImGui::SameLine();
    const char* stageFilterLabels[] = { "All stages", "vs", "ps", "cs", "gs", "hs", "ds" };
    ImGui::SetNextItemWidth(120);
    if (ImGui::Combo("##stagefilter", &g_catalogueStageFilter, stageFilterLabels, 7)) {
        filterChanged = true;
    }
    if (filterChanged) RebuildCatalogueView();
    ImGui::SameLine();
    ImGui::TextDisabled("%zu shown", g_catalogueView.size());

    ImGuiTableFlags tableFlags = ImGuiTableFlags_Resizable | ImGuiTableFlags_Sortable |
        ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV;
    if (ImGui::BeginTable("CatalogueTable", 10, tableFlags, ImVec2(0, 380))) {
        ImGui::TableSetupColumn("Stage", ImGuiTableColumnFlags_WidthFixed, 50.0f);
        ImGui::TableSetupColumn("Hash", ImGuiTableColumnFlags_WidthFixed, 150.0f);
        ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 90.0f);
        ImGui::TableSetupColumn("Resources (c/t/s/u)", ImGuiTableColumnFlags_WidthFixed, 130.0f);
        ImGui::TableSetupColumn("I/O", ImGuiTableColumnFlags_WidthFixed, 60.0f);
        ImGui::TableSetupColumn("Shape hash", ImGuiTableColumnFlags_WidthFixed, 150.0f);
        ImGui::TableSetupColumn("Instr/Tex/Flow", ImGuiTableColumnFlags_WidthFixed, 120.0f);
        ImGui::TableSetupColumn("Flow hash", ImGuiTableColumnFlags_WidthFixed, 150.0f);
        ImGui::TableSetupColumn("Const hash", ImGuiTableColumnFlags_WidthFixed, 150.0f);
        ImGui::TableSetupColumn("Look-alikes", ImGuiTableColumnFlags_WidthFixed, 90.0f);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* sortSpecs = ImGui::TableGetSortSpecs()) {
            if (sortSpecs->SpecsDirty && sortSpecs->SpecsCount > 0) {
                int col = sortSpecs->Specs[0].ColumnIndex;
                bool asc = sortSpecs->Specs[0].SortDirection == ImGuiSortDirection_Ascending;
                std::sort(g_catalogueView.begin(), g_catalogueView.end(), [&](int a, int b) {
                    const CatalogueEntry& ea = g_catalogue.entries[a];
                    const CatalogueEntry& eb = g_catalogue.entries[b];
                    switch (col) {
                        case 0: return asc ? (ea.stage < eb.stage) : (eb.stage < ea.stage);
                        case 1: return asc ? (ea.hash < eb.hash) : (eb.hash < ea.hash);
                        case 2: return asc ? (ea.bytecodeBytes < eb.bytecodeBytes) : (eb.bytecodeBytes < ea.bytecodeBytes);
                        case 3: return asc ? (ea.cbufferCount < eb.cbufferCount) : (eb.cbufferCount < ea.cbufferCount);
                        case 4: return asc ? (ea.inputCount < eb.inputCount) : (eb.inputCount < ea.inputCount);
                        // Sorting by shape hash text clusters identical
                        // shapes together - the actual point of having it.
                        case 5: return asc ? (ea.shapeHash < eb.shapeHash) : (eb.shapeHash < ea.shapeHash);
                        case 6: return asc ? (ea.instructionCount < eb.instructionCount) : (eb.instructionCount < ea.instructionCount);
                        case 7: return asc ? (ea.pfHash < eb.pfHash) : (eb.pfHash < ea.pfHash);
                        case 8: return asc ? (ea.pfcHash < eb.pfcHash) : (eb.pfcHash < ea.pfcHash);
                        case 9: return asc ? (ea.flowGroupSize < eb.flowGroupSize) : (eb.flowGroupSize < ea.flowGroupSize);
                        default: return false;
                    }
                });
                sortSpecs->SpecsDirty = false;
            }
        }

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(g_catalogueView.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const CatalogueEntry& e = g_catalogue.entries[g_catalogueView[row]];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(e.stage.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(e.hash.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(FormatByteSize(e.bytecodeBytes).c_str());
                ImGui::TableSetColumnIndex(3);
                if (e.hasShape) {
                    ImGui::Text("%u/%u/%u/%u", e.cbufferCount, e.textureCount, e.samplerCount, e.uavCount);
                } else {
                    ImGui::TextDisabled("--");
                }
                ImGui::TableSetColumnIndex(4);
                if (e.hasShape) {
                    ImGui::Text("%u/%u", e.inputCount, e.outputCount);
                } else {
                    ImGui::TextDisabled("--");
                }
                ImGui::TableSetColumnIndex(5);
                if (e.hasShape) {
                    ImGui::TextUnformatted(e.shapeHash.c_str());
                } else {
                    ImGui::TextDisabled("--");
                }
                ImGui::TableSetColumnIndex(6);
                if (e.schema >= 4) {
                    ImGui::Text("%u/%u/%u", e.instructionCount, e.textureInstructionCount, e.flowControlCount);
                } else {
                    ImGui::TextDisabled("--");
                }
                ImGui::TableSetColumnIndex(7);
                if (e.pfStatus == "ok") {
                    ImGui::TextUnformatted(e.pfHash.c_str());
                } else if (!e.pfStatus.empty()) {
                    ImGui::TextDisabled("%s", e.pfStatus.c_str());   // the walker's failure name, e.g. bad_operand
                } else {
                    ImGui::TextDisabled("--");
                }
                ImGui::TableSetColumnIndex(8);
                if (e.pfStatus == "ok" && !e.pfcHash.empty()) {
                    ImGui::TextUnformatted(e.pfcHash.c_str());
                } else {
                    ImGui::TextDisabled("--");
                }
                ImGui::TableSetColumnIndex(9);
                if (e.flowGroupSize > 0) {
                    ImGui::Text("%u / %u", e.flowGroupSize, e.exactGroupSize);
                } else {
                    ImGui::TextDisabled("--");
                }
            }
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled(
        "Resources = constant buffers / textures & read-only buffers / samplers / UAVs. "
        "I/O = input / output signature count. Instr/Tex/Flow = total instructions / "
        "texture-sample instructions / branch instructions (schema 4+ only). Shape hash "
        "is a fingerprint of a shader's structure, not its bytecode - since schema 4 it "
        "also includes those instruction counts, because structure alone turned out not "
        "to be enough to tell apart very large families of shaders that share one "
        "resource layout but do different things. Shape hashes are only comparable "
        "between rows recorded under the same schema number. Flow hash (schema 5+) fingerprints the "
        "shader's instruction flow, ignoring register allocation and constant values; Const hash "
        "(schema 6) is the same walk with exact constants. Look-alikes = shaders of the same stage "
        "with the same flow hash / with the same shape, flow and const hash (counts include the "
        "row itself; 1 / 1 means unique). Sort a column to cluster.");
}

// The Capture tab is deliberately an index/browser, not another capture
// implementation.  3DMigoto remains responsible for FrameAnalysis and HLSL
// export; this only makes the resulting evidence navigable.
LoadedCapture g_capture;
bool g_captureAttempted = false;
std::wstring g_captureLoadedFolder;
char g_captureFolderBuf[kPathBufSize] = {};
char g_hashSearchBuf[32] = {};
std::vector<std::wstring> g_captureResults;

void LoadCaptureIntoUI(const std::wstring& folder) {
    g_capture = LoadFrameAnalysisCapture(folder);
    g_captureAttempted = true;
    g_captureLoadedFolder = folder;
    CopyToBuf(g_captureFolderBuf, sizeof(g_captureFolderBuf), folder);
}

void RunCaptureHashSearch() {
    g_captureResults.clear();
    const std::string hash = ToLowerCopy(g_hashSearchBuf);
    if (hash.empty()) return;

    bool catalogueMatch = false;
    for (const auto& entry : g_catalogue.entries) {
        if (entry.hash != hash) continue;
        catalogueMatch = true;
        g_captureResults.push_back(L"In shader catalogue: stage=" + Utf8ToWide(entry.stage) +
            (entry.hasShape ? L", shape=" + Utf8ToWide(entry.shapeHash) : L" (no shape data)") +
            (entry.pfStatus == "ok" ? L", flow=" + Utf8ToWide(entry.pfHash) + L" (" + std::to_wstring(entry.flowGroupSize) +
                L" shaders share it)" : L""));
        break;
    }
    if (!catalogueMatch) {
        g_captureResults.push_back(g_catalogue.loaded ? L"Not found in loaded shader catalogue."
            : L"Visit Shader Catalogue first to cross-reference this hash.");
    }

    const auto draws = g_capture.drawCallsByShaderHash.find(hash);
    if (draws == g_capture.drawCallsByShaderHash.end()) {
        g_captureResults.push_back(L"Not used in this FrameAnalysis capture.");
        return;
    }
    g_captureResults.push_back(L"Used in " + std::to_wstring(draws->second.size()) + L" draw call(s).");

    size_t shown = 0;
    for (const size_t drawIndex : draws->second) {
        const auto& draw = g_capture.drawCalls[drawIndex];
        for (const auto& resource : draw.resources) {
            std::wstring label = resource.ownerStage.empty() ? Utf8ToWide(resource.slot)
                : Utf8ToWide(resource.ownerStage) + L"-" + Utf8ToWide(resource.slot);
            if (!resource.flag.empty()) label += L" " + Utf8ToWide(resource.flag);
            const std::wstring resourceHash = resource.resourceHash.empty() ? L" (no content hash)"
                : L" (resource " + Utf8ToWide(resource.resourceHash) + L")";
            g_captureResults.push_back(L"  draw " + Utf8ToWide(draw.drawNumber) + L": " + label +
                resourceHash + L" -> " + resource.fileName);
            if (++shown == 40) {
                g_captureResults.push_back(L"  ...stopped after 40 resources.");
                break;
            }
        }
        if (shown == 40) break;
    }

    // The selected capture can be stored anywhere (for example an archived
    // dump on another drive). ShaderCache belongs to the game target chosen
    // on Setup, not to the selected capture's parent folder.
    const std::wstring gameFolder = Utf8ToWide(g_targetBuf);
    for (const char* stage : { "vs", "ps", "cs", "gs", "hs", "ds" }) {
        std::wstring exportPath;
        if (HasShaderCacheExport(gameFolder, hash, stage, &exportPath))
            g_captureResults.push_back(L"HLSL export: " + exportPath);
    }
    auto peers = GetPeerShaders(g_captureLoadedFolder, hash);
    if (!peers.empty()) {
        std::wstring line = L"Peer shaders: ";
        for (const auto& peer : peers) line += Utf8ToWide(peer) + L" ";
        g_captureResults.push_back(line);
    }
}

void DrawCaptureTab(void* hwnd) {
    ImGui::TextDisabled("Correlates existing FrameAnalysis, ShaderCache and catalogue data; it does not capture or modify the game.");
    if (g_targetBuf[0] == '\0') {
        ImGui::TextDisabled("Set the FFXIV game folder on Setup first.");
        return;
    }
    ImGui::SetNextItemWidth(-250.0f);
    const bool submittedFolder = ImGui::InputText("FrameAnalysis folder##capture", g_captureFolderBuf,
        sizeof(g_captureFolderBuf), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (ImGui::Button("Browse...##capture", ImVec2(120, 0))) {
        std::wstring picked;
        if (PickFolder(hwnd, L"Select a FrameAnalysis-* folder", picked)) LoadCaptureIntoUI(picked);
    }
    ImGui::SameLine();
    if ((ImGui::Button("Load entered folder") || submittedFolder) && g_captureFolderBuf[0] != '\0') {
        LoadCaptureIntoUI(Utf8ToWide(g_captureFolderBuf));
    }
    if (!g_captureAttempted) {
        const auto recent = FindMostRecentFrameAnalysisFolder(Utf8ToWide(g_targetBuf));
        if (!recent.empty()) LoadCaptureIntoUI(recent); else g_captureAttempted = true;
    }
    if (ImGui::Button("Find most recent")) {
        const auto recent = FindMostRecentFrameAnalysisFolder(Utf8ToWide(g_targetBuf));
        if (!recent.empty()) LoadCaptureIntoUI(recent);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload") && !g_captureLoadedFolder.empty()) LoadCaptureIntoUI(g_captureLoadedFolder);
    ImGui::Separator();
    if (!g_capture.loaded) {
        ImGui::TextDisabled("%s", g_capture.loadError.empty() ? "No FrameAnalysis capture found." : WideToUtf8(g_capture.loadError).c_str());
        return;
    }
    ImGui::Text("%zu draw calls, %zu distinct shader hashes, %zu deduped resources.",
        g_capture.drawCalls.size(), g_capture.drawCallsByShaderHash.size(), g_capture.dedupedResourceCount);
    ImGui::TextDisabled("Loaded: %s", WideToUtf8(g_captureLoadedFolder).c_str());
    ImGui::TextDisabled("Enter a 16-character shader hash and press Search to list its draw calls and bound resources.");
    ImGui::SetNextItemWidth(260.0f);
    const bool pressedEnter = ImGui::InputText("Shader hash##capture", g_hashSearchBuf, sizeof(g_hashSearchBuf), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (ImGui::Button("Search") || pressedEnter) RunCaptureHashSearch();
    ImGui::BeginChild("Capture results", ImVec2(0, 300), true);
    for (const auto& line : g_captureResults) ImGui::TextWrapped("%s", WideToUtf8(line).c_str());
    ImGui::EndChild();
}

} // namespace

void InitUI() {
    // Makes sure Payload\3DMigoto exists next to the exe (creating it
    // with an explanatory README on first run). Source itself gets
    // resolved from it via RefreshDetect(), called once below so the
    // very first frame already reflects reality instead of a blank state
    // that only updates once something else triggers a refresh.
    EnsureBundledPayloadDirExists();
    RefreshDetect();

    // Remembering the last-used target path between runs is a reasonable
    // later addition; starting blank on purpose for V1 so there's no
    // ambiguity about which folder is actually in view.
}

void DrawUI(void* hwnd) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGuiWindowFlags rootFlags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                  ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar |
                                  ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("Project6CompanionRoot", nullptr, rootFlags);

    ImGui::TextUnformatted("Project 6 Companion");
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::BeginTabBar("MainTabs")) {
        if (ImGui::BeginTabItem("Setup")) {
            DrawSetupTab(hwnd);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("d3dx.ini")) {
            DrawConfigTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Shader Catalogue")) {
            DrawCatalogueTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Capture")) {
            DrawCaptureTab(hwnd);
            ImGui::EndTabItem();
        }
        // Mod management and RenderDoc still land here later as their own
        // BeginTabItem blocks - adding a tab, not restructuring this shell.
        ImGui::EndTabBar();
    }

    ImGui::End();
}

} // namespace Project6
