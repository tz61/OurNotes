#pragma once

#include <fstream>
#include <string>
#include <vector>

#include "core/util.h"

// A one-page PDF (US letter) with two lines of Helvetica text. Offsets in the
// xref table are not exact; MuPDF repairs them, which is fine for tests.
inline void writeSamplePdf(const on::fs::path& path, int rotate = 0)
{
    std::string content = "BT /F1 24 Tf 72 700 Td (Hello World from OurNotes) Tj ET\n"
                          "BT /F1 24 Tf 72 660 Td (second line of text) Tj ET\n";
    std::string pdf = "%PDF-1.4\n"
                      "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                      "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 >> endobj\n"
                      "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Rotate " +
                      std::to_string(rotate) +
                      " /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >> endobj\n"
                      "4 0 obj << /Length " + std::to_string(content.size()) + " >> stream\n" + content +
                      "endstream endobj\n"
                      "5 0 obj << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> endobj\n"
                      "xref\n0 6\n0000000000 65535 f \n"
                      "trailer << /Size 6 /Root 1 0 R >>\nstartxref\n0\n%%EOF\n";
    std::ofstream(path, std::ios::binary) << pdf;
}

// A PDF of `pages` US-letter pages, each with its number as text.
inline void writeManyPagesPdf(const on::fs::path& path, int pages)
{
    std::string kids, objects;
    for (int i = 0; i < pages; ++i) {
        int page = 5 + 2 * i, content = page + 1;
        std::string text = "BT /F1 48 Tf 72 600 Td (Page " + std::to_string(i + 1) + ") Tj ET\n";
        kids += std::to_string(page) + " 0 R ";
        objects += std::to_string(page) + " 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents " +
                   std::to_string(content) + " 0 R /Resources << /Font << /F1 4 0 R >> >> >> endobj\n" +
                   std::to_string(content) + " 0 obj << /Length " + std::to_string(text.size()) + " >> stream\n" +
                   text + "endstream endobj\n";
    }
    std::string pdf = "%PDF-1.4\n"
                      "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                      "2 0 obj << /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pages) + " >> endobj\n"
                      "4 0 obj << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> endobj\n" + objects +
                      "xref\n0 1\n0000000000 65535 f \n"
                      "trailer << /Size " + std::to_string(5 + 2 * pages) + " /Root 1 0 R >>\nstartxref\n0\n%%EOF\n";
    std::ofstream(path, std::ios::binary) << pdf;
}

// A page with two pictures: a drawing on white, 72..372 wide and 100..300 from the top, with a
// green bar (100..140, 140..280) and a dark photo (220..350, 140..260) in it; and a photo of its
// own whose edges lie between the pixels (72.4..272.4, 400.3..550.3).
inline void writePicturesPdf(const on::fs::path& path)
{
    auto photo = [](int x, int y) {
        const int grain = (x * 7919 + y * 104729 + x * y * 31) % 17 - 8;
        return std::string{char(40 + x / 5 + grain), char(30 + y / 5 + grain), char(50 + (x + y) / 9 + grain)};
    };
    std::string drawing, own;
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 600; ++x)
            drawing += x >= 296 && x < 556 && y >= 80 && y < 320  ? photo(x - 296, y - 80)
                       : x >= 56 && x < 136 && y >= 80 && y < 360 ? std::string("\x10\x90\x40")
                                                                  : std::string("\xff\xff\xff");
    for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 400; ++x)
            own += photo(x, y);
    auto picture = [](int id, int wide, int high, const std::string& pixels) {
        return std::to_string(id) + " 0 obj << /Type /XObject /Subtype /Image /Width " + std::to_string(wide) + " /Height " +
               std::to_string(high) + " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Length " + std::to_string(pixels.size()) +
               " >> stream\n" + pixels + "\nendstream endobj\n";
    };
    std::string content = "q 300 0 0 200 72 492 cm /D Do Q\nq 200 0 0 150 72.4 241.7 cm /P Do Q\n";
    std::string pdf = "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                      "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 >> endobj\n"
                      "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R "
                      "/Resources << /XObject << /D 5 0 R /P 6 0 R >> >> >> endobj\n4 0 obj << /Length " +
                      std::to_string(content.size()) + " >> stream\n" + content + "endstream endobj\n" +
                      picture(5, 600, 400, drawing) + picture(6, 400, 300, own) +
                      "xref\n0 7\n0000000000 65535 f \ntrailer << /Size 7 /Root 1 0 R >>\nstartxref\n0\n%%EOF\n";
    std::ofstream(path, std::ios::binary) << pdf;
}

