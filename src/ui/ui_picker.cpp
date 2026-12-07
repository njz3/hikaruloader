/*
 * Hikaruloader (formerly Valkyrie)
 * Copyright (C) 2026, Benjamin Maurin (njz3)
 *
 * Hikaruloader is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Hikaruloader is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Hikaruloader.  If not, see <http://www.gnu.org/licenses/>.
 */

// The game picker: the games of data/games.json, with what the games folder holds
// of each, until one is launched. Three views ([Picker] VIEW): tiles; a tree, the
// platforms as folders (NAOMI and NAOMI 2 apart), their merge sets in them, the
// games in those; a list in columns. One order for the three ([Picker] SORT,
// SORT_DESCENDING), saved when the picker ends.

#include "ui/ui.h"
#include "ui/ui_artwork.h"
#include "ui/ui_common.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include <imgui.h>
// ImGui::TableSetColumnSortDirection: the list's header shows the order chosen
// elsewhere (S, the toolbar)
#include <imgui_internal.h>
#include <jansson.h>

#include "hl/config.h"
#include "hl/background-keys.h"
#include "hl/input.h"
#include "hl/renderer.h"
#include "hl/romset.h"
#include "hl/window.h"

namespace
{
// The platforms, as the picker groups the games, in SORT_PLATFORM's order
enum Platform
{
    PLATFORM_HIKARU,
    PLATFORM_GAELCO,
    PLATFORM_NAOMI,
    PLATFORM_NAOMI2,
    PLATFORM_ATOMISWAVE,
    NUM_PLATFORMS
};
const char *const platformNames[NUM_PLATFORMS] = {"Hikaru", "Gaelco", "NAOMI", "NAOMI 2", "Atomiswave"};
// On a small badge
const char *const platformShortNames[NUM_PLATFORMS] = {"Hikaru", "Gaelco", "NAOMI", "NAOMI 2", "AW"};
// A platform's picture: artwork/<its BIOS set>.png or .jpg, as a game's (ui_artwork.h)
const char *const platformSets[NUM_PLATFORMS] = {"hikaru", "gaelco", "naomi", "naomi2", "awbios"};
// Without one, a badge of its colour with its name
const ImU32 platformColors[NUM_PLATFORMS] = {IM_COL32(52, 98, 168, 255), IM_COL32(158, 74, 52, 255),
                                             IM_COL32(196, 118, 34, 255), IM_COL32(170, 62, 112, 255),
                                             IM_COL32(58, 138, 92, 255)};

const char *const viewNames[hl::NUM_PICKER_VIEWS] = {N_("Tiles"), N_("Tree"), N_("List")};
const char *const sortNames[hl::NUM_PICKER_SORTS] = {N_("Platform"), N_("Merge set"), N_("ROM"), N_("Title"),
                                                     N_("Year"), N_("Size"), N_("Date")};

// The list's columns: the picture, then one for each order
enum Column
{
    COLUMN_PICTURE,
    COLUMN_TITLE,
    COLUMN_ROM,
    COLUMN_MERGE_SET,
    COLUMN_PLATFORM,
    COLUMN_YEAR,
    COLUMN_DATE,
    COLUMN_SIZE,
    NUM_COLUMNS
};
const int columnSorts[NUM_COLUMNS] = {-1, hl::SORT_TITLE, hl::SORT_ROM, hl::SORT_MERGE_SET, hl::SORT_PLATFORM,
                                      hl::SORT_YEAR, hl::SORT_DATE, hl::SORT_SIZE};

// The tree's rows
enum RowKind
{
    ROW_PLATFORM,
    ROW_SET,
    ROW_GAME
};

int compareText(const char *a, const char *b)
{
    for (;; ++a, ++b)
    {
        const int x = tolower((unsigned char)*a), y = tolower((unsigned char)*b);
        if (x != y || !x)
            return x - y;
    }
}

// A file's time as a time_t
int64_t fileTime(std::filesystem::file_time_type time)
{
    using namespace std::chrono;
    const auto at = system_clock::now() + (time - std::filesystem::file_time_type::clock::now());
    return duration_cast<seconds>(at.time_since_epoch()).count();
}

// A set's files in the games folders: <set>.zip, <set>.7z and the folder <set>/
// (its discs, the older layout), each from the first folder that has it; their
// size added to size, their last change kept in date when later
void setFiles(const std::vector<std::string> &folders, const char *set, uint64_t *size, int64_t *date)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    auto note = [&](const fs::path &path) {
        const uintmax_t bytes = fs::file_size(path, ec);
        if (ec)
            return;
        *size += bytes;
        const fs::file_time_type time = fs::last_write_time(path, ec);
        if (!ec)
            *date = std::max(*date, fileTime(time));
    };
    for (const char *extension : {".zip", ".7z"})
        for (const std::string &folder : folders)
        {
            const fs::path path = fs::path(folder) / (std::string(set) + extension);
            if (fs::is_regular_file(path, ec))
            {
                note(path);
                break;
            }
        }
    for (const std::string &folder : folders)
    {
        const fs::path dir = fs::path(folder) / set;
        if (!fs::is_directory(dir, ec))
            continue;
        for (const fs::directory_entry &file : fs::directory_iterator(dir, ec))
            if (file.is_regular_file(ec))
                note(file.path());
        break;
    }
}

void formatSize(uint64_t size, char *text, size_t length)
{
    const double bytes = (double)size;
    if (!size)
        snprintf(text, length, "-");
    else if (bytes >= 1024.0 * 1024.0 * 1024.0)
        snprintf(text, length, ui::tr("%.1f GB"), bytes / (1024.0 * 1024.0 * 1024.0));
    else if (bytes >= 1024.0 * 1024.0)
        snprintf(text, length, ui::tr("%.1f MB"), bytes / (1024.0 * 1024.0));
    else
        snprintf(text, length, ui::tr("%.0f KB"), std::max(1.0, bytes / 1024.0));
}

void formatDate(int64_t date, char *text, size_t length)
{
    std::tm tm{};
    const std::time_t time = (std::time_t)date;
#ifdef _WIN32
    const bool known = date > 0 && localtime_s(&tm, &time) == 0;
#else
    const bool known = date > 0 && localtime_r(&time, &tm) != nullptr;
#endif
    if (!known || !strftime(text, length, "%Y-%m-%d", &tm))
        snprintf(text, length, "-");
}

struct Entry
{
    unsigned index; // in the game list
    unsigned found = 0, total = 0;
    int platform = PLATFORM_HIKARU;
    // Its merge set: its parent's set name, its own for a parent
    const char *mergeSet = "";
    // Its files in the games folders (its parent's for a clone in the parent's
    // archive, a merged set): their size, their last change (0 unknown)
    uint64_t size = 0;
    int64_t date = 0;
    bool ready() const { return total > 0 && found == total; }
};

// The tree: a platform's merge sets, in the order of their first game in the
// picker's order; a merge set's games in that order
struct TreeSet
{
    const char *name;
    std::vector<int> games; // entries
};
struct TreePlatform
{
    int platform;
    int games = 0;
    std::vector<TreeSet> sets;
};
// Its rows shown, its folders opened or not
struct Row
{
    int kind;
    int platform;
    const char *set; // ROW_SET, ROW_GAME
    // ROW_GAME: the game; ROW_SET: its first; ROW_PLATFORM: its first set's
    int entry;
    int depth;
    int games; // ROW_PLATFORM, ROW_SET
    int sets;  // ROW_PLATFORM
};

