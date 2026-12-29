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

#include "mod_folder_namer.hpp"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <new>
#include <zlib.h>
#include "../../common/result.hpp"
#include "../../layeredfs/mod_folder.hpp"
#include "../../layeredfs/program_id.hpp"

namespace {

constexpr char ContentsRoot[] = "/kaihen/contents";
constexpr size_t ThreadStackSize = 0x8000;
/// Below HEN's main thread: nothing waits for the names.
constexpr int ThreadPriority = 0x2D;
constexpr Result OutOfMemory = MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
constexpr Result NotFound = MAKERESULT(Module_Libnx, LibnxError_NotFound);

// "<id> [<title>]" always fits the path that LayeredFS looks for.
static_assert(sizeof(ContentsRoot) + 16 + 2 + FolderTitleCapacity + 1 <=
              LayeredFs::ModFolderPathCapacity);

/// Opens the SD card on HEN's own FS root (fsp-srv command 18).
Result openSdCard(Handle fs_root, FsFileSystem* sd) {
    Service root = {};
    serviceCreate(&root, fs_root);
    root.own_handle = false;
    R_TRY(serviceDispatch(&root, 18,
        .out_num_objects = 1,
        .out_objects = &sd->s));
    // The directory shares the domain's session, as in common/sd_writer.cpp.
    serviceConvertToDomain(&sd->s);
    return 0;
}

/// The 16 hex digits at the start of a folder's name.
bool parseId(const char* name, u64* id) {
    u64 value = 0;
    for (size_t index = 0; index < 16; index++) {
        const char ch = name[index];
        u64 digit = 0;
        if (ch >= '0' && ch <= '9') digit = ch - '0';
        else if ((ch | 0x20) >= 'a' && (ch | 0x20) <= 'f')
            digit = (ch | 0x20) - 'a' + 10;
        else return false;
        value = value << 4 | digit;
    }
    *id = value;
    return true;
}

/// Reads a title's control data through NS's
/// IReadOnlyApplicationControlDataInterface.
Result readControlData(Service* reader, u64 application_id,
                       NsApplicationControlData* data) {
    // Command 6 answers for Switch 2 titles, which command 0 refuses. Its
    // first flag selects the icon's size.
    Result rc = NotFound;
    for (const u8 small_icon : {0, 1}) {
        const struct {
            u8 source;
            u8 small_icon;
            u8 index;
            u8 pad[5];
            u64 application_id;
        } in = {NsApplicationControlSource_Storage, small_icon, 0, {},
                application_id};
        struct {
            u32 unknown;
            u32 size;
        } out = {};
        rc = serviceDispatchInOut(reader, 6, in, out,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{data, sizeof(*data)}});
        if (R_SUCCEEDED(rc) && out.size >= sizeof(data->nacp)) return 0;
    }

    const struct {
        u8 source;
        u8 pad[7];
        u64 application_id;
    } in = {NsApplicationControlSource_Storage, {}, application_id};
    u32 size = 0;
    rc = serviceDispatchInOut(reader, 0, in, size,
        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
        .buffers = {{data, sizeof(*data)}});
    if (R_FAILED(rc)) return rc;
    return size >= sizeof(data->nacp) ? 0 : NotFound;
}

/// The first title that makes a folder name. English comes first in both of
/// the control data's formats.
bool chooseTitle(const NacpLanguageEntry* entries, size_t count,
                 char (&title)[FolderTitleCapacity]) {
    for (size_t index = 0; index < count; index++) {
        if (makeFolderTitle(entries[index].name, sizeof(entries[index].name),
                            title))
            return true;
    }
    return false;
}

bool readTitle(const NacpStruct& nacp, char (&title)[FolderTitleCapacity]) {
    if (nacp.titles_data_format != 1)
        return chooseTitle(nacp.lang_data.lang, 16, title);

    // Since 21.0.0 the titles can be compressed: 32 entries, raw DEFLATE.
    constexpr size_t EntryCount = 32;
    const auto& packed = nacp.lang_data.compressed_data;
    if (packed.buffer_size > sizeof(packed.buffer)) return false;
    auto* entries = static_cast<NacpLanguageEntry*>(
        std::calloc(EntryCount, sizeof(NacpLanguageEntry)));
    if (!entries) return false;
    z_stream stream = {};
    bool found = false;
    if (inflateInit2(&stream, -15) == Z_OK) {
        stream.next_in = const_cast<Bytef*>(packed.buffer);
        stream.avail_in = packed.buffer_size;
        stream.next_out = reinterpret_cast<Bytef*>(entries);
        stream.avail_out = EntryCount * sizeof(NacpLanguageEntry);
        const int status = inflate(&stream, Z_FINISH);
        inflateEnd(&stream);
        found = status == Z_STREAM_END &&
            chooseTitle(entries, EntryCount, title);
    }
    std::free(entries);
    return found;
}

} // namespace

ModFolderNamer::~ModFolderNamer() {
    finish(false);
}