// A three-page PDF with links in it: on page 1, "[1]" (72..300 wide at y 700) leads to an
// entry in the right column of page 3 (x 320, 372 points from its top), set in two columns
// there; on page 2, "Back to page", in green, leads to the top of page 1.
inline void writeLinkedPdf(const on::fs::path& path)
{
    std::string one = "BT /F1 12 Tf 72 700 Td (See [1] for the details.) Tj ET\n";
    std::string two = "BT /F1 12 Tf 0 0.55 0 rg 72 700 Td (Back to page one, from here.) Tj ET\n";  // (green)
    std::string three;
    for (int i = 0; i < 4; ++i) {
        std::string y = std::to_string(410 - 14 * i);
        three += "BT /F1 12 Tf 72 " + y + " Td (Left column words, line " + std::to_string(i + 1) + ".) Tj ET\n";
        three += "BT /F1 12 Tf 330 " + y + " Td (" + std::string(i == 0 ? "[1] A. Author. The Paper." : "Journal of Tests, 2020.") +
                 ") Tj ET\n";
    }
    auto stream = [](int id, const std::string& content) {
        return std::to_string(id) + " 0 obj << /Length " + std::to_string(content.size()) + " >> stream\n" + content +
               "endstream endobj\n";
    };
    std::string pdf = "%PDF-1.4\n"
                      "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                      "2 0 obj << /Type /Pages /Kids [3 0 R 5 0 R 7 0 R] /Count 3 >> endobj\n"
                      "4 0 obj << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> endobj\n"
                      "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 9 0 R "
                      "/Resources << /Font << /F1 4 0 R >> >> /Annots [11 0 R] >> endobj\n"
                      "5 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 10 0 R "
                      "/Resources << /Font << /F1 4 0 R >> >> /Annots [12 0 R] >> endobj\n"
                      "7 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 8 0 R "
                      "/Resources << /Font << /F1 4 0 R >> >> >> endobj\n" +
                      stream(8, three) + stream(9, one) + stream(10, two) +
                      "11 0 obj << /Type /Annot /Subtype /Link /Rect [92 695 112 715] /Border [0 0 0] "
                      "/Dest [7 0 R /XYZ 320 420 null] >> endobj\n"
                      "12 0 obj << /Type /Annot /Subtype /Link /Rect [72 695 180 715] /Border [0 0 0] "
                      "/Dest [3 0 R /XYZ 0 792 null] >> endobj\n"
                      "xref\n0 1\n0000000000 65535 f \n"
                      "trailer << /Size 13 /Root 1 0 R >>\nstartxref\n0\n%%EOF\n";
    std::ofstream(path, std::ios::binary) << pdf;
}

// Pages (US letter) of lines of Helvetica, each given as: x, its top from the page's top, text.
// Links, if any: on a page, the box of a line's text from x0 to x1, to a place on another.
struct PdfTextLine {
    double x = 72, y = 0;
    std::string text;
    double size = 12;
};
struct PdfTextLink {
    int page = 0;
    double x0 = 0, x1 = 0, y = 0;
    int toPage = 0;
    double toY = 0;
};