struct Picker
{
    hl::GameList *list = nullptr;
    // The games shown: those whose files are all in the games folders
    std::vector<Entry> entries;
    // The machines' games the picker knows, shown or not
    int known = 0;
    std::string gamesDir;
    // Its folders, one or several (';')
    std::vector<std::string> gamesFolders;
    std::string message;
    int selected = 0;
    bool scrollToSelected = true;
    bool settingsOpen = false;
    int launch = -1;
    // A game's own settings (O, a controller's Y, its button): the entry shown
    // in them, -1 none. hl::Config holds that game's while they are open
    int gameSettings = -1;
    bool openGameSettings = false; // asked this frame, opened between two frames
    bool popupWasOpen = false;     // a list of that window open at the last frame: B closes it, not the window

    // The entries in the order shown, and each one's place in it
    std::vector<int> order, rank;
    // The view or the order changed: saved when the picker ends
    bool viewChanged = false;
    // The list's header to show the order chosen elsewhere: frames left to
    // (a column hidden is shown at the next frame only); the column shown for
    // the order, hidden again when it changes (-1 none)
    int listSync = 3;
    int shownForSort = -1;
    // A list of the picker's own open (the order's, the list's columns): Escape closes it
    bool popupOpen = false;
    // The tree: its platforms closed (bits), its merge sets opened; its rows
    // shown, the one selected, of which kind (its game the entry selected)
    std::vector<TreePlatform> tree;
    unsigned closedPlatforms = 0;
    std::set<std::string> openSets;
    std::vector<Row> rows;
    int treeRow = 0;
    int treeKind = ROW_GAME;

    bool anyWindowOpen() const { return settingsOpen || gameSettings >= 0; }

    void beginGameSettings(int index)
    {
        gameSettings = index;
        hl::Config::begin_game(game(entries[index]).name);
    }

    // Closed without saving: the common settings back, what was not saved forgotten
    void endGameSettings()
    {
        if (gameSettings < 0)
            return;
        gameSettings = -1;
        hl::Config::end_game();
    }

    // What its Game tab shows, from games.json: its monitors (the "screens"
    // listed, else its boards), an analog stick among its controls, its
    // screens' views measured ("screen_view"); each field the game's, else
    // its parent's, as hl::GameControls and hl::Game take them. A game of
    // two cabinets ("deluxe", the set's own): their boards, the monitors and
    // views those of the one its settings choose (NAOMI_BOARDS)
    ui::GameTabFacts gameTabFacts(int index) const
    {
        ui::GameTabFacts facts;
        gameTabFacts(index, &facts.screens, &facts.stick, &facts.views);
        const hl::GameEntry &g = game(entries[index]);
        json_t *own = g.root ? json_object_get(g.root, "boards") : nullptr;
        json_t *deluxe = g.root ? json_object_get(g.root, "deluxe") : nullptr;
        if (!json_is_integer(json_object_get(deluxe, "boards")))
            return facts;
        json_t *screens = json_object_get(deluxe, "screens");
        facts.ownBoards = json_is_integer(own) ? (int)json_integer_value(own) : 1;
        facts.deluxeBoards = (int)json_integer_value(json_object_get(deluxe, "boards"));
        facts.deluxeScreens = json_array_size(screens) > 0 ? (int)json_array_size(screens) : facts.deluxeBoards;
        if (hl::Config::get()->naomi_boards == (unsigned)facts.deluxeBoards)
        {
            facts.screens = facts.deluxeScreens;
            facts.views = facts.screens > 1 && json_is_number(json_object_get(json_object_get(deluxe, "screen_view"), "focal"));
        }
        return facts;
    }

    void gameTabFacts(int index, int *screens, bool *stick, bool *views) const
    {
        const hl::GameEntry &g = game(entries[index]);
        const hl::GameEntry *parent = g.parent[0] ? list->find(g.parent) : nullptr;
        auto field = [&](const char *name) {
            json_t *value = g.root ? json_object_get(g.root, name) : nullptr;
            if (!value && parent && parent->root)
                value = json_object_get(parent->root, name);
            return value;
        };
        *screens = 1;
        *stick = false;
        json_t *listed = field("screens"), *boards = field("boards");
        if (json_is_array(listed) && json_array_size(listed) > 0)
            *screens = (int)json_array_size(listed);
        else if (json_is_integer(boards))
            *screens = (int)json_integer_value(boards);
        auto isStick = [](const char *name) { return !strcmp(name, "P1_StickY") || !strcmp(name, "P2_StickY"); };
        size_t i;
        json_t *value;
        json_array_foreach(field("uses"), i, value)
            if (json_is_string(value) && isStick(json_string_value(value)))
                *stick = true;
        const char *key;
        json_object_foreach(field("controls"), key, value)
            if (isStick(key))
                *stick = true;
        *views = *screens > 1 && json_is_number(json_object_get(field("screen_view"), "focal"));
    }

    int platformOf(unsigned index) const
    {
        switch (list->picker_machine(index))
        {
        case hl::PICKER_HIKARU:
            return PLATFORM_HIKARU;
        case hl::PICKER_GAELCO:
            return PLATFORM_GAELCO;
        case hl::PICKER_ATOMISWAVE:
            return PLATFORM_ATOMISWAVE;
        default:
            return json_is_true(json_object_get(list->entries[index].root, "naomi2")) ? PLATFORM_NAOMI2 : PLATFORM_NAOMI;
        }
    }

    void scan()
    {
        char dir[2048];
        hl::Config::get ()->games_dir_in_use (dir, sizeof(dir));
        gamesDir = dir;
        gamesFolders = hl::RomSet::split_folders(dir);
        entries.clear();
        known = 0;
        const unsigned machines = hl::Config::get ()->picker_machines;
        for (unsigned i = 0; i < list->entries.size (); i++)
        {
            // The machines of [Picker] MACHINES; the others' games start
            // from the command line (-r, -z)
            if (!(list->picker_machine (i) & machines))
                continue;
            Entry entry;
            entry.index = i;
            list->check (i, dir, &entry.found, &entry.total);
            known++;
            if (!entry.ready())
                continue;
            const hl::GameEntry &g = list->entries[i];
            entry.platform = platformOf(i);
            entry.mergeSet = g.parent[0] ? g.parent : g.name;
            setFiles(gamesFolders, g.name, &entry.size, &entry.date);
            if (!entry.size && g.parent[0])
                setFiles(gamesFolders, g.parent, &entry.size, &entry.date);
            entries.push_back(entry);
        }
        // The pictures of the games found, when the setting downloads them
        std::vector<std::string> sets;
        for (const Entry &entry : entries)
            if (entry.found)
                sets.push_back(game(entry).name);
        ui::artworkStart(sets);
        sortEntries();
    }

