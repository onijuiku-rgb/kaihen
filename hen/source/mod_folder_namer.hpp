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

#include <atomic>
#include <switch.h>
#include "folder_title.hpp"
#include "sm_proxy.hpp"

/// Renames games' mod folders from "<id>" to "<id> [<title>]", which
/// LayeredFS finds as well (../../layeredfs/mod_folder.hpp).
///
/// A thread lists the folders and asks NS for the titles, so that a slow NS
/// cannot stop HEN's main loop. The main loop then renames them while no
/// application runs: a running game's mod files are opened by path.
class ModFolderNamer {
  public:
    ~ModFolderNamer();

    /// Starts the thread. The handle and the proxy must outlive it.
    Result start(Handle fs_root, SmProxy* sm_proxy);
    /// True from start() until finish().
    bool busy() const { return thread_started_; }
    /// True when the thread is done and finish() does not wait.
    bool ready() const { return done_.load(std::memory_order_acquire); }
    /// Renames the folders, unless rename is false, and becomes idle.
    void finish(bool rename);

    /// What the last run did, for the status file.
    u32 renamed() const { return renamed_; }
    /// Games with both an unnamed and a named folder. They stay as they are,
    /// and LayeredFS reads the unnamed one.
    u32 duplicates() const { return duplicates_; }
    /// Why folders kept their names: the last failure, or zero.
    Result result() const { return result_; }

  private:
    struct Folder {
        u64 id;
        bool unnamed;
        bool named;
        /// Empty until the title is known.
        char title[FolderTitleCapacity];
    };
    static constexpr size_t MaxFolders = 256;

    static void threadMain(void* argument);
    Result listFolders();
    Result findTitles();

    Thread thread_ = {};
    bool thread_started_ = false;
    std::atomic<bool> done_{false};
    Handle fs_root_ = INVALID_HANDLE;
    SmProxy* sm_proxy_ = nullptr;
    Folder* folders_ = nullptr;
    size_t folder_count_ = 0;
    u32 renamed_ = 0;
    u32 duplicates_ = 0;
    Result result_ = 0;
};
