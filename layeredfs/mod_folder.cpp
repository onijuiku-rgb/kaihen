/*
 * Copyright (c) ouncebrew
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "mod_folder.hpp"

namespace LayeredFs {
namespace {

constexpr char Root[] = "/kaihen/contents";
constexpr size_t IdStart = sizeof(Root); // after the root and a slash
constexpr size_t IdEnd = IdStart + 16;
constexpr uint32_t OpenModeDirectories = 1;

} // namespace

size_t formatModFolder(uint64_t folder_id,
                       char (&path)[ModFolderPathCapacity]) {
    for (size_t index = 0; index < IdStart; index++) path[index] = Root[index];
    path[IdStart - 1] = '/';
    for (size_t index = 0; index < 16; index++) {
        path[IdStart + index] =
            "0123456789abcdef"[(folder_id >> (60 - index * 4)) & 15];
    }
    path[IdEnd] = '\0';
    return IdEnd;
}

size_t findModFolder(void* sd_filesystem, uint64_t folder_id,
                     const CodeFsDirectoryMethods& methods,
                     CodeFsDirectoryEntry* entry,
                     char (&path)[ModFolderPathCapacity]) {
    size_t length = formatModFolder(folder_id, path);
    // The path ends after the root until the root has been opened.
    path[IdStart - 1] = '\0';
    void* directory = nullptr;
    CodeFsDirectoryOutput output = {&directory};
    const uint32_t opened = methods.open(sd_filesystem, &output, path,
                                         OpenModeDirectories);
    path[IdStart - 1] = '/';
    if (!directory) return length;

    const CodeFsDirectoryBuffer buffer = {entry, sizeof(*entry)};
    for (;;) {
        uint64_t count = 0;
        if (opened || methods.read(directory, &count, &buffer) || count != 1)
            break;
        if (entry->type != 0) continue;
        const char* const name = entry->name;
        size_t index = 0;
        // The SD card's names ignore case: 0x20 makes a letter lowercase and
        // leaves a digit as it is.
        while (index < 16 && (name[index] | 0x20) == path[IdStart + index])
            index++;
        if (index != 16) continue;
        if (!name[16]) {
            length = IdEnd;
            break;
        }
        if (name[16] != ' ' || length != IdEnd) continue;
        for (; name[index] && IdStart + index < ModFolderPathCapacity - 1;
             index++)
            path[IdStart + index] = name[index];
        if (!name[index]) length = IdStart + index;
    }
    methods.release(directory);
    path[length] = '\0';
    return length;
}

} // namespace LayeredFs