inline void writeTextPdf(const on::fs::path& path, const std::vector<std::vector<PdfTextLine>>& pages,
                         const std::vector<PdfTextLink>& links = {})
{
    auto top = [](double y) { return std::to_string(792 - y); };
    int count = (int)pages.size(), firstLink = 10 + 2 * count;
    std::string kids, objects;
    for (int i = 0; i < count; ++i) {
        int page = 10 + 2 * i;
        std::string content, annots;
        for (auto& line : pages[i]) {
            std::string text;
            for (char c : line.text) {
                if (c == '(' || c == ')' || c == '\\')
                    text += '\\';
                text += c;
            }
            content += "BT /F1 " + std::to_string(line.size) + " Tf " + std::to_string(line.x) + " " + top(line.y + 10) + " Td (" + text + ") Tj ET\n";
        }
        for (size_t k = 0; k < links.size(); ++k)
            if (links[k].page == i)
                annots += std::to_string(firstLink + (int)k) + " 0 R ";
        kids += std::to_string(page) + " 0 R ";
        objects += std::to_string(page) + " 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents " +
                   std::to_string(page + 1) + " 0 R /Resources << /Font << /F1 3 0 R >> >> /Annots [" + annots +
                   "] >> endobj\n" + std::to_string(page + 1) + " 0 obj << /Length " + std::to_string(content.size()) +
                   " >> stream\n" + content + "endstream endobj\n";
    }
    for (size_t k = 0; k < links.size(); ++k) {
        auto& l = links[k];
        objects += std::to_string(firstLink + (int)k) + " 0 obj << /Type /Annot /Subtype /Link /Rect [" +
                   std::to_string(l.x0) + " " + top(l.y + 14) + " " + std::to_string(l.x1) + " " + top(l.y) +
                   "] /Border [0 0 0] /Dest [" + std::to_string(10 + 2 * l.toPage) + " 0 R /XYZ 0 " + top(l.toY) +
                   " null] >> endobj\n";
    }
    std::string pdf = "%PDF-1.4\n"
                      "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                      "2 0 obj << /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(count) + " >> endobj\n"
                      "3 0 obj << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> endobj\n" + objects +
                      "xref\n0 1\n0000000000 65535 f \n"
                      "trailer << /Size " + std::to_string(firstLink + (int)links.size()) +
                      " /Root 1 0 R >>\nstartxref\n0\n%%EOF\n";
    std::ofstream(path, std::ios::binary) << pdf;
}

// A paper of three pages, the first in two columns, with what is not read aloud (heads, page
// numbers, citations, an address), a word broken at a line's end, a caption and a sentence that goes
// on over the page's end.
inline void writePaperPdf(const on::fs::path& path)
{
    const double left = 72, right = 320, s = 10;
    writeTextPdf(path, {{{72, 36, "Journal of Tests, Volume 3", 8},
                         {150, 70, "A Paper to Be Read Aloud", 17},
                         {left, 130, "1 Introduction", 12},
                         {left, 150, "Papers can be read aloud [12, 13]. Each spo-", s},
                         {left, 162, "ken word is marked where it stands on this", s},
                         {left, 174, "page (Smith et al., 2020), while it is heard.", s},
                         {left, 186, "All the text of a column is read before that", s},
                         {left, 198, "of the next one, which goes on up there.", s},
                         {right, 130, "The second column comes after the first, as", s},
                         {right, 142, "one reads it; see https://example.org/a/b.html", s},
                         {right, 154, "for more. Its last sentence is not yet at its", s},
                         {right, 166, "end here, since it goes on and on over to the", s},
                         {303, 750, "1", 9}},
                        {{72, 36, "Journal of Tests, Volume 3", 8},
                         {left, 100, "Figure 1: What a caption says is read after the sentence it is in the middle of.", 8},
                         {left, 130, "next page of this paper, where it ends at last. Then comes another one which says that x = 5 here.", s},
                         {left, 142, "The last words of the second page are these.", s},
                         {303, 750, "2", 9}},
                        {{72, 36, "Journal of Tests, Volume 3", 8},
                         {left, 100, "2 Conclusion", 12},
                         {left, 130, "This is the end of a very short paper, in one sentence that is as long as others.", s},
                         {303, 750, "3", 9}}});
}