    int compareBy(int key, const Entry &a, const Entry &b) const
    {
        const hl::GameEntry &ga = game(a), &gb = game(b);
        switch (key)
        {
        case hl::SORT_PLATFORM:
            return a.platform - b.platform;
        case hl::SORT_MERGE_SET:
            return compareText(a.mergeSet, b.mergeSet);
        case hl::SORT_ROM:
            return compareText(ga.name, gb.name);
        case hl::SORT_TITLE:
            return compareText(ga.description, gb.description);
        case hl::SORT_YEAR:
            return compareText(ga.year, gb.year);
        case hl::SORT_SIZE:
            return a.size < b.size ? -1 : a.size > b.size ? 1 : 0;
        case hl::SORT_DATE:
            return a.date < b.date ? -1 : a.date > b.date ? 1 : 0;
        }
        return 0;
    }

    // Ties: in a merge set its parent first, then by title, then by set name
    int tieBreak(const Entry &a, const Entry &b) const
    {
        const hl::GameEntry &ga = game(a), &gb = game(b);
        if (!strcmp(a.mergeSet, b.mergeSet) && !ga.parent[0] != !gb.parent[0])
            return ga.parent[0] ? 1 : -1;
        const int c = compareText(ga.description, gb.description);
        return c ? c : compareText(ga.name, gb.name);
    }

