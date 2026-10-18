// TH08: collect the game's songs (every th08_*.mid in th08.dat, th08_13b.mid
// included, in name order) and init.mid, and build the gm.dls subset blob with
// MidiBuild.  th08.dat is read through a callback with a small PBGZ reader of
// its own (file table, LZSS and the resource decryption, the same steps as the
// engine's PbgArchive and FileSystem::OpenFile), so it runs before the game
// starts and also on the PC check.  Platform independent.
#pragma once

#include "MidiBuild.hpp"

namespace th08midi
{

// Bank rule C (strict LSB), as the TH08 PSP port.
constexpr tdls::MapRule kGameRule = tdls::MAP_C_STRICT_LSB;
// TH08 1.00d: th08_00.mid .. th08_20.mid without th08_02.mid, plus th08_13b.mid.
constexpr u32 kGameSongCount = 21;

struct ArchiveReader
{
    u32 size; // th08.dat size in bytes
    // Reads bytes [offset, offset + bytes) of th08.dat into out; false on failure.
    bool (*read)(u32 offset, void *out, u32 bytes, void *user);
    void *user;
};

// dls/dlsSha256 are the whole gm.dls and its hash.  On success out.blob is
// owned by the caller (release with allocator).
bool BuildGameBlob(const ArchiveReader &dat, const u8 *dls, u32 dlsBytes, const u8 dlsSha256[32],
                   const BuildAllocator &allocator, BuildResult &out, u32 *songCount, BuildProgress progress,
                   void *progressUser);

// The archive reader alone (PC check): the decrypted bytes of one entry.
// The returned buffer is malloc'd (free with std::free); nullptr on failure.
u8 *ReadArchiveEntry(const ArchiveReader &dat, const char *name, u32 *size, const char **error);

} // namespace th08midi