Result ModFolderNamer::start(Handle fs_root, SmProxy* sm_proxy) {
    if (thread_started_) return 0;
    fs_root_ = fs_root;
    sm_proxy_ = sm_proxy;
    duplicates_ = 0;
    result_ = 0;
    folder_count_ = 0;
    done_.store(false, std::memory_order_release);
    folders_ = static_cast<Folder*>(std::calloc(MaxFolders, sizeof(Folder)));
    if (!folders_) return result_ = OutOfMemory;

    Result rc = threadCreate(&thread_, threadMain, this, nullptr,
                             ThreadStackSize, ThreadPriority, -2);
    if (R_SUCCEEDED(rc)) {
        rc = threadStart(&thread_);
        if (R_FAILED(rc)) threadClose(&thread_);
    }
    if (R_FAILED(rc)) {
        std::free(folders_);
        folders_ = nullptr;
        return result_ = rc;
    }
    thread_started_ = true;
    return 0;
}

void ModFolderNamer::threadMain(void* argument) {
    auto* self = static_cast<ModFolderNamer*>(argument);
    self->result_ = self->listFolders();
    if (R_SUCCEEDED(self->result_)) self->result_ = self->findTitles();
    self->done_.store(true, std::memory_order_release);
}

/// Lists the games that have a folder. Other names are left alone.
Result ModFolderNamer::listFolders() {
    FsFileSystem sd = {};
    R_TRY(openSdCard(fs_root_, &sd));
    FsDir directory = {};
    Result rc = fsFsOpenDirectory(&sd, ContentsRoot, FsDirOpenMode_ReadDirs,
                                  &directory);
    if (R_FAILED(rc)) {
        fsFsClose(&sd);
        // Without mods there is no folder.
        return rc == MAKERESULT(2, 1) ? 0 : rc;
    }

    auto* entry = new (std::nothrow) FsDirectoryEntry;
    if (!entry) rc = OutOfMemory;
    while (R_SUCCEEDED(rc)) {
        s64 count = 0;
        rc = fsDirRead(&directory, &count, 1, entry);
        if (R_FAILED(rc) || !count) break;
        u64 id = 0;
        const char* const name = entry->name;
        if (!parseId(name, &id) || (name[16] && name[16] != ' ') ||
            !LayeredFs::isApplicationProgramId(id) || (id & 0xfff))
            continue;
        size_t index = 0;
        while (index < folder_count_ && folders_[index].id != id) index++;
        if (index == MaxFolders) continue;
        if (index == folder_count_) folders_[folder_count_++].id = id;
        (name[16] ? folders_[index].named : folders_[index].unnamed) = true;
    }
    delete entry;
    fsDirClose(&directory);
    fsFsClose(&sd);
    return rc;
}

/// Finds the titles of the games whose folder has no name yet. A game that
/// NS does not know, such as a deleted one, keeps its folder's name.
Result ModFolderNamer::findTitles() {
    bool needed = false;
    for (size_t index = 0; index < folder_count_; index++) {
        if (!folders_[index].unnamed) continue;
        if (folders_[index].named) duplicates_++;
        else needed = true;
    }
    if (!needed) return 0;

    Handle handle = INVALID_HANDLE;
    R_TRY(sm_proxy_->openService("ns:am2", &handle));
    Service getter = {};
    serviceCreate(&getter, handle);
    Service reader = {};
    Result rc = serviceDispatch(&getter, 7989,
        .out_num_objects = 1,
        .out_objects = &reader);
    if (R_FAILED(rc)) {
        serviceClose(&getter);
        return rc;
    }

    auto* data = static_cast<NsApplicationControlData*>(
        std::malloc(sizeof(NsApplicationControlData)));
    if (!data) rc = OutOfMemory;
    for (size_t index = 0; data && index < folder_count_; index++) {
        Folder& folder = folders_[index];
        if (!folder.unnamed || folder.named) continue;
        // A Switch 2 Edition runs with an 04 ID, but NS can know the game by
        // the 01 ID of its Switch 1 version.
        Result read = readControlData(&reader, folder.id, data);
        if (R_FAILED(read) && folder.id >> 56 == 0x04)
            read = readControlData(
                &reader, (folder.id & 0x00ffffffffffffffull) | 1ull << 56, data);
        if (R_SUCCEEDED(read) && !readTitle(data->nacp, folder.title))
            read = NotFound;
        if (R_FAILED(read)) rc = read;
    }
    std::free(data);
    serviceClose(&reader);
    serviceClose(&getter);
    return rc;
}

void ModFolderNamer::finish(bool rename) {
    if (!thread_started_) return;
    threadWaitForExit(&thread_);
    threadClose(&thread_);
    thread_started_ = false;

    FsFileSystem sd = {};
    bool sd_open = false;
    for (size_t index = 0; rename && index < folder_count_; index++) {
        const Folder& folder = folders_[index];
        if (!folder.title[0]) continue;
        if (!sd_open) {
            const Result rc = openSdCard(fs_root_, &sd);
            if (R_FAILED(rc)) {
                result_ = rc;
                break;
            }
            sd_open = true;
        }
        // FS reads whole path buffers.
        char from[FS_MAX_PATH] = {};
        char to[FS_MAX_PATH] = {};
        std::snprintf(from, sizeof(from), "%s/%016lx", ContentsRoot, folder.id);
        std::snprintf(to, sizeof(to), "%s/%016lx [%s]", ContentsRoot,
                      folder.id, folder.title);
        const Result rc = fsFsRenameDirectory(&sd, from, to);
        if (R_FAILED(rc)) result_ = rc;
    }
    if (sd_open) {
        fsFsCommit(&sd);
        fsFsClose(&sd);
    }
    std::free(folders_);
    folders_ = nullptr;
    folder_count_ = 0;
}
