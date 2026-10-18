// PC check: build the TH08 gm.dls subset blob with the same code the Vita
// executable uses (vita/MidiBuildGame.cpp + vita/MidiBuild.cpp) and print its
// SHA-256 and the hashes of the songs it read from th08.dat.
//   midi_blob_check <th08.dat> <gm.dls> [out.tdsb]
#include "MidiBuildGame.hpp"
#include "tdls/sha256.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

static std::vector<unsigned char> ReadAll(const char *path)
{
    std::vector<unsigned char> data;
    FILE *f = std::fopen(path, "rb");
    if (!f)
        return data;
    unsigned char chunk[65536];
    size_t got;
    while ((got = std::fread(chunk, 1, sizeof(chunk), f)) > 0)
        data.insert(data.end(), chunk, chunk + got);
    std::fclose(f);
    return data;
}

static bool ReadDat(tdls::u32 offset, void *out, tdls::u32 bytes, void *user)
{
    FILE *f = static_cast<FILE *>(user);
    return std::fseek(f, long(offset), SEEK_SET) == 0 && std::fread(out, 1, bytes, f) == bytes;
}

static void *Alloc(tdls::u32 bytes, tdls::u32 align, void *)
{
    void *p = nullptr;
    if (posix_memalign(&p, align < sizeof(void *) ? sizeof(void *) : align, bytes ? bytes : 1) != 0)
        return nullptr;
    return p;
}
static void Release(void *p, void *) { std::free(p); }
static void Progress(const char *stage, void *) { std::fprintf(stderr, "progress: %s\n", stage); }

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: %s <th08.dat> <gm.dls> [out.tdsb]\n", argv[0]);
        return 2;
    }
    FILE *dat = std::fopen(argv[1], "rb");
    const std::vector<unsigned char> dls = ReadAll(argv[2]);
    if (!dat || dls.empty())
        return 2;
    std::fseek(dat, 0, SEEK_END);
    const th08midi::ArchiveReader reader = {tdls::u32(std::ftell(dat)), ReadDat, dat};
    // The songs as the reader sees them (compare with the PC tool's usage list).
    static const char *const names[] = {"init.mid", "th08_00.mid", "th08_13b.mid", "th08_20.mid"};
    for (const char *name : names)
    {
        tdls::u32 size = 0;
        const char *error = nullptr;
        tdls::u8 *data = th08midi::ReadArchiveEntry(reader, name, &size, &error);
        if (!data)
        {
            std::printf("FAIL %s: %s\n", name, error);
            return 1;
        }
        tdls::u8 digest[32];
        char hex[65];
        tdls::sha256Buffer(data, size, digest);
        tdls::sha256Hex(digest, hex);
        std::printf("entry %s %u %s\n", name, size, hex);
        std::free(data);
    }
    tdls::u8 dlsSha[32];
    tdls::sha256Buffer(dls.data(), (tdls::u32)dls.size(), dlsSha);
    th08midi::BuildResult result;
    const th08midi::BuildAllocator allocator = {Alloc, Release, nullptr};
    tdls::u32 songs = 0;
    const bool ok = th08midi::BuildGameBlob(reader, dls.data(), (tdls::u32)dls.size(), dlsSha, allocator, result,
                                            &songs, Progress, nullptr);
    std::fclose(dat);
    if (!ok)
    {
        std::printf("FAIL %s\n", result.error ? result.error : "?");
        return 1;
    }
    char hex[65];
    tdls::sha256Hex(result.blobSha256, hex);
    std::printf("songs=%u tones=%u instruments=%u regions=%u waves=%u\n", songs, result.tones, result.instruments,
                result.regions, result.waves);
    std::printf("usage=%s\nlist=%s\nblob_bytes=%u\nblob_sha256=%s\n", result.usageSha, result.manifestSha,
                result.blobBytes, hex);
    if (argc > 3)
    {
        FILE *o = std::fopen(argv[3], "wb");
        if (!o || std::fwrite(result.blob, 1, result.blobBytes, o) != result.blobBytes)
            return 1;
        std::fclose(o);
    }
    std::free(result.blob);
    return 0;
}