// Two pages, a sentence broken between them: page 1 ends "... However, the" (then its number),
// page 2 begins with a figure's caption, long, and then "resulting representations are
// typically lower".
inline void writeBrokenSentencePdf(const on::fs::path& path)
{
    std::string one = "BT /F1 11 Tf 72 700 Td (The approaches learn from views of an image.) Tj ET\n"
                      "BT /F1 11 Tf 72 686 Td (They need no augmentations. However, the) Tj ET\n"
                      "BT /F1 9 Tf 300 60 Td (1) Tj ET\n";
    std::string two;
    for (int i = 0; i < 8; ++i)  // (some 600 letters of caption)
        two += "BT /F1 9 Tf 72 " + std::to_string(740 - 11 * i) +
               " Td (Figure 2. Common architectures for self-supervised learning, line " + std::to_string(i + 1) +
               ".) Tj ET\n";
    two += "BT /F1 11 Tf 72 620 Td (resulting representations are typically lower in level.) Tj ET\n";
    auto stream = [](int id, const std::string& content) {
        return std::to_string(id) + " 0 obj << /Length " + std::to_string(content.size()) + " >> stream\n" + content +
               "endstream endobj\n";
    };
    std::string pdf = "%PDF-1.4\n"
                      "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                      "2 0 obj << /Type /Pages /Kids [3 0 R 5 0 R] /Count 2 >> endobj\n"
                      "4 0 obj << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> endobj\n"
                      "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 6 0 R "
                      "/Resources << /Font << /F1 4 0 R >> >> >> endobj\n"
                      "5 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 7 0 R "
                      "/Resources << /Font << /F1 4 0 R >> >> >> endobj\n" +
                      stream(6, one) + stream(7, two) +
                      "xref\n0 1\n0000000000 65535 f \n"
                      "trailer << /Size 8 /Root 1 0 R >>\nstartxref\n0\n%%EOF\n";
    std::ofstream(path, std::ios::binary) << pdf;
}

// A one-page PDF with a line of text and a red 2x2 image drawn as a 100x100 pt
// square with its lower-left corner at (72, 500). With `clipped`, only the left half
// of the image is visible.
inline void writeImagePdf(const on::fs::path& path, bool clipped = false)
{
    std::string content = "BT /F1 24 Tf 72 700 Td (Text above a picture) Tj ET\n";
    content += clipped ? "q 72 500 50 100 re W n q 100 0 0 100 72 500 cm /Im1 Do Q Q\n" : "q 100 0 0 100 72 500 cm /Im1 Do Q\n";
    std::string pixels;
    for (int i = 0; i < 4; ++i)
        pixels += std::string("\xff\x00\x00", 3);
    std::string pdf = "%PDF-1.4\n"
                      "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                      "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 >> endobj\n"
                      "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R "
                      "/Resources << /Font << /F1 5 0 R >> /XObject << /Im1 6 0 R >> >> >> endobj\n"
                      "4 0 obj << /Length " + std::to_string(content.size()) + " >> stream\n" + content +
                      "endstream endobj\n"
                      "5 0 obj << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> endobj\n"
                      "6 0 obj << /Type /XObject /Subtype /Image /Width 2 /Height 2 /ColorSpace /DeviceRGB "
                      "/BitsPerComponent 8 /Length 12 >> stream\n" + pixels +
                      "\nendstream endobj\n"
                      "xref\n0 7\n0000000000 65535 f \n"
                      "trailer << /Size 7 /Root 1 0 R >>\nstartxref\n0\n%%EOF\n";
    std::ofstream(path, std::ios::binary) << pdf;
}
