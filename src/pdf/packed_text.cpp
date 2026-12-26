#include "pdf/packed_text.h"

#include <algorithm>
#include <cstring>

#include <mupdf/fitz.h>

#include "core/ascii.h"

namespace on::pdf {

namespace {

constexpr size_t kBlock = 512;

size_t octal(const char* s, size_t n)
{
    size_t v = 0;
    for (size_t i = 0; i < n && s[i]; ++i)
        if (s[i] >= '0' && s[i] <= '7')
            v = v * 8 + size_t(s[i] - '0');
    return v;
}

bool isTarHeader(const char* b)
{
    if (!b[0])
        return false;
    size_t sum = 0;
    for (size_t i = 0; i < kBlock; ++i)
        sum += i >= 148 && i < 156 ? (size_t)' ' : (size_t)(unsigned char)b[i];
    return octal(b + 148, 8) == sum;
}

std::string field(const char* s, size_t n) { return std::string(s, strnlen(s, n)); }

} // namespace

std::map<std::string, std::string> packedTexts(const fs::path& archive, const std::vector<std::string>& endings, size_t most)
{
    std::map<std::string, std::string> out;
    auto* ctx = fz_new_context(nullptr, nullptr, 1 << 20);
    if (!ctx)
        throw Error("out of memory");
    fz_set_warning_callback(ctx, [](void*, const char*) {}, nullptr);
    fz_set_error_callback(ctx, [](void*, const char*) {}, nullptr);
    fz_stream *file = nullptr, *stream = nullptr;
    std::string error;
    size_t total = 0;
    fz_var(file);
    fz_var(stream);
    // (what has a destructor is made out here: MuPDF's errors jump)
    std::string name, longName, content;
    std::vector<char> block(kBlock), piece(1 << 16);
    const auto path = pathString(archive);
    bool pdf = false, whole = true;
    fz_try(ctx)
    {
        file = fz_open_file(ctx, path.c_str());
        unsigned char magic[5] = {};
        const size_t got = fz_read(ctx, file, magic, 5);
        fz_seek(ctx, file, 0, SEEK_SET);
        pdf = got == 5 && std::memcmp(magic, "%PDF-", 5) == 0;
        const bool zipped = got > 2 && magic[0] == 0x1f && magic[1] == 0x8b;
        stream = zipped ? fz_open_flated(ctx, file, 15 + 16) : fz_keep_stream(ctx, file);
        size_t have = pdf ? 0 : fz_read(ctx, stream, (unsigned char*)block.data(), kBlock);
        if (!pdf && (have < kBlock || !isTarHeader(block.data()))) {  // one file
            if (have >= 5 && std::memcmp(block.data(), "%PDF-", 5) == 0) {
                pdf = true;
            } else {
                content.assign(block.data(), have);
                while (content.size() <= most && (have = fz_read(ctx, stream, (unsigned char*)piece.data(), piece.size())) > 0)
                    content.append(piece.data(), have);
                whole = content.size() <= most;
                if (whole)
                    out["main.tex"].swap(content);
            }
        } else if (!pdf) {
            while (have == kBlock && isTarHeader(block.data())) {
                const char* b = block.data();
                size_t size = octal(b + 124, 12);
                const char type = b[156];
                name = field(b, 100);
                if (std::memcmp(b + 257, "ustar", 5) == 0 && b[345])
                    name = field(b + 345, 155) + "/" + name;
                if (!longName.empty()) {
                    name.swap(longName);
                    longName.clear();
                }
                const size_t padded = (size + kBlock - 1) / kBlock * kBlock;
                bool wanted = false;
                if (type == '0' || type == 0) {
                    std::string lower;
                    for (char c : name)
                        lower += (char)ascii::tolower((unsigned char)c);
                    wanted = std::any_of(endings.begin(), endings.end(), [&](auto& e) { return endsWith(lower, e); });
                }
                if (wanted && total + size > most) {
                    whole = false;
                    wanted = false;
                }
                if (wanted || (type == 'L' && size < 4096)) {
                    content.assign(padded, '\0');
                    const size_t read = padded ? fz_read(ctx, stream, (unsigned char*)content.data(), padded) : 0;
                    content.resize(std::min(read, size));
                    if (wanted) {
                        total += content.size();
                        while (startsWith(name, "./"))
                            name.erase(0, 2);
                        out[name] = content;
                    } else {
                        longName = content.c_str();
                    }
                } else {
                    size_t left = padded;
                    while (left > 0) {
                        const size_t n = fz_read(ctx, stream, (unsigned char*)piece.data(), std::min(left, piece.size()));
                        if (n == 0)
                            break;
                        left -= n;
                    }
                }
                have = fz_read(ctx, stream, (unsigned char*)block.data(), kBlock);
            }
        }
    }
    fz_always(ctx)
    {
        fz_drop_stream(ctx, stream);
        fz_drop_stream(ctx, file);
    }
    fz_catch(ctx) { error = fz_caught_message(ctx); }
    fz_drop_context(ctx);
    if (!error.empty())
        throw Error("cannot read the archive: " + error);
    if (pdf)
        throw Error("it is a PDF");
    if (out.empty() && !whole)
        throw Error("too large");
    return out;
}

} // namespace on::pdf
