#include "MidiBuildGame.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace th08midi
{

namespace
{
constexpr u32 kMaxSongs = 32;
constexpr u32 kMaxFileBytes = 1024u * 1024u;
constexpr u32 kMaxTableBytes = 4u * 1024u * 1024u;

using i32 = int;

// FileSystem::Decrypt: interleaved XOR in chunks, the short tail left as is.
void Decrypt(const u8 *in, i32 size, u8 xorValue, u8 xorIncrement, i32 chunkSize, i32 maxBytes, u8 *out)
{
    i32 unencrypted = (size % chunkSize < chunkSize / 4) ? size % chunkSize : 0;
    unencrypted += size & 1;
    size -= unencrypted;
    i32 in_ = 0, out_ = 0;
    while (size > 0 && maxBytes > 0)
    {
        if (size < chunkSize)
            chunkSize = size;
        const i32 base = out_;
        i32 cursor = base + chunkSize - 1;
        for (i32 i = (chunkSize + 1) / 2; i > 0; i--, in_++)
        {
            out[cursor] = in[in_] ^ xorValue;
            cursor -= 2;
            xorValue = u8(xorValue + xorIncrement);
        }
        cursor = base + chunkSize - 2;
        for (i32 i = chunkSize / 2; i > 0; i--, in_++)
        {
            out[cursor] = in[in_] ^ xorValue;
            cursor -= 2;
            xorValue = u8(xorValue + xorIncrement);
        }
        size -= chunkSize;
        out_ = base + chunkSize;
        maxBytes -= chunkSize;
    }
    size += unencrypted;
    if (size > 0)
        std::memcpy(out + out_, in + in_, size_t(size));
}

// PBG LZSS: 1 + 8 bits literal, 0 + 13-bit offset + 4-bit length (+3);
// offset 0 ends the stream.  An 8 KiB dictionary starting at 1.
bool Lzss(const u8 *in, u32 inBytes, u8 *out, u32 outBytes)
{
    static u8 dict[0x2000];
    std::memset(dict, 0, sizeof(dict));
    u32 head = 1, done = 0, bytePos = 0, virtualBits = 0;
    u8 mask = 0x80, current = 0;
    bool fail = false, currentVirtual = false;
    auto bit = [&]() -> u32 {
        if (mask == 0x80)
        {
            currentVirtual = bytePos >= inBytes;
            if (!currentVirtual)
                current = in[bytePos++];
            else
            {
                // A zero byte after the data, as the game reads it; enough for the end mark only.
                current = 0;
                if (virtualBits >= 16)
                    fail = true;
            }
        }
        if (currentVirtual)
            ++virtualBits;
        const u32 value = (current & mask) ? 1 : 0;
        mask >>= 1;
        if (mask == 0)
            mask = 0x80;
        return value;
    };
    auto bits = [&](int count) -> u32 {
        u32 value = 0;
        while (count--)
            value = (value << 1) | bit();
        return value;
    };
    while (!fail)
    {
        if (bit())
        {
            const u8 value = u8(bits(8));
            if (done >= outBytes)
                return false;
            out[done++] = value;
            dict[head] = value;
            head = (head + 1) & 0x1fff;
        }
        else
        {
            const u32 offset = bits(13);
            if (offset == 0)
                break;
            const u32 length = bits(4) + 3;
            for (u32 i = 0; i < length; ++i)
            {
                const u8 value = dict[(offset + i) & 0x1fff];
                if (done >= outBytes)
                    return false;
                out[done++] = value;
                dict[head] = value;
                head = (head + 1) & 0x1fff;
            }
        }
    }
    return !fail && done == outBytes;
}

struct DecryptParams
{
    u8 key, xorValue, xorIncrement;
    i32 chunkSize, maxBytes;
};
// g_DecryptParams of the game (Global.cpp).
const DecryptParams kResourceKeys[8] = {
    {0x5d, 0x1b, 0x37, 0x0040, 0x2800}, {0x74, 0x51, 0xe9, 0x0040, 0x3000}, {0x71, 0xc1, 0x51, 0x1400, 0x2000},
    {0x8a, 0x03, 0x19, 0x1400, 0x7800}, {0x95, 0xab, 0xcd, 0x0200, 0x1000}, {0xb7, 0x12, 0x34, 0x0400, 0x2800},
    {0x9d, 0x35, 0x97, 0x0080, 0x2800}, {0xaa, 0x99, 0x37, 0x0400, 0x1000},
};

struct Entry
{
    char name[32];
    u32 offset, size;
};

struct Table
{
    Entry *entries = nullptr;
    u32 count = 0, tableOffset = 0;
    ~Table() { std::free(entries); }
};

u32 Le32(const u8 *p)
{
    return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
}

bool LoadTable(const ArchiveReader &dat, Table &table, const char **error)
{
    u8 header[16], plain[12];
    if (dat.size < 16 || !dat.read(0, header, 16, dat.user) || std::memcmp(header, "PBGZ", 4) != 0)
    {
        *error = "th08.dat is not a TH08 archive";
        return false;
    }
    Decrypt(header + 4, 12, 0x1b, 0x37, 12, 0x400, plain);
    const i32 count = i32(Le32(plain)) - 123456, offset = i32(Le32(plain + 4)) - 345678,
              tableBytes = i32(Le32(plain + 8)) - 567891;
    if (count <= 0 || count > 4096 || offset < 16 || u32(offset) >= dat.size || tableBytes <= 0 ||
        u32(tableBytes) > kMaxTableBytes || dat.size - u32(offset) > kMaxTableBytes)
    {
        *error = "th08.dat has an invalid file table";
        return false;
    }
    const u32 storedBytes = dat.size - u32(offset);
    u8 *stored = static_cast<u8 *>(std::malloc(storedBytes));
    u8 *packed = static_cast<u8 *>(std::malloc(storedBytes));
    u8 *text = static_cast<u8 *>(std::malloc(u32(tableBytes)));
    table.entries = static_cast<Entry *>(std::calloc(u32(count), sizeof(Entry)));
    bool ok = stored && packed && text && table.entries && dat.read(u32(offset), stored, storedBytes, dat.user);
    if (ok)
    {
        Decrypt(stored, i32(storedBytes), 0x3e, 0x9b, 0x80, 0x400, packed);
        ok = Lzss(packed, storedBytes, text, u32(tableBytes));
    }
    u32 cursor = 0;
    for (i32 i = 0; ok && i < count; ++i)
    {
        const u8 *end = static_cast<const u8 *>(std::memchr(text + cursor, 0, u32(tableBytes) - cursor));
        const u32 nameBytes = end ? u32(end - (text + cursor)) : 0;
        if (!end || nameBytes >= sizeof(table.entries[i].name) || u32(end - text) + 1 + 12 > u32(tableBytes))
        {
            ok = false;
            break;
        }
        std::memcpy(table.entries[i].name, text + cursor, nameBytes);
        cursor += nameBytes + 1;
        table.entries[i].offset = Le32(text + cursor);
        table.entries[i].size = Le32(text + cursor + 4);
        cursor += 12;
        if (table.entries[i].offset < 16 || table.entries[i].offset > u32(offset) ||
            (i > 0 && table.entries[i].offset < table.entries[i - 1].offset))
            ok = false;
    }
    std::free(stored);
    std::free(packed);
    std::free(text);
    if (!ok)
    {
        *error = "th08.dat file table could not be read";
        return false;
    }
    table.count = u32(count);
    table.tableOffset = u32(offset);
    return true;
}

u8 *ReadEntry(const ArchiveReader &dat, const Table &table, u32 index, u32 *size)
{
    const Entry &entry = table.entries[index];
    const u32 next = index + 1 < table.count ? table.entries[index + 1].offset : table.tableOffset;
    const u32 storedBytes = next - entry.offset;
    if (entry.size < 4 || entry.size > kMaxFileBytes || storedBytes == 0 || storedBytes > 2 * kMaxFileBytes)
        return nullptr;
    u8 *stored = static_cast<u8 *>(std::malloc(storedBytes));
    u8 *raw = static_cast<u8 *>(std::malloc(entry.size));
    bool ok = stored && raw && dat.read(entry.offset, stored, storedBytes, dat.user) &&
              Lzss(stored, storedBytes, raw, entry.size);
    std::free(stored);
    if (!ok)
    {
        std::free(raw);
        return nullptr;
    }
    // FileSystem::TryDecryptFromTable: "edz" + key byte, then the encrypted body.
    if (raw[0] == 0x85 - 0x20 && raw[1] == 0xa4 - 0x40 && raw[2] == 0xda - 0x60)
    {
        u32 key = 0;
        while (key < 8 && raw[3] != u8(kResourceKeys[key].key - (key << 4) - 0x10))
            ++key;
        if (key >= 8)
        {
            std::free(raw);
            return nullptr;
        }
        u8 *plain = static_cast<u8 *>(std::malloc(entry.size - 4));
        if (!plain)
        {
            std::free(raw);
            return nullptr;
        }
        const DecryptParams &p = kResourceKeys[key];
        Decrypt(raw + 4, i32(entry.size - 4), p.xorValue, p.xorIncrement, p.chunkSize, p.maxBytes, plain);
        std::free(raw);
        *size = entry.size - 4;
        return plain;
    }
    *size = entry.size;
    return raw;
}

bool IsSong(const char *name)
{
    const char *extension = std::strrchr(name, '.');
    return std::strncmp(name, "th08_", 5) == 0 && extension && std::strcmp(extension, ".mid") == 0;
}
} // namespace

u8 *ReadArchiveEntry(const ArchiveReader &dat, const char *name, u32 *size, const char **error)
{
    Table table;
    if (!LoadTable(dat, table, error))
        return nullptr;
    for (u32 i = 0; i < table.count; ++i)
        if (std::strcmp(table.entries[i].name, name) == 0)
        {
            u8 *data = ReadEntry(dat, table, i, size);
            if (!data)
                *error = "entry could not be read";
            return data;
        }
    *error = "entry not found";
    return nullptr;
}

bool BuildGameBlob(const ArchiveReader &dat, const u8 *dls, u32 dlsBytes, const u8 dlsSha256[32],
                   const BuildAllocator &allocator, BuildResult &out, u32 *songCount, BuildProgress progress,
                   void *progressUser)
{
    std::memset(&out, 0, sizeof(out));
    if (songCount)
        *songCount = 0;
    if (progress)
        progress("MIDI READ", progressUser);
    Table table;
    const char *error = nullptr;
    if (!LoadTable(dat, table, &error))
    {
        out.error = error;
        return false;
    }
    BuildFile files[kMaxSongs] = {};
    BuildFile init = {"init.mid", nullptr, 0};
    u32 count = 0;
    bool readFailed = false;
    // Entries are enumerated rather than named one by one: th08_13b.mid is a song too.
    for (u32 i = 0; i < table.count && !readFailed; ++i)
    {
        const char *name = table.entries[i].name;
        const bool song = IsSong(name);
        if (!song && std::strcmp(name, "init.mid") != 0)
            continue;
        if (song && count == kMaxSongs)
            continue;
        u32 size = 0;
        u8 *data = ReadEntry(dat, table, i, &size);
        if (!data)
        {
            readFailed = true;
            break;
        }
        BuildFile &file = song ? files[count++] : init;
        std::free(const_cast<u8 *>(file.data));
        file.name = name;
        file.data = data;
        file.size = size;
    }
    // The PC tool sorts by base name (strcmp order: th08_13.mid < th08_13b.mid).
    for (u32 i = 1; i < count; ++i)
        for (u32 j = i; j && std::strcmp(files[j - 1].name, files[j].name) > 0; --j)
        {
            const BuildFile previous = files[j - 1];
            files[j - 1] = files[j];
            files[j] = previous;
        }
    if (songCount)
        *songCount = count;
    bool ok = false;
    if (readFailed)
        out.error = "th08.dat could not be read";
    else if (count != kGameSongCount)
        out.error = "th08.dat does not hold the 21 songs of TH08 1.00d";
    else if (!init.data)
        out.error = "init.mid is not in th08.dat";
    else
        ok = BuildBlob(dls, dlsBytes, dlsSha256, files, count, "th08", kGameRule, allocator, out, progress,
                       progressUser, &init);
    for (u32 i = 0; i < count; ++i)
        std::free(const_cast<u8 *>(files[i].data));
    std::free(const_cast<u8 *>(init.data));
    return ok;
}

} // namespace th08midi
