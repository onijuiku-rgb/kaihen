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

#include <stddef.h>

/// The most bytes of a game's title that a mod folder's name gets, with the
/// terminating zero.
constexpr size_t FolderTitleCapacity = 65;

/// Makes a game's title, in UTF-8, fit for a folder name: without the
/// characters that FAT forbids, trademark signs and repeated spaces, and cut
/// between characters when it is too long. Returns false when nothing is left.
bool makeFolderTitle(const char* title, size_t capacity,
                     char (&output)[FolderTitleCapacity]);
