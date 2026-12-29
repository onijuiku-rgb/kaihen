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

#include "folder_title.hpp"

#include <cstring>

namespace {

/// The bytes of the UTF-8 character that starts with this byte, or zero for
/// a byte that starts none.
size_t characterSize(unsigned char first) {
    if (first < 0x80) return 1;
    if (first >= 0xc2 && first < 0xe0) return 2;
    if (first >= 0xe0 && first < 0xf0) return 3;
    if (first >= 0xf0 && first < 0xf5) return 4;
    return 0;
}

bool isTrademarkSign(const char* character, size_t size) {
    return (size == 2 && (!std::memcmp(character, "\xc2\xae", 2) ||
                          !std::memcmp(character, "\xc2\xa9", 2))) ||
           (size == 3 && !std::memcmp(character, "\xe2\x84\xa2", 3));
}

} // namespace

bool makeFolderTitle(const char* title, size_t capacity,
                     char (&output)[FolderTitleCapacity]) {
    size_t used = 0;
    bool space = false;
    for (size_t index = 0; index < capacity && title[index];) {
        const auto first = static_cast<unsigned char>(title[index]);
        size_t size = characterSize(first);
        for (size_t next = 1; next < size; next++) {
            if (index + next >= capacity ||
                (static_cast<unsigned char>(title[index + next]) & 0xc0) != 0x80)
                size = 0;
        }
        if (!size) {
            index++;
            continue;
        }
        const char* const character = title + index;
        index += size;
        if (first <= ' ') {
            space = true;
            continue;
        }
        if (first == 0x7f || std::strchr("/\\:*?\"<>|", first) ||
            isTrademarkSign(character, size))
            continue;
        const size_t gap = space && used ? 1 : 0;
        if (used + gap + size >= sizeof(output)) break;
        if (gap) output[used++] = ' ';
        space = false;
        std::memcpy(output + used, character, size);
        used += size;
    }
    output[used] = '\0';
    return used != 0;
}
