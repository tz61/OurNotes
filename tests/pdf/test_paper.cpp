#include <doctest.h>

#include <fstream>

#include "../core/test_helpers.h"
#include "pdf/packed_text.h"
#include "pdf/paper.h"
#include "sample_pdf.h"

using namespace on;
using namespace on::pdf;

namespace {

std::vector<PdfTextLine> words(double y, int lines, const std::string& about)
{
    std::vector<PdfTextLine> out;
    for (int i = 0; i < lines; ++i)
        out.push_back({72, y + 14 * i, "This is a line of the text about " + about + " that goes on to the end of it here"});
    return out;
}

std::vector<PdfTextLine> page(std::vector<std::vector<PdfTextLine>> parts)
{
    std::vector<PdfTextLine> out;
    for (auto& p : parts)
        out.insert(out.end(), p.begin(), p.end());
    return out;
}

} // namespace

TEST_CASE("a paper's sections, references and what comes after them, from its text")
{
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    std::vector<PdfTextLine> entries;
    for (int i = 0; i < 8; ++i)
        entries.push_back({72, 330.0 + 14 * i, "[" + std::to_string(i + 1) + "] A. Author and B. Author. A paper. In Proceedings of it, 202" + std::to_string(i % 10) + "."});
    writeTextPdf(file, {page({{{72, 80, "1 INTRODUCTION"}}, words(110, 8, "one"), {{72, 260, "2 METHOD"}}, words(290, 4, "two"), {{72, 380, "2.1 Data"}}, words(410, 4, "data")}),
                        page({{{72, 80, "2.2 Training"}}, words(110, 8, "training"), {{72, 300, "REFERENCES"}}, entries, {{72, 480, "A APPENDIX DETAILS"}}, words(510, 6, "more")})});
    auto doc = Document::open(file);
    auto o = paperOutline(*doc);
    CHECK_FALSE(o.fromFile);
    std::vector<std::string> names;
    for (auto& s : o.sections)
        names.push_back(s.number + "|" + s.title + "|" + std::to_string(s.level) + "|" + std::to_string(s.page));
    CHECK(names == std::vector<std::string>{"1|INTRODUCTION|1|0", "2|METHOD|1|0", "2.1|Data|2|0", "2.2|Training|2|1", "|REFERENCES|1|1", "A|APPENDIX DETAILS|1|1"});
    CHECK(o.figures.empty());
    auto refs = referenceSections(*doc);
    REQUIRE(refs.size() == 1);
    CHECK(refs[0].page == 1);
    CHECK(refs[0].endPage == 1);
    auto& text = doc->text(1);
    int in = 0;
    for (int l = 0; l < (int)text.lines.size(); ++l)
        in += refs[0].has(1, l);
    CHECK(in == 9);  // the heading and the eight
}

TEST_CASE("text files in an archive: tar, gzipped, or one file; a PDF is none")
{
    TempDir tmp;
    auto tar = [](std::vector<std::pair<std::string, std::string>> files) {
        std::string out;
        for (auto& [name, text] : files) {
            std::string h(512, '\0');
            h.replace(0, name.size(), name);
            char size[13], sum[9];
            std::snprintf(size, sizeof size, "%011o", (unsigned)text.size());
            h.replace(124, 11, size);
            h.replace(148, 8, 8, ' ');
            h[156] = '0';
            h.replace(257, 5, "ustar");
            unsigned total = 0;
            for (char c : h)
                total += (unsigned char)c;
            std::snprintf(sum, sizeof sum, "%06o", total);
            h.replace(148, 6, sum);
            h[154] = '\0';
            out += h + text + std::string((512 - text.size() % 512) % 512, '\0');
        }
        return out + std::string(1024, '\0');
    };
    // (gzip with nothing compressed in it: blocks as they are)
    auto gzip = [](const std::string& s) {
        std::string out("\x1f\x8b\x08\0\0\0\0\0\0\x03", 10);
        for (size_t at = 0; at < s.size(); at += 60000) {
            auto n = std::min<size_t>(60000, s.size() - at);
            out += at + n >= s.size() ? '\1' : '\0';
            out += char(n & 255);
            out += char(n >> 8);
            out += char(~n & 255);
            out += char((~n >> 8) & 255);
            out += s.substr(at, n);
        }
        uint32_t crc = 0xffffffff;
        for (unsigned char c : s) {
            crc ^= c;
            for (int k = 0; k < 8; ++k)
                crc = crc >> 1 ^ (crc & 1 ? 0xedb88320u : 0);
        }
        crc = ~crc;
        for (uint32_t v : {crc, (uint32_t)s.size()})
            for (int k = 0; k < 4; ++k)
                out += char(v >> (8 * k) & 255);
        return out;
    };
    auto read = [&](const std::string& bytes, size_t most = 1 << 20) {
        auto file = tmp.path / "archive";
        std::ofstream(file, std::ios::binary) << bytes;
        return packedTexts(file, {".tex"}, most);
    };
    const auto archive = tar({{"./main.tex", "\\documentclass{a}"}, {"figure.pdf", std::string(200000, 'x')}, {"parts/One.TEX", std::string(1000, 'y')}, {"empty.tex", ""}});
    for (auto& bytes : {archive, gzip(archive)}) {
        auto files = read(bytes);
        REQUIRE(files.size() == 3);
        CHECK(files["main.tex"] == "\\documentclass{a}");
        CHECK(files["parts/One.TEX"].size() == 1000);
    }
    CHECK(read(gzip("\\documentclass{article}"))["main.tex"] == "\\documentclass{article}");
    CHECK(read(archive, 100).size() == 2);  // (the one too large left out)
    CHECK_THROWS_WITH(read("%PDF-1.5 ..."), "it is a PDF");
    CHECK_THROWS_WITH(read(gzip("%PDF-1.5 ...")), "it is a PDF");
    CHECK(read(archive.substr(0, 700)).size() >= 1);        // cut off: what there is
    CHECK_NOTHROW(read(archive.substr(0, 400)));
}