    // The order of [Picker] SORT, and the tree that follows it
    void sortEntries()
    {
        const hl::Config *cfg = hl::Config::get();
        const int key = cfg->picker_sort;
        const bool descending = cfg->picker_descending;
        order.resize(entries.size());
        for (size_t i = 0; i < entries.size(); i++)
            order[i] = (int)i;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            int c = compareBy(key, entries[a], entries[b]);
            if (descending)
                c = -c;
            if (!c)
                c = tieBreak(entries[a], entries[b]);
            return c < 0;
        });
        rank.assign(entries.size(), 0);
        for (size_t k = 0; k < order.size(); k++)
            rank[order[k]] = (int)k;

        // The platforms in their order, reversed when it is the order's
        tree.clear();
        for (int n = 0; n < NUM_PLATFORMS; n++)
        {
            TreePlatform folder;
            folder.platform = key == hl::SORT_PLATFORM && descending ? NUM_PLATFORMS - 1 - n : n;
            for (int i : order)
            {
                if (entries[i].platform != folder.platform)
                    continue;
                auto it = std::find_if(folder.sets.begin(), folder.sets.end(),
                                       [&](const TreeSet &set) { return !strcmp(set.name, entries[i].mergeSet); });
                if (it == folder.sets.end())
                    it = folder.sets.insert(folder.sets.end(), TreeSet{entries[i].mergeSet, {}});
                it->games.push_back(i);
                folder.games++;
            }
            if (folder.games)
                tree.push_back(std::move(folder));
        }
    }

    void select(int index)
    {
        if (index != selected)
        {
            selected = index;
            scrollToSelected = true;
        }
    }

    void setView(int view)
    {
        hl::Config *cfg = hl::Config::get();
        if (cfg->picker_view == view)
            return;
        cfg->picker_view = view;
        viewChanged = true;
        scrollToSelected = true;
        listSync = 3;
        if (view == hl::PICKER_TREE)
            reveal();
    }

    void setSort(int key, bool descending)
    {
        hl::Config *cfg = hl::Config::get();
        cfg->picker_sort = key;
        cfg->picker_descending = descending;
        viewChanged = true;
        listSync = 3;
        scrollToSelected = true;
        sortEntries();
    }

    // The tree opened down to the game selected, its row the one selected
    void reveal()
    {
        if (entries.empty())
            return;
        const Entry &entry = entries[std::clamp(selected, 0, (int)entries.size() - 1)];
        closedPlatforms &= ~(1u << entry.platform);
        openSets.insert(entry.mergeSet);
        treeKind = ROW_GAME;
    }

    bool isOpen(const Row &row) const
    {
        if (row.kind == ROW_PLATFORM)
            return !(closedPlatforms & (1u << row.platform));
        return row.kind == ROW_SET && openSets.count(row.set);
    }

    void setOpen(const Row &row, bool open)
    {
        if (row.kind == ROW_PLATFORM)
            closedPlatforms = open ? closedPlatforms & ~(1u << row.platform) : closedPlatforms | (1u << row.platform);
        else if (row.kind == ROW_SET && open)
            openSets.insert(row.set);
        else if (row.kind == ROW_SET)
            openSets.erase(row.set);
    }

    // The tree's rows shown, the one selected: the game's, else (in a folder
    // closed) its merge set's or its platform's
    void buildRows()
    {
        rows.clear();
        for (const TreePlatform &folder : tree)
        {
            rows.push_back(Row{ROW_PLATFORM, folder.platform, nullptr, folder.sets[0].games[0], 0, folder.games,
                               (int)folder.sets.size()});
            if (closedPlatforms & (1u << folder.platform))
                continue;
            for (const TreeSet &set : folder.sets)
            {
                rows.push_back(Row{ROW_SET, folder.platform, set.name, set.games[0], 1, (int)set.games.size(), 0});
                if (!openSets.count(set.name))
                    continue;
                for (int i : set.games)
                    rows.push_back(Row{ROW_GAME, folder.platform, set.name, i, 2, 0, 0});
            }
        }
        const Entry &entry = entries[selected];
        treeRow = 0;
        for (int k = 0; k < (int)rows.size(); k++)
        {
            const Row &row = rows[k];
            if (row.platform != entry.platform)
                continue;
            if (row.kind == ROW_PLATFORM)
                treeRow = k;
            else if (row.kind == ROW_SET && !strcmp(row.set, entry.mergeSet))
                treeRow = k;
            else if (row.kind == ROW_GAME && row.entry == selected)
                treeRow = k;
            if (rows[treeRow].kind >= treeKind && treeRow == k)
                break;
        }
        treeKind = rows[treeRow].kind;
        selected = rows[treeRow].entry;
    }

    void setRow(int k)
    {
        treeRow = k;
        treeKind = rows[k].kind;
        selected = rows[k].entry;
        scrollToSelected = true;
    }

    // The game the pane shows: the one selected, none for a platform's row
    int paneEntry() const
    {
        return hl::Config::get()->picker_view == hl::PICKER_TREE && treeKind == ROW_PLATFORM ? -1 : selected;
    }

    // The picture fitted in the box, its proportions kept, centred
    static void drawFitted(ImDrawList *draw, const ui::ArtworkImage &image, ImVec2 p0, ImVec2 p1)
    {
        const float w = p1.x - p0.x, h = p1.y - p0.y;
        if (w <= 0.0f || h <= 0.0f || image.width <= 0 || image.height <= 0)
            return;
        const float s = std::min(w / image.width, h / image.height);
        const ImVec2 size(image.width * s, image.height * s);
        const ImVec2 q0(p0.x + (w - size.x) * 0.5f, p0.y + (h - size.y) * 0.5f);
        draw->AddImage(ImTextureRef(image.texture), q0, ImVec2(q0.x + size.x, q0.y + size.y));
    }

    // A platform's picture, else its badge: its colour, its name fitted in it
    static void drawBadge(ImDrawList *draw, ImVec2 p0, ImVec2 p1, int platform)
    {
        ui::ArtworkImage image;
        if (ui::artworkCount(platformSets[platform], "") > 0)
        {
            draw->AddRectFilled(p0, p1, IM_COL32(28, 30, 36, 255));
            if (ui::artworkGet(platformSets[platform], "", 0, &image))
                drawFitted(draw, image, p0, p1);
            return;
        }
        const float w = p1.x - p0.x, h = p1.y - p0.y;
        draw->AddRectFilled(p0, p1, platformColors[platform], std::min(w, h) * 0.12f);
        const char *name = platformNames[platform];
        ImVec2 size = ImGui::CalcTextSize(name);
        float fit = std::min(3.0f, std::min(w * 0.86f / size.x, h * 0.5f / size.y));
        if (fit < 0.75f)
        {
            name = platformShortNames[platform];
            size = ImGui::CalcTextSize(name);
            fit = std::min(3.0f, std::min(w * 0.86f / size.x, h * 0.5f / size.y));
        }
        const ImVec2 text(size.x * fit, size.y * fit);
        draw->AddText(ImGui::GetFont(), ImGui::GetFontSize() * fit, ImVec2(p0.x + (w - text.x) * 0.5f, p0.y + (h - text.y) * 0.5f),
                      IM_COL32(245, 245, 245, 255), name);
    }

    // A small tile: the set's picture (its parent's), else its platform's
    static void drawMini(ImDrawList *draw, ImVec2 p0, ImVec2 p1, const char *set, const char *parent, int platform)
    {
        if (!ImGui::IsRectVisible(p0, p1))
            return;
        ui::ArtworkImage image;
        if (ui::artworkCount(set, parent) > 0)
        {
            draw->AddRectFilled(p0, p1, IM_COL32(28, 30, 36, 255));
            if (ui::artworkGet(set, parent, 0, &image))
                drawFitted(draw, image, p0, p1);
            draw->AddRect(p0, p1, IM_COL32(60, 64, 74, 255));
        }
        else
            drawBadge(draw, p0, p1, platform);
    }

    // A folder's arrow: right closed, down open
    static void drawArrow(ImDrawList *draw, ImVec2 c, float s, bool open, ImU32 color)
    {
        if (open)
            draw->AddTriangleFilled(ImVec2(c.x - s, c.y - s * 0.5f), ImVec2(c.x + s, c.y - s * 0.5f), ImVec2(c.x, c.y + s * 0.6f), color);
        else
            draw->AddTriangleFilled(ImVec2(c.x - s * 0.5f, c.y - s), ImVec2(c.x + s * 0.6f, c.y), ImVec2(c.x - s * 0.5f, c.y + s), color);
    }

    // A row selected: stronger than the one under the mouse, which stays that colour
    static const ImU32 selectedColor = IM_COL32(52, 102, 170, 255), hoveredColor = IM_COL32(40, 46, 60, 255);

    static bool selectableRow(bool isSelected, ImGuiSelectableFlags flags, float height)
    {
        ImGui::PushStyleColor(ImGuiCol_Header, selectedColor);
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, selectedColor);
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, isSelected ? selectedColor : hoveredColor);
        const bool pressed = ImGui::Selectable("##row", isSelected, flags | ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.0f, height));
        ImGui::PopStyleColor(3);
        return pressed;
    }

    // The row of the selected one in sight, scrolled no further than that
    static void keepVisible(float top, float bottom)
    {
        const ImDrawList *draw = ImGui::GetWindowDrawList();
        const float y0 = draw->GetClipRectMin().y, y1 = draw->GetClipRectMax().y;
        if (top < y0)
            ImGui::SetScrollY(ImGui::GetScrollY() - (y0 - top));
        else if (bottom > y1)
            ImGui::SetScrollY(ImGui::GetScrollY() + (bottom - y1));
    }

    const hl::GameEntry &game(const Entry &entry) const { return list->entries[entry.index]; }

    void statusText(const Entry &entry, char *text, size_t size) const
    {
        if (entry.ready())
            snprintf(text, size, "%s", ui::tr("Ready"));
        else if (entry.found == 0)
            snprintf(text, size, "%s", ui::tr("Not found"));
        else
            snprintf(text, size, ui::tr("Incomplete: %u of %u files found"), entry.found, entry.total);
    }

    static void gamesText(int games, char *text, size_t size)
    {
        if (games == 1)
            snprintf(text, size, "%s", ui::tr("1 game"));
        else
            snprintf(text, size, ui::tr("%d games"), games);
    }

    // The view's buttons, the order's list and its direction
    void drawToolbar()
    {
        hl::Config *cfg = hl::Config::get();
        const float scale = ImGui::GetStyle().FontScaleMain;
        ImGui::BeginDisabled(anyWindowOpen());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(ui::tr("View"));
        for (int view = 0; view < hl::NUM_PICKER_VIEWS; view++)
        {
            ImGui::SameLine(0.0f, view ? 2.0f * scale : -1.0f);
            const bool on = cfg->picker_view == view;
            if (on)
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if (ImGui::Button(ui::tr(viewNames[view])))
                setView(view);
            if (on)
                ImGui::PopStyleColor();
        }
        ImGui::SameLine(0.0f, 24.0f * scale);
        ImGui::TextUnformatted(ui::tr("Sort by"));
        ImGui::SameLine();
        float width = 0.0f;
        for (const char *name : sortNames)
            width = std::max(width, ImGui::CalcTextSize(ui::tr(name)).x);
        ImGui::SetNextItemWidth(width + ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 2.0f);
        if (ImGui::BeginCombo("##sort", ui::tr(sortNames[cfg->picker_sort])))
        {
            // Its list taken by the keys, as the settings' are
            ImGui::PushItemFlag(ImGuiItemFlags_NoNav, false);
            for (int key = 0; key < hl::NUM_PICKER_SORTS; key++)
            {
                if (ImGui::Selectable(ui::tr(sortNames[key]), key == cfg->picker_sort))
                    setSort(key, cfg->picker_descending);
                if (key == cfg->picker_sort)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::PopItemFlag();
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, 2.0f * scale);
        if (ImGui::Button(cfg->picker_descending ? ui::tr("Descending") : ui::tr("Ascending")))
            setSort(cfg->picker_sort, !cfg->picker_descending);
        ImGui::SetItemTooltip("%s", ui::tr("Shift+S"));
        ImGui::EndDisabled();
    }

    // The picker drives the selection itself, so the pane and the launch follow
    // the highlighted game; not while a settings window is open (Enter there is
    // the window's), nor a list of its own
    void handleKeys(int columns, int page)
    {
        hl::Config *cfg = hl::Config::get();
        auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, true); };
        auto once = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
        // V, a controller's left shoulder: the next view. S, its right one: the next order; Shift+S reversed
        if (once(ImGuiKey_V) || once(ImGuiKey_GamepadL1))
            setView((cfg->picker_view + 1) % hl::NUM_PICKER_VIEWS);
        if (once(ImGuiKey_S) || once(ImGuiKey_GamepadR1))
        {
            if (ImGui::GetIO().KeyShift)
                setSort(cfg->picker_sort, !cfg->picker_descending);
            else
                setSort((cfg->picker_sort + 1) % hl::NUM_PICKER_SORTS, cfg->picker_descending);
        }
        const bool right = pressed(ImGuiKey_RightArrow) || pressed(ImGuiKey_GamepadDpadRight);
        const bool left = pressed(ImGuiKey_LeftArrow) || pressed(ImGuiKey_GamepadDpadLeft);
        const bool down = pressed(ImGuiKey_DownArrow) || pressed(ImGuiKey_GamepadDpadDown);
        const bool up = pressed(ImGuiKey_UpArrow) || pressed(ImGuiKey_GamepadDpadUp);
        const bool enter = pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter) || pressed(ImGuiKey_GamepadFaceDown);
        int move = 0;
        if (pressed(ImGuiKey_PageDown))
            move += page;
        if (pressed(ImGuiKey_PageUp))
            move -= page;
        if (once(ImGuiKey_Home))
            move = -(int)entries.size() - (int)rows.size();
        if (once(ImGuiKey_End))
            move = (int)entries.size() + (int)rows.size();

        if (cfg->picker_view == hl::PICKER_TREE && !rows.empty())
        {
            // Right opens a folder, or goes into it; Left closes it, or goes
            // to the folder of the row; Enter launches a game, opens or
            // closes a folder
            int k = treeRow;
            const Row row = rows[k];
            const bool folder = row.kind != ROW_GAME;
            k += move + (down ? 1 : 0) - (up ? 1 : 0);
            if (right && folder)
            {
                if (!isOpen(row))
                    setOpen(row, true);
                else
                    k++;
            }
            if (left)
            {
                if (folder && isOpen(row))
                    setOpen(row, false);
                else
                    for (int j = k - 1; j >= 0; j--)
                        if (rows[j].depth < row.depth)
                        {
                            k = j;
                            break;
                        }
            }
            if (enter)
            {
                if (folder)
                    setOpen(row, !isOpen(row));
                else
                    launch = selected;
            }
            k = std::clamp(k, 0, (int)rows.size() - 1);
            if (k != treeRow)
                setRow(k);
        }
        else if (!order.empty())
        {
            int at = rank[selected] + move;
            if (cfg->picker_view == hl::PICKER_TILES)
            {
                at += (right ? 1 : 0) - (left ? 1 : 0) + (down ? columns : 0) - (up ? columns : 0);
            }
            else
                at += (down ? 1 : 0) - (up ? 1 : 0);
            select(order[std::clamp(at, 0, (int)order.size() - 1)]);
            if (enter)
                launch = selected;
        }
        if ((once(ImGuiKey_O) || once(ImGuiKey_GamepadFaceUp)) && paneEntry() >= 0)
            openGameSettings = true;
    }

    void drawTiles(float gridW, ImVec2 tile, int columns)
    {
        const float scale = ImGui::GetStyle().FontScaleMain;
        const int count = (int)order.size();
        ImGui::BeginChild("##grid", ImVec2(gridW, 0.0f), false);
        for (int k = 0; k < count; ++k)
        {
            const int i = order[k];
            const Entry &entry = entries[i];
            const hl::GameEntry &g = game(entry);
            if (k % columns != 0)
                ImGui::SameLine();

            ImGui::PushID(i);
            const bool isSelected = i == selected;
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            if (ImGui::Button("##tile", tile))
            {
                if (selected == i)
                    launch = i;
                else
                    selected = i;
            }
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                launch = i;
            if (isSelected && scrollToSelected)
            {
                ImGui::SetScrollHereY(0.5f);
                scrollToSelected = false;
            }

            ImDrawList *draw = ImGui::GetWindowDrawList();
            const ImVec2 p1(p0.x + tile.x, p0.y + tile.y);
            const ImU32 text = entry.ready() ? IM_COL32(200, 205, 215, 255) : IM_COL32(120, 124, 134, 255);
            draw->AddRectFilled(p0, p1, IM_COL32(28, 30, 36, 255));
            draw->PushClipRect(p0, p1, true);
            draw->AddText(nullptr, 0.0f, ImVec2(p0.x + 8.0f * scale, p0.y + 8.0f * scale), text, g.description, nullptr, tile.x - 16.0f * scale);
            // Its picture, between the title and the footer
            ui::ArtworkImage picture;
            if (ui::artworkGet(g.name, g.parent, 0, &picture))
            {
                const float titleH = ImGui::CalcTextSize(g.description, nullptr, false, tile.x - 16.0f * scale).y;
                drawFitted(draw, picture, ImVec2(p0.x + 6.0f * scale, p0.y + 12.0f * scale + titleH),
                           ImVec2(p1.x - 6.0f * scale, p1.y - ImGui::GetTextLineHeight() - 12.0f * scale));
            }
            char footer[64];
            snprintf(footer, sizeof(footer), "%s  [%s]", g.year, g.name);
            draw->AddText(ImVec2(p0.x + 8.0f * scale, p1.y - ImGui::GetTextLineHeight() - 8.0f * scale), IM_COL32(130, 136, 150, 255), footer);
            // A dot for the status: green ready, orange incomplete, grey not found
            const ImU32 dot = entry.ready() ? IM_COL32(90, 200, 120, 255) : entry.found ? IM_COL32(230, 160, 60, 255) : IM_COL32(90, 94, 104, 255);
            draw->AddCircleFilled(ImVec2(p1.x - 12.0f * scale, p1.y - 12.0f * scale), 5.0f * scale, dot);
            draw->PopClipRect();
            draw->AddRect(p0, p1, isSelected ? IM_COL32(120, 190, 255, 255) : IM_COL32(60, 64, 74, 255), 0.0f, 0, isSelected ? 3.0f : 1.0f);
            ImGui::PopID();
        }
        ImGui::EndChild();
    }

    // The tree's row: its arrow (a folder's), its small tile, two lines of text
    void drawTreeRow(const Row &row, ImVec2 p0, ImVec2 p1, float indent, float arrowW, float miniW) const
    {
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const float scale = ImGui::GetStyle().FontScaleMain, line = ImGui::GetTextLineHeight();
        const float middle = (p0.y + p1.y) * 0.5f;
        float x = p0.x + row.depth * indent;
        if (row.kind != ROW_GAME)
            drawArrow(draw, ImVec2(x + arrowW * 0.5f, middle), arrowW * 0.28f, isOpen(row), IM_COL32(170, 176, 190, 255));
        x += arrowW + 4.0f * scale;
        const ImVec2 m0(x, p0.y + 2.0f * scale), m1(x + miniW, p1.y - 2.0f * scale);
        char first[192], second[192], count[64];
        if (row.kind == ROW_PLATFORM)
        {
            drawBadge(draw, m0, m1, row.platform);
            snprintf(first, sizeof(first), "%s", platformNames[row.platform]);
            gamesText(row.games, count, sizeof(count));
            if (row.sets == 1)
                snprintf(second, sizeof(second), "%s, %s", count, ui::tr("1 merge set"));
            else
            {
                char sets[64];
                snprintf(sets, sizeof(sets), ui::tr("%d merge sets"), row.sets);
                snprintf(second, sizeof(second), "%s, %s", count, sets);
            }
        }
        else if (row.kind == ROW_SET)
        {
            // The parent's title, known even when its files are not there
            const hl::GameEntry *parent = list->find(row.set);
            drawMini(draw, m0, m1, row.set, "", row.platform);
            snprintf(first, sizeof(first), "%s", parent ? parent->description : row.set);
            gamesText(row.games, count, sizeof(count));
            snprintf(second, sizeof(second), "[%s]  %s", row.set, count);
        }
        else
        {
            const Entry &entry = entries[row.entry];
            const hl::GameEntry &g = game(entry);
            char size[32];
            drawMini(draw, m0, m1, g.name, g.parent, row.platform);
            formatSize(entry.size, size, sizeof(size));
            snprintf(first, sizeof(first), "%s", g.description);
            snprintf(second, sizeof(second), "[%s]  %s  %s  %s", g.name, g.year, g.manufacturer, size);
        }
        x += miniW + 8.0f * scale;
        draw->AddText(ImVec2(x, middle - line - 1.0f * scale), IM_COL32(215, 220, 230, 255), first);
        draw->AddText(ImVec2(x, middle + 1.0f * scale), IM_COL32(130, 136, 150, 255), second);
    }

    void drawTree(float gridW)
    {
        const float scale = ImGui::GetStyle().FontScaleMain, line = ImGui::GetTextLineHeight();
        const float rowH = std::round(line * 2.0f + 6.0f * scale), miniW = std::round((rowH - 4.0f * scale) * 4.0f / 3.0f);
        const float indent = 22.0f * scale, arrowW = 18.0f * scale;
        ImGui::BeginChild("##tree", ImVec2(gridW, 0.0f), false);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 2.0f * scale));
        for (int k = 0; k < (int)rows.size(); k++)
        {
            const Row &row = rows[k];
            ImGui::PushID(k);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const bool isSelected = k == treeRow;
            if (selectableRow(isSelected, ImGuiSelectableFlags_None, rowH))
            {
                // A click on a folder's arrow, or a double click on it, opens or closes it; a double click on a game launches it
                const bool twice = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                const bool onArrow = ImGui::GetIO().MousePos.x < p0.x + row.depth * indent + arrowW + 2.0f * scale;
                if (row.kind != ROW_GAME && (onArrow || twice))
                    setOpen(row, !isOpen(row));
                setRow(k);
                scrollToSelected = false;
                if (row.kind == ROW_GAME && twice)
                    launch = row.entry;
            }
            const ImVec2 p1 = ImGui::GetItemRectMax();
            if (isSelected && scrollToSelected)
            {
                keepVisible(p0.y, p1.y);
                scrollToSelected = false;
            }
            if (ImGui::IsRectVisible(p0, p1))
                drawTreeRow(row, p0, p1, indent, arrowW, miniW);
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        ImGui::EndChild();
    }

    void drawList(float gridW)
    {
        hl::Config *cfg = hl::Config::get();
        const float scale = ImGui::GetStyle().FontScaleMain, line = ImGui::GetTextLineHeight();
        const float rowH = std::round(line * 2.0f), miniW = std::round(rowH * 4.0f / 3.0f);
        const ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_Resizable | ImGuiTableFlags_Reorderable |
                                      ImGuiTableFlags_Hideable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
                                      ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_BordersOuter;
        if (!ImGui::BeginTable("##list", NUM_COLUMNS, flags, ImVec2(gridW, ImGui::GetContentRegionAvail().y)))
            return;
        // The columns share the width in proportion to their header (its arrow
        // too) or the text given, the title the widest; the merge set and the
        // year hidden until shown (a right click on the header) or sorted by
        auto weight = [&](const char *header, const char *sample) {
            return std::max(ImGui::CalcTextSize(header).x + 20.0f * scale, ImGui::CalcTextSize(sample).x);
        };
        const ImGuiTableColumnFlags stretch = ImGuiTableColumnFlags_WidthStretch, hidden = stretch | ImGuiTableColumnFlags_DefaultHide;
        ImGui::TableSetupColumn("##picture", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_NoResize |
                                             ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoHide | ImGuiTableColumnFlags_NoHeaderLabel,
                                miniW);
        ImGui::TableSetupColumn(ui::tr("Title"), stretch | ImGuiTableColumnFlags_NoHide, weight("", "Cyber Troopers Virtual-On 4"), hl::SORT_TITLE);
        ImGui::TableSetupColumn(ui::tr("ROM"), stretch, weight(ui::tr("ROM"), "sgnascaro"), hl::SORT_ROM);
        ImGui::TableSetupColumn(ui::tr("Merge set"), hidden, weight(ui::tr("Merge set"), "sgnascar"), hl::SORT_MERGE_SET);
        ImGui::TableSetupColumn(ui::tr("Platform"), stretch, weight(ui::tr("Platform"), "Atomiswave"), hl::SORT_PLATFORM);
        ImGui::TableSetupColumn(ui::tr("Year"), hidden, weight(ui::tr("Year"), "0000"), hl::SORT_YEAR);
        ImGui::TableSetupColumn(ui::tr("Date"), stretch, weight(ui::tr("Date"), "0000-00-00"), hl::SORT_DATE);
        ImGui::TableSetupColumn(ui::tr("Size"), stretch, weight(ui::tr("Size"), "0000.0 MB"), hl::SORT_SIZE);
        ImGui::TableSetupScrollFreeze(0, 1);
        // The order chosen elsewhere (S, the toolbar, the settings read) shown
        // by the header; its column shown when hidden, until the order changes
        int sortColumn = -1;
        for (int column = 0; column < NUM_COLUMNS; column++)
            if (columnSorts[column] == cfg->picker_sort)
                sortColumn = column;
        if (listSync > 0 && sortColumn >= 0)
        {
            ImGuiTable *table = ImGui::GetCurrentTable();
            if (!table->Columns[sortColumn].IsUserEnabled)
            {
                ImGui::TableSetColumnEnabled(sortColumn, true);
                if (shownForSort >= 0 && shownForSort != sortColumn)
                    ImGui::TableSetColumnEnabled(shownForSort, false);
                shownForSort = sortColumn;
            }
            else if (shownForSort >= 0 && shownForSort != sortColumn)
            {
                ImGui::TableSetColumnEnabled(shownForSort, false);
                shownForSort = -1;
            }
            ImGui::TableSetColumnSortDirection(sortColumn, cfg->picker_descending ? ImGuiSortDirection_Descending : ImGuiSortDirection_Ascending, false);
        }
        ImGui::TableHeadersRow();
        // A header clicked: its order
        if (ImGuiTableSortSpecs *specs = ImGui::TableGetSortSpecs())
        {
            const bool shown = specs->SpecsCount > 0 && (int)specs->Specs[0].ColumnUserID == cfg->picker_sort &&
                               (specs->Specs[0].SortDirection == ImGuiSortDirection_Descending) == cfg->picker_descending;
            if (listSync > 0)
                listSync = shown ? 0 : listSync - 1;
            else if (specs->SpecsDirty && specs->SpecsCount > 0 && !shown)
                setSort((int)specs->Specs[0].ColumnUserID, specs->Specs[0].SortDirection == ImGuiSortDirection_Descending);
            specs->SpecsDirty = false;
        }

        for (int i : order)
        {
            const Entry &entry = entries[i];
            const hl::GameEntry &g = game(entry);
            ImGui::TableNextRow(ImGuiTableRowFlags_None, rowH);
            ImGui::TableSetColumnIndex(COLUMN_PICTURE);
            ImGui::PushID(i);
            const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + miniW, p0.y + rowH);
            const bool isSelected = i == selected;
            if (selectableRow(isSelected, ImGuiSelectableFlags_SpanAllColumns, rowH))
            {
                selected = i;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    launch = i;
            }
            if (isSelected && scrollToSelected)
            {
                keepVisible(p0.y, p1.y);
                scrollToSelected = false;
            }
            drawMini(ImGui::GetWindowDrawList(), p0, p1, g.name, g.parent, entry.platform);
            auto cell = [&](int column, const char *text) {
                if (!ImGui::TableSetColumnIndex(column))
                    return;
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (rowH - line) * 0.5f);
                ImGui::TextUnformatted(text);
            };
            char size[32], date[32];
            formatSize(entry.size, size, sizeof(size));
            formatDate(entry.date, date, sizeof(date));
            cell(COLUMN_TITLE, g.description);
            cell(COLUMN_ROM, g.name);
            cell(COLUMN_MERGE_SET, entry.mergeSet);
            cell(COLUMN_PLATFORM, platformNames[entry.platform]);
            cell(COLUMN_YEAR, g.year);
            cell(COLUMN_DATE, date);
            cell(COLUMN_SIZE, size);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    void drawGamePane(const Entry &cur)
    {
        const hl::GameEntry &g = game(cur);
        // Its pictures, one after the other every 2 s
        const int pictures = ui::artworkCount(g.name, g.parent);
        if (pictures > 0)
        {
            ui::ArtworkImage picture;
            const int shown = (int)(ImGui::GetTime() / 2.0) % pictures;
            const float w = ImGui::GetContentRegionAvail().x;
            const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + w, p0.y + w * 0.75f);
            if (ui::artworkGet(g.name, g.parent, shown, &picture) || ui::artworkGet(g.name, g.parent, 0, &picture))
                drawFitted(ImGui::GetWindowDrawList(), picture, p0, p1);
            ImGui::Dummy(ImVec2(w, w * 0.75f));
        }
        ImGui::TextWrapped("%s", g.description);
        ImGui::TextDisabled("%s  %s", g.manufacturer, g.year);
        ImGui::Separator();
        ImGui::PushTextWrapPos(0.0f);
        char status[128];
        statusText(cur, status, sizeof(status));
        ImGui::Text(ui::tr("%s: %s"), ui::tr("Status"), status);
        ImGui::Text(ui::tr("%s: %s"), ui::tr("System"), list->system_name (cur.index).c_str ());
        // Its own settings, the game not started (games/<set>.ini)
        ImGui::BeginDisabled(anyWindowOpen());
        if (ImGui::Button(ui::tr("Game options (O)")))
            openGameSettings = true;
        ImGui::EndDisabled();
        ImGui::Spacing();
        ImGui::TextDisabled("%s", ui::tr("Cabinet"));
        ImGui::Text(ui::tr("%s: %s"), ui::tr("Link"),
                    g.link ? ui::tr("yes (communication board, emulated: [Network] in hikaruloader.ini)") : ui::tr("no"));
        ImGui::Text(ui::tr("%s: %s"), ui::tr("Force feedback"),
                    g.ffb ? ui::tr("yes (drive board: its EPROM from srally2.zip, simulated without)") : ui::tr("no"));
        ImGui::Spacing();
        ImGui::TextDisabled("%s", ui::tr("MAME set"));
        ImGui::TextUnformatted(g.name);
        if (g.parent[0])
            ImGui::TextDisabled(ui::tr("Clone of %s"), g.parent);
        if (g.bios[0])
        {
            ImGui::TextDisabled("%s", ui::tr("BIOS"));
            ImGui::TextUnformatted(g.bios);
        }
        char size[32], date[32];
        formatSize(cur.size, size, sizeof(size));
        formatDate(cur.date, date, sizeof(date));
        ImGui::TextDisabled(ui::tr("%s: %s"), ui::tr("Size"), size);
        ImGui::TextDisabled(ui::tr("%s: %s"), ui::tr("Date"), date);
        ImGui::Spacing();
        ImGui::TextDisabled("%s", gamesFolders.size() > 1 ? ui::tr("Games folders") : ui::tr("Games folder"));
        for (const std::string &folder : gamesFolders)
            ImGui::TextUnformatted(folder.c_str());
        ImGui::PopTextWrapPos();
    }

    // A platform's row: its picture or badge, its games, their size
    void drawPlatformPane()
    {
        const int platform = rows[treeRow].platform;
        const float w = ImGui::GetContentRegionAvail().x;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        drawBadge(ImGui::GetWindowDrawList(), p0, ImVec2(p0.x + w, p0.y + w * 0.5f), platform);
        ImGui::Dummy(ImVec2(w, w * 0.5f));
        ImGui::TextUnformatted(platformNames[platform]);
        ImGui::Separator();
        uint64_t bytes = 0;
        for (const Entry &entry : entries)
            if (entry.platform == platform)
                bytes += entry.size;
        char games[64], size[32];
        gamesText(rows[treeRow].games, games, sizeof(games));
        formatSize(bytes, size, sizeof(size));
        ImGui::TextUnformatted(games);
        if (rows[treeRow].sets == 1)
            ImGui::TextUnformatted(ui::tr("1 merge set"));
        else
            ImGui::Text(ui::tr("%d merge sets"), rows[treeRow].sets);
        ImGui::Text(ui::tr("%s: %s"), ui::tr("Size"), size);
    }

    void draw()
    {
        ui::artworkPoll();
        const ImGuiViewport *viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.07f, 0.09f, 1.0f));
        if (!ImGui::Begin("##picker", nullptr, flags))
        {
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
            return;
        }
        // No keys' navigation in it: the picker drives the selection itself
        // (the arrows would also go to the pane's button, Enter press it)
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);

        ImGui::TextUnformatted(ui::tr("Select a game"));
        const char *hint = ui::tr("Enter: launch   O: game options   V: view   S: sort   Tab: settings   Esc: quit");
        ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(hint).x - ImGui::GetStyle().WindowPadding.x);
        ImGui::TextDisabled("%s", hint);
        ImGui::Separator();

        if (gamesFolders.size() > 1)
            ImGui::TextDisabled(ui::tr("%d of %d games ready in %d folders"), (int)entries.size(), known, (int)gamesFolders.size());
        else
            ImGui::TextDisabled(ui::tr("%d of %d games ready in %s"), (int)entries.size(), known, gamesDir.c_str());
        if (!message.empty())
        {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "%s", message.c_str());
            ImGui::PopTextWrapPos();
        }

        if (entries.empty())
        {
            popupOpen = false;
            ImGui::PopItemFlag();
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
            return;
        }

        selected = std::clamp(selected, 0, (int)entries.size() - 1);
        drawToolbar();
        const int view = hl::Config::get()->picker_view;
        const float scale = ImGui::GetStyle().FontScaleMain;
        const float paneW = std::min(360.0f * scale, ImGui::GetContentRegionAvail().x * 0.34f);
        const float gridW = ImGui::GetContentRegionAvail().x - paneW - 8.0f;
        const ImVec2 tile(180.0f * scale, 135.0f * scale);
        const int columns = std::max(1, (int)(gridW / (tile.x + ImGui::GetStyle().ItemSpacing.x)));
        // A page: the rows the view shows
        const float rowStep = view == hl::PICKER_TILES ? tile.y + ImGui::GetStyle().ItemSpacing.y
                                                       : ImGui::GetTextLineHeight() * 2.0f + 6.0f * scale;
        const int page = std::max(1, (int)(ImGui::GetContentRegionAvail().y / rowStep) - 1) * (view == hl::PICKER_TILES ? columns : 1);

        if (view == hl::PICKER_TREE)
            buildRows();
        if (!anyWindowOpen() && !popupOpen)
            handleKeys(columns, page);
        // A view changed by the keys: its rows
        if (hl::Config::get()->picker_view == hl::PICKER_TREE)
            buildRows();

        switch (hl::Config::get()->picker_view)
        {
        case hl::PICKER_TREE:
            drawTree(gridW);
            break;
        case hl::PICKER_LIST:
            drawList(gridW);
            break;
        default:
            drawTiles(gridW, tile, columns);
            break;
        }

        // Description pane
        ImGui::SameLine();
        ImGui::BeginChild("##pane", ImVec2(paneW, 0.0f), true);
        if (paneEntry() >= 0)
            drawGamePane(entries[selected]);
        else
            drawPlatformPane();
        ImGui::EndChild();

        popupOpen = !anyWindowOpen() && ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
        ImGui::PopItemFlag();
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }
};

