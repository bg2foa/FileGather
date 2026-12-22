// Build-time native Windows cabinet.dll LZMS package builder (packs FileGather.exe + Uninstall.exe)
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr DWORD kAlgLzms = 0x00000005u;
constexpr int kInfoBlockSize = 1;
constexpr uint8_t kPkgMagic[8] = {'F','G','P','K','G','0','1','\0'};

using CompHandle = void*;
using FnCreateComp = BOOL(WINAPI*)(DWORD, PVOID, CompHandle*);
using FnCloseComp  = BOOL(WINAPI*)(CompHandle);
using FnCompress   = BOOL(WINAPI*)(CompHandle, LPCVOID, SIZE_T, PVOID, SIZE_T, PSIZE_T);
using FnSetCompInfo = BOOL(WINAPI*)(CompHandle, int, LPCVOID, SIZE_T);

template <typename Fn>
Fn sym(HMODULE m, const char* name) {
    return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(m, name)));
}

void put_u32(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v & 0xFFu);
    p[1] = uint8_t((v >> 8) & 0xFFu);
    p[2] = uint8_t((v >> 16) & 0xFFu);
    p[3] = uint8_t((v >> 24) & 0xFFu);
}

void put_u64(uint8_t* p, uint64_t v) {
    put_u32(p, uint32_t(v & 0xFFFFFFFFull));
    put_u32(p + 4, uint32_t(v >> 32));
}

bool compress_lzms(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
    HMODULE mod = LoadLibraryW(L"cabinet.dll");
    if (!mod) return false;
    auto pCreate  = sym<FnCreateComp>(mod, "CreateCompressor");
    auto pClose   = sym<FnCloseComp>(mod, "CloseCompressor");
    auto pComp    = sym<FnCompress>(mod, "Compress");
    auto pSetInfo = sym<FnSetCompInfo>(mod, "SetCompressorInformation");

    CompHandle h = nullptr;
    if (!pCreate(kAlgLzms, nullptr, &h)) return false;
    DWORD blk = 4u << 20;
    if (pSetInfo) pSetInfo(h, kInfoBlockSize, &blk, sizeof(blk));

    out.resize(in.size() + 65536);
    SIZE_T out_len = 0;
    BOOL ok = pComp(h, in.data(), in.size(), out.data(), out.size(), &out_len);
    pClose(h);
    if (!ok) return false;
    out.resize(out_len);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4 || ((argc - 2) % 2) != 0) {
        std::cerr << "Usage: pack_payload <out.pkg> <entry1_name> <file1_path> [...]\n";
        return 2;
    }

    std::vector<uint8_t> pkg;
    pkg.insert(pkg.end(), kPkgMagic, kPkgMagic + 8);
    uint32_t count = static_cast<uint32_t>((argc - 2) / 2);
    uint8_t cnt_le[4];
    put_u32(cnt_le, count);
    pkg.insert(pkg.end(), cnt_le, cnt_le + 4);

    for (uint32_t i = 0; i < count; ++i) {
        std::string name = argv[2 + i * 2];
        std::string path = argv[3 + i * 2];

        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (!ifs) {
            std::cerr << "Failed to open input: " << path << "\n";
            return 1;
        }
        std::streamsize sz = ifs.tellg();
        ifs.seekg(0, std::ios::beg);
        std::vector<uint8_t> raw(static_cast<size_t>(sz));
        if (sz > 0 && !ifs.read(reinterpret_cast<char*>(raw.data()), sz)) {
            std::cerr << "Failed to read input: " << path << "\n";
            return 1;
        }

        std::vector<uint8_t> comp;
        if (!compress_lzms(raw, comp)) {
            std::cerr << "LZMS compress failed for: " << path << "\n";
            return 1;
        }

        uint8_t hdr[16];
        put_u32(hdr, static_cast<uint32_t>(name.size()));
        put_u64(hdr + 4, static_cast<uint64_t>(raw.size()));
        put_u32(hdr + 12, static_cast<uint32_t>(comp.size()));

        pkg.insert(pkg.end(), hdr, hdr + 16);
        pkg.insert(pkg.end(), name.begin(), name.end());
        pkg.insert(pkg.end(), comp.begin(), comp.end());
    }

    std::ofstream ofs(argv[1], std::ios::binary | std::ios::trunc);
    if (!ofs || !ofs.write(reinterpret_cast<const char*>(pkg.data()), static_cast<std::streamsize>(pkg.size()))) {
        std::cerr << "Failed to write package: " << argv[1] << "\n";
        return 1;
    }

    std::cout << "Packed " << count << " files -> " << argv[1] << " (" << pkg.size() << " bytes)\n";
    return 0;
}
