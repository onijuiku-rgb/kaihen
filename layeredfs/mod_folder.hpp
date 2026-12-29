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

#pragma once

#include "codefs_scan.hpp"

namespace LayeredFs {

/// Room for a mod folder's path, "/kaihen/contents/<id> [<title>]", with its
/// terminating zero. A folder with a longer name is not found.
constexpr size_t ModFolderPathCapacity = 118;

/// Writes the path of the mod folder that is named with the ID alone, and
/// returns the path's length.
size_t formatModFolder(uint64_t folder_id,
                       char (&path)[ModFolderPathCapacity]);

/// Finds the folder in /kaihen/contents that holds a game's mods, writes
/// its path and returns the path's length. The folder is named with the ID in
/// 16 hex digits, alone or followed by a space and any text, such as
/// "0100000000010000 [Super Mario Odyssey]". The ID alone comes first when
/// both exist. Without either, the path is the one with the ID alone.
///
/// The FS resident (ExeFS mods) and HEN (RomFS mods) both use this, so that
/// they always read the same folder. entry is scratch space.
size_t findModFolder(void* sd_filesystem, uint64_t folder_id,
                     const CodeFsDirectoryMethods& methods,
                     CodeFsDirectoryEntry* entry,
                     char (&path)[ModFolderPathCapacity]);

} // namespace LayeredFs