void drawFrame(void (*draw)(void *), void *data)
{
    int width, height;
    hl::Window::drawable_size (&width, &height);
    ui::newFrame();
    draw(data);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, width, height);
    glClearColor(0.06f, 0.07f, 0.09f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ui::renderFrame(width, height);
    SDL_GL_SwapWindow(hl::Window::sdl_window ());
}
} // namespace

bool ui::Interface::pick_game (hl::GameList *list, char *name, size_t size, const char *message)
{
    hl::Config *cfg = hl::Config::get ();
    Picker picker;
    picker.list = list;
    picker.message = message ? message : "";
    // A request left from the settings in a game: scanned here anyway
    ui::takeRescanRequest(false);
    picker.scan();
    for (size_t i = 0; i < picker.entries.size(); i++)
        if (!strcmp(list->entries[picker.entries[i].index].name, cfg->last_game))
            picker.selected = (int)i;
    picker.reveal();

    hl::Window::set_title (nullptr);
    SDL_ShowCursor(SDL_ENABLE);
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    // The view or the order changed: into hikaruloader.ini, whatever ends the
    // picker, after the common settings are back
    struct ViewSaved
    {
        const Picker &picker;
        ~ViewSaved()
        {
            if (picker.viewChanged)
                hl::Config::save_picker();
        }
    } viewSaved{picker};
    // A game's options left open: the common settings back, whatever ends the picker
    struct CommonBack
    {
        ~CommonBack() { hl::Config::end_game(); }
    } commonBack;

    while (true)
    {
        SDL_Event event;
        hl::BackgroundKeys::poll();
        while (SDL_PollEvent(&event))
        {
            if (hl::Window::closing(&event))
                return false;
            if (ui::controlsCaptureEvent(&event))
                continue;
            // The controllers plugged in or out; the action the event presses
            const int action = hl::Input::handle_event (&event);
            if (action == hl::ACTION_QUIT)
                return false;
            const bool escape = event.type == SDL_KEYDOWN && !event.key.repeat &&
                                event.key.keysym.sym == SDLK_ESCAPE;
            // The game's options: Escape or Back (Guide + B) closes them, unsaved; Tab waits for them to close
            if (picker.gameSettings >= 0 && (escape || action == hl::ACTION_BACK || action == hl::ACTION_SETTINGS))
            {
                if (action != hl::ACTION_SETTINGS)
                    picker.endGameSettings();
                continue;
            }
            // Escape or the Back input (Guide + B) closes the settings
            if (action == hl::ACTION_SETTINGS || ((escape || action == hl::ACTION_BACK) && picker.settingsOpen))
            {
                picker.settingsOpen = !picker.settingsOpen;
                continue;
            }
            // Escape in a list of the picker's own (the order's): that list closed
            if (escape && picker.popupOpen)
            {
                ui::processEvent(&event);
                continue;
            }
            // Escape in the list itself: out of the program
            if (escape)
                return false;
            ui::processEvent(&event);
        }
        hl::Input::release_all ();

        drawFrame([](void *data) {
            Picker *p = (Picker *)data;
            p->draw();
            if (p->settingsOpen)
            {
                bool open = true;
                ui::drawSettings(&open, false);
                if (!open)
                    p->settingsOpen = false;
            }
            if (p->gameSettings >= 0)
            {
                bool open = true;
                ui::drawGameSettings(&open, p->game(p->entries[p->gameSettings]).description, p->gameTabFacts(p->gameSettings));
                // A controller's B closes them too, unsaved, but first a list opened in them
                if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) && !p->popupWasOpen)
                    open = false;
                p->popupWasOpen = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
                if (!open)
                    p->endGameSettings();
            }
        }, &picker);

        // Asked by O, Y or the pane's button: that game's settings read as it reads them
        if (picker.openGameSettings)
        {
            picker.openGameSettings = false;
            if (!picker.anyWindowOpen() && !picker.entries.empty() && picker.paneEntry() >= 0)
            {
                picker.beginGameSettings(std::clamp(picker.paneEntry(), 0, (int)picker.entries.size() - 1));
                picker.popupWasOpen = false;
            }
        }

        // The folders changed in the settings
        if (ui::takeRescanRequest(picker.settingsOpen))
        {
            picker.endGameSettings();
            picker.scan();
        }

        // Not while the game's options are open: Enter and the clicks are theirs
        if (picker.gameSettings >= 0)
            picker.launch = -1;
        if (picker.launch >= 0)
        {
            const Entry &entry = picker.entries[picker.launch];
            const hl::GameEntry &g = list->entries[entry.index];
            picker.launch = -1;
            if (entry.ready())
            {
                snprintf(name, size, "%s", g.name);
                snprintf(cfg->last_game, sizeof(cfg->last_game), "%s", g.name);
                // The key that launched the game is released in the game: for ImGui it would still be down
                ImGui::GetIO().ClearInputKeys();
                ImGui::GetIO().ClearInputMouse();
                return true;
            }
            char text[256];
            snprintf(text, sizeof(text), ui::tr("%s cannot start: some of its files are missing."), g.description);
            picker.message = text;
        }
        SDL_Delay(10);
    }
}

void ui::Interface::show_loading (const char *description)
{
    drawFrame([](void *data) {
        const char *description = (const char *)data;
        char text[256];
        snprintf(text, sizeof(text), ui::tr("Loading %s..."), description);
        const ImGuiViewport *viewport = ImGui::GetMainViewport();
        const ImVec2 size = ImGui::CalcTextSize(text);
        ImGui::GetBackgroundDrawList()->AddText(ImVec2(viewport->WorkPos.x + (viewport->WorkSize.x - size.x) * 0.5f,
                                                       viewport->WorkPos.y + (viewport->WorkSize.y - size.y) * 0.5f),
                                                IM_COL32(220, 225, 235, 255), text);
    }, (void *)description);
}
