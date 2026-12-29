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

// Host test of the titles in mod folder names. From hen/:
//   c++ -std=c++20 -Wall -Wextra -Werror tests/folder_title_test.cpp \
//       source/folder_title.cpp -o /tmp/folder_title_test && /tmp/folder_title_test

#include "../source/folder_title.hpp"

#include <cassert>
#include <cstring>
#include <string>

namespace {

void expectTitle(const std::string& title, const std::string& expected) {
    char output[FolderTitleCapacity];
    assert(makeFolderTitle(title.c_str(), title.size() + 1, output) ==
           !expected.empty());
    assert(output == expected);
}

} // namespace

int main() {
    expectTitle("Super Mario Odyssey", "Super Mario Odyssey");
    expectTitle("Super Mario Odyssey\xe2\x84\xa2", "Super Mario Odyssey");
    expectTitle("Mario + Rabbids\xc2\xae Kingdom Battle", "Mario + Rabbids Kingdom Battle");
    expectTitle("Zelda: Tears\n of  the Kingdom ", "Zelda Tears of the Kingdom");
    expectTitle("Pok\xc3\xa9mon", "Pok\xc3\xa9mon");
    expectTitle("???", "");
    expectTitle("", "");
    // A broken character is left out.
    expectTitle("A\xc3", "A");
    // Cut between characters.
    expectTitle(std::string(70, 'x'), std::string(64, 'x'));
    expectTitle(std::string(63, 'x') + "\xc3\xa9", std::string(63, 'x'));
    // A title that fills its field has no terminating zero.
    char output[FolderTitleCapacity];
    assert(makeFolderTitle("abc", 2, output) && !std::strcmp(output, "ab"));
}
