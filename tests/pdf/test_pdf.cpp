#include <utility>
#include <doctest.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <vector>
#include <thread>
#include <atomic>

#include "../core/test_helpers.h"
#include "pdf/document.h"
#include "pdf/spoken_text.h"

using namespace on;
using namespace on::pdf;

#include "sample_pdf.h"

TEST_CASE("open, text, hit testing, search")
{
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    auto doc = Document::open(file);
    REQUIRE(doc->pageCount() == 1);
    CHECK(doc->isPdf());
    auto size = doc->pageSize(0);
    CHECK(size.width == doctest::Approx(612));
    CHECK(size.height == doctest::Approx(792));
    CHECK(doc->pageLabel(0) == "1");

    auto& text = doc->text(0);
    CHECK(text.lines.size() == 2);
    CHECK(text.utf8() == "Hello World from OurNotes\nsecond line of text");

    // "Hello" baseline is at y=700 in PDF space → ~92 in page space
    auto hit = text.hitTest({80, 85});
    REQUIRE(hit >= 0);
    auto word = text.wordAt(hit);
    CHECK(text.textOf(word.first, word.second) == "Hello");
    auto rects = text.rectsOf(0, (int)text.chars.size() - 1);
    CHECK(rects.size() == 2);
    CHECK(text.textOf(0, (int)text.chars.size() - 1) == "Hello World from OurNotes second line of text");

    auto hits = doc->search(0, "line of");
    REQUIRE(hits.size() == 1);
    CHECK(hits[0][0].y0 > 100);  // second line: baseline at 132, 24pt font
    // in any case, or as written
    CHECK(doc->search(0, "hello world").size() == 1);
    CHECK(doc->search(0, "hello world", 512, true).empty());
    CHECK(doc->search(0, "Hello World", 512, true).size() == 1);

    auto img = doc->render(0, 0.5f);
    CHECK(img.width == 306);
    CHECK(img.height == 396);
    CHECK(img.pixels.size() == (size_t)img.stride * img.height);
}

TEST_CASE("coordinate conversion handles rotation")
{
    TempDir tmp;
    auto file = tmp.path / "rot.pdf";
    writeSamplePdf(file, 90);
    auto doc = Document::open(file);
    auto size = doc->pageSize(0);
    CHECK(size.width == doctest::Approx(792));
    Point pdfPt{72, 700};
    auto pagePt = doc->pdfToPage(0, pdfPt);
    auto back = doc->pageToPdf(0, pagePt);
    CHECK(back.x == doctest::Approx(72));
    CHECK(back.y == doctest::Approx(700));
}

TEST_CASE("export annotations and read them back")
{
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    auto doc = Document::open(file);
    auto& text = doc->text(0);
    auto rect = text.rectsOf(0, 4)[0];  // "Hello"
    auto pdfRect = doc->pageToPdf(0, rect);
    Json highlight{{"annotationType", "highlight"},
                   {"annotationColor", "#ff6666"},
                   {"annotationComment", "greeting"},
                   {"annotationPosition",
                    {{"pageIndex", 0}, {"rects", Json::array({{pdfRect.x0, pdfRect.y0, pdfRect.x1, pdfRect.y1}})}}}};
    Json ink{{"annotationType", "ink"},
             {"annotationColor", "#2ea8e5"},
             {"annotationPosition",
              {{"pageIndex", 0}, {"width", 3}, {"paths", Json::array({Json::array({100, 100, 150, 150, 200, 120})})}}}};
    auto out = tmp.path / "annotated.pdf";
    doc->exportWithAnnotations(out, {highlight, ink});

    auto reread = Document::open(out);
    auto anns = reread->embeddedAnnotations();
    REQUIRE(anns.size() == 2);
    CHECK(anns[0]["annotationType"] == "highlight");
    CHECK(anns[0]["annotationColor"] == "#ff6666");
    CHECK(anns[0]["annotationComment"] == "greeting");
    CHECK(anns[0]["annotationText"] == "Hello");
    auto r = anns[0]["annotationPosition"]["rects"][0];
    CHECK(r[0].get<float>() == doctest::Approx(pdfRect.x0).epsilon(0.01));
    CHECK(anns[1]["annotationType"] == "ink");
    CHECK(anns[1]["annotationPosition"]["paths"][0].size() == 6);
    // annotations are not part of render() output: the page stays identical
    auto a = doc->render(0, 0.25f), b = reread->render(0, 0.25f);
    REQUIRE(a.pixels.size() == b.pixels.size());
    size_t differing = 0;
    int maxDiff = 0;
    for (size_t i = 0; i < a.pixels.size(); ++i)
        if (a.pixels[i] != b.pixels[i]) {
            ++differing;
            maxDiff = std::max(maxDiff, std::abs(a.pixels[i] - b.pixels[i]));
        }
    MESSAGE("differing bytes: " << differing << " max diff " << maxDiff);
    CHECK(maxDiff <= 8);
}

TEST_CASE("lines are exported and drawn as thick as they are")
{
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    auto doc = Document::open(file);
    auto words = doc->pageToPdf(0, doc->text(0).rectsOf(0, 10)[0]);  // "Hello World"
    // the red in a column of the page, in points: at x, from one y to the other
    auto thick = [&](const fs::path& png, float x, float from, float to) {
        auto image = Document::open(png)->render(0, 4);  // (a picture's page is as large as its resolution says)
        const double k = image.width / 612.0;
        double n = 0;
        for (int y = int(from * k); y < int(to * k); ++y) {
            auto* p = &image.pixels[y * image.stride + int(x * k) * 3];
            n += (p[0] - std::min(p[1], p[2])) / 255.0;
        }
        return n / k;
    };
    double area[3], under[3], usual[2];
    int i = 0;
    for (int width : {1, 2, 4, 0}) {  // (0: not said)
        auto position = [&](const Rect& r) {
            Json pos{{"pageIndex", 0}, {"rects", Json::array({{r.x0, r.y0, r.x1, r.y1}})}};
            if (width)
                pos["width"] = width;
            return pos;
        };
        std::vector<Json> all{Json{{"annotationType", "image"}, {"annotationColor", "#ff0000"}, {"annotationPosition", position({100, 500, 200, 600})}},
                              Json{{"annotationType", "underline"}, {"annotationColor", "#ff0000"}, {"annotationPosition", position(words)}}};
        auto out = tmp.path / "out.pdf", png = tmp.path / "out.png";
        doc->exportWithAnnotations(out, all);
        auto exported = Document::open(out);
        CHECK(exported->embeddedAnnotations().size() == 2);
        exported->renderPng(0, 4, {}, {}, true, png);
        const double a = thick(png, 150, 186, 198), u = thick(png, 103, 86, 106);
        (width ? area[i] : usual[0]) = a;
        (width ? under[i] : usual[1]) = u;
        ++i;
    }
    CHECK(under[1] > 0.8);
    CHECK(area[0] == doctest::Approx(1).epsilon(0.1));
    CHECK(area[1] == doctest::Approx(2).epsilon(0.1));
    CHECK(area[2] == doctest::Approx(4).epsilon(0.1));
    CHECK(under[0] == doctest::Approx(under[1] / 2).epsilon(0.15));
    CHECK(under[2] == doctest::Approx(under[1] * 2).epsilon(0.15));
    CHECK(usual[0] == doctest::Approx(area[1]));
    CHECK(usual[1] == doctest::Approx(under[1]));
}

TEST_CASE("sort index format")
{
    CHECK(sortIndex(3, 904, 257.8f) == "00003|000904|00257");
}

TEST_CASE("image areas of a page, within their clipping")
{
    TempDir tmp;
    auto file = tmp.path / "image.pdf";
    writeImagePdf(file);
    auto doc = Document::open(file);
    auto rects = doc->imageRects(0);
    REQUIRE(rects.size() == 1);
    // page space: top-left origin, so PDF y 500..600 is 192..292
    CHECK(rects[0].x0 == doctest::Approx(72).epsilon(0.01));
    CHECK(rects[0].x1 == doctest::Approx(172).epsilon(0.01));
    CHECK(rects[0].y0 == doctest::Approx(192).epsilon(0.01));
    CHECK(rects[0].y1 == doctest::Approx(292).epsilon(0.01));

    writeImagePdf(file, true);
    auto clipped = Document::open(file);
    rects = clipped->imageRects(0);
    REQUIRE(rects.size() == 1);
    CHECK(rects[0].x1 == doctest::Approx(122).epsilon(0.01));

    TempDir tmp2;
    writeSamplePdf(tmp2.path / "text.pdf");
    CHECK(Document::open(tmp2.path / "text.pdf")->imageRects(0).empty());
}

TEST_CASE("the word near a point: on it, close to it, beside a space or a comma; none far away")
{
    TempDir tmp;
    auto file = tmp.path / "words.pdf";
    writeTextPdf(file, {{{72, 100, "One two, three"}, {72, 114, "four five six"}}});
    auto doc = Document::open(file);
    auto& text = doc->text(0);
    auto wordAtPoint = [&](float x, float y) {
        auto [a, b] = text.wordNear({x, y});
        return a < 0 ? std::string("(none)") : text.textOf(a, b);
    };
    auto boxOf = [&](int i) { return text.chars[i].box; };
    auto middle = [&](const Rect& r) { return Point{(r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2}; };
    auto one = middle(boxOf(1));
    CHECK(wordAtPoint(one.x, one.y) == "One");
    // just above and under the letters, and by the end of a line
    CHECK(wordAtPoint(one.x, boxOf(1).y0 - 3) == "One");
    auto six = boxOf((int)text.chars.size() - 1);
    CHECK(wordAtPoint(six.x1 + 3, (six.y0 + six.y1) / 2) == "six");
    // a space: the word on that side
    auto space = boxOf(3);
    CHECK(wordAtPoint(space.x0 + 0.2f, (space.y0 + space.y1) / 2) == "One");
    CHECK(wordAtPoint(space.x1 - 0.2f, (space.y0 + space.y1) / 2) == "two");
    // a comma too
    auto comma = boxOf(7);
    CHECK(text.chars[7].c == ',');
    CHECK(wordAtPoint(comma.x0 + 0.2f, (comma.y0 + comma.y1) / 2) == "two");
    // far off: none
    CHECK(wordAtPoint(300, 100) == "(none)");
    CHECK(wordAtPoint(one.x, boxOf(1).y0 - 30) == "(none)");
    CHECK(wordAtPoint(one.x, text.lines[1].box.y1 + 30) == "(none)");
}

namespace {

// A page's links as text: what each one's box holds, and where it leads
std::vector<std::string> linksOf(Document& doc, int page)
{
    std::vector<std::string> out;
    auto& text = doc.text(page);
    for (auto& link : doc.links(page)) {
        std::string letters;
        for (auto& c : text.chars) {
            Point middle{(c.box.x0 + c.box.x1) / 2, (c.box.y0 + c.box.y1) / 2};
            if (link.rect.contains(middle) && c.c < 128)
                letters += (char)c.c;
        }
        out.push_back(letters + " p" + std::to_string(link.page + 1) + " y" + std::to_string((int)std::lround(link.y)));
    }
    return out;
}

using Lines = std::vector<std::string>;

} // namespace

TEST_CASE("citations a PDF does not link are links to their entries in its list of references")
{
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    std::vector<PdfTextLine> references = {{72, 100, "R EFERENCES"},
                                           {72, 120, "[1] A. Author. The first paper."},
                                           {72, 134, "Journal of Tests, 2020."},
                                           {72, 160, "[2] B. Author. The second paper."},
                                           {330, 100, "[3] C. Author. The third paper."}};  // (the next column)
    SUBCASE("each number, with its brackets, leads to its entry; in any order, by ranges; not values")
    {
        writeTextPdf(file, {{{72, 100, "As shown in [2], [3], and in [3, 1] and [1\xB1" "3] and [2;3] too."},
                             {72, 120, "HOVER[2] and search[3, 2, 1]."}},
                            references,
                            {{72, 100, "As in [2], with the appendix."}}});
        auto doc = Document::open(file);
        REQUIRE(doc->links(0).size() == 12);
        auto links = linksOf(*doc, 0);
        auto entry1 = doc->text(1).lines[1].box.y0, entry3 = doc->text(1).lines[4].box.y0;
        CHECK(links[0].rfind("[2] p2 y", 0) == 0);
        CHECK(links[1].rfind("[3] p2 y", 0) == 0);
        CHECK(links[2].rfind("[3 p2 y", 0) == 0);
        CHECK(links[3].rfind("1] p2 y" + std::to_string((int)std::lround(entry1)), 0) == 0);
        CHECK(links[4].rfind("[1 p2", 0) == 0);  // (a range: its two ends)
        CHECK(links[5].rfind("3] p2", 0) == 0);
        CHECK(links[6].rfind("[2 p2", 0) == 0);
        CHECK(links[7].rfind("3] p2", 0) == 0);
        CHECK(links[8].rfind("[2] p2", 0) == 0);  // (right after a word)
        CHECK(links[9].rfind("[3 p2", 0) == 0);
        // where it leads: the entry's line, there in its column
        auto link = doc->links(0)[1];
        CHECK(link.page == 1);
        CHECK(link.x == doctest::Approx(330).epsilon(0.02));
        CHECK(link.y == doctest::Approx(entry3));
        CHECK(link.uri == "#citation=3");
        CHECK(doc->links(1).empty());  // the entries themselves: no links
        CHECK(linksOf(*doc, 2) == Lines{"[2] p2 y" + std::to_string((int)std::lround(doc->text(1).lines[3].box.y0))});
    }
    SUBCASE("written like citations: no links")
    {
        writeTextPdf(file, {{{72, 100, "Not x[1], ab[2], Table[1, 3], 2[1], [1]x, [0, 1], [0.5, 1], [1, a]."},
                             {72, 120, "Nor [2, 2], [9], [1, 9], [3\xB1" "1], = [1, 2], [1, 2][1, 3], [1, 2],[2, 3]."},
                             {72, 140, "[1, 3]"}},  // (a table's cell)
                            references});
        auto doc = Document::open(file);
        CHECK(linksOf(*doc, 0).empty());
    }
    SUBCASE("what the file links stays as it is, only the rest is added")
    {
        std::string line = "See [1] and [2] here.";
        writeTextPdf(file, {{{72, 100, line}}, references}, {{0, 90, 112, 100, 1, 300}});
        auto doc = Document::open(file);
        auto links = doc->links(0);
        REQUIRE(links.size() == 2);
        CHECK(links[0].y == doctest::Approx(300));  // (the file's, where the file says)
        CHECK(links[0].uri.rfind("#citation=", 0) != 0);
        CHECK(links[1].uri == "#citation=2");
    }
    SUBCASE("no list of references: no links")
    {
        writeTextPdf(file, {{{72, 100, "See [1] and [2], in the range [1, 2]."}}, {{72, 100, "The end."}}});
        auto doc = Document::open(file);
        CHECK(doc->links(0).empty());
        // nor a line or two beginning so
        writeTextPdf(file, {{{72, 100, "See [1] and [2]."}, {72, 120, "[1] one."}, {72, 140, "[2] two."}}});
        CHECK(Document::open(file)->links(0).empty());
    }
    SUBCASE("an entry that did not come out of the text: the others are found, it has no link")
    {
        writeTextPdf(file, {{{72, 100, "See [2] and [3], [2, 3]."}},
                            {{72, 100, "[1] one."}, {72, 120, "[3] three."}, {72, 140, "[4] four."}}});
        auto doc = Document::open(file);
        CHECK(linksOf(*doc, 0).size() == 2);
        CHECK(linksOf(*doc, 0)[0].rfind("[3] p2", 0) == 0);
        CHECK(linksOf(*doc, 0)[1].rfind("3] p2", 0) == 0);
    }
    SUBCASE("references written \"12.\": only those under the heading, not numbered steps or sections")
    {
        writeTextPdf(file, {{{72, 100, "1. Introduction"},
                             {72, 120, "2. Our method"},
                             {72, 140, "3. Results"},
                             {72, 160, "As in [2]."}},
                            {{72, 100, "References"},
                             {72, 120, "1. A. Author."},
                             {72, 140, "2. B. Author."},
                             {72, 160, "3. C. Author."}},
                            {{72, 100, "1. One."},
                             {72, 120, "2. Two."},
                             {72, 140, "3. Three."},
                             {72, 160, "As in [3]."}}});
        auto doc = Document::open(file);
        auto y2 = doc->text(1).lines[2].box.y0, y3 = doc->text(1).lines[3].box.y0;
        CHECK(linksOf(*doc, 0) == Lines{"[2] p2 y" + std::to_string((int)std::lround(y2))});
        CHECK(doc->links(1).empty());
        CHECK(linksOf(*doc, 2) == Lines{"[3] p2 y" + std::to_string((int)std::lround(y3))});
        // the same, without the heading: steps
        writeTextPdf(file, {{{72, 100, "1. One."}, {72, 120, "2. Two."}, {72, 140, "3. Three."}, {72, 160, "As in [2]."}}});
        CHECK(Document::open(file)->links(0).empty());
    }
    SUBCASE("several lists: the one after the citation (a chapter's); a few numbered lines are none")
    {
        std::vector<PdfTextLine> list;
        for (int i = 1; i <= 6; ++i)
            list.push_back({72, 100.0 + 20 * i, "[" + std::to_string(i) + "] An author, a paper."});
        writeTextPdf(file, {{{72, 100, "As in [2]."}}, list, {{72, 100, "As in [2]."}}, list, {{72, 100, "As in [2]."}}});
        auto doc = Document::open(file);
        CHECK(doc->links(0)[0].page == 1);
        CHECK(doc->links(2)[0].page == 3);
        CHECK(doc->links(4)[0].page == 3);  // (after them all: the last one)

        std::vector<PdfTextLine> many;
        for (int i = 1; i <= 16; ++i)
            many.push_back({72, 40.0 + 20 * i, "[" + std::to_string(i) + "] An author, a paper."});
        writeTextPdf(file, {{{72, 100, "As in [2]."}, {72, 120, "[1] a step"}, {72, 140, "[2] a step"}, {72, 160, "[3] a step"}},
                            many});
        CHECK(Document::open(file)->links(0)[0].page == 1);
    }
    SUBCASE("a citation on the page of the list: before it, and after it")
    {
        writeTextPdf(file, {{{72, 100, "Before it, as in [2]."},
                             {72, 120, "[1] one."},
                             {72, 140, "[2] two."},
                             {72, 160, "[3] three."},
                             {72, 180, "After it, as in [1]."}}});
        auto doc = Document::open(file);
        REQUIRE(linksOf(*doc, 0).size() == 2);
        CHECK(linksOf(*doc, 0)[0].rfind("[2] p1", 0) == 0);
        CHECK(linksOf(*doc, 0)[1].rfind("[1] p1", 0) == 0);
    }
}

TEST_CASE("documents can be used on several threads at once")
{
    // HTML layout shapes text with HarfBuzz, whose allocator context MuPDF keeps for the
    // whole process; without shared locks, threads clear it under each other and crash
    TempDir tmp;
    auto file = tmp.path / "page.xhtml";
    std::string body;
    for (int i = 0; i < 200; ++i)
        body += "<p>Paragraph " + std::to_string(i) + " with some text to shape and lay out, "
                "including ligatures ffi fl and numbers 12345.</p>\n";
    std::ofstream(file) << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                           "<html xmlns=\"http://www.w3.org/1999/xhtml\"><body>"
                        << body << "</body></html>\n";
    std::atomic<int> finished{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            for (int i = 0; i < 15; ++i) {
                auto doc = Document::open(file);
                doc->fullText(2);
                doc->render(0, 0.5f);
            }
            ++finished;
        });
    for (auto& t : threads)
        t.join();
    CHECK(finished == 4);
}

TEST_CASE("text boxes: every Chinese character is drawn, simplified, traditional or among kana")
{
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    auto doc = Document::open(file);
    // how many pixels a text box alone draws
    auto inked = [&](const std::string& text) {
        Json box{{"annotationType", "text"},
                 {"annotationColor", "#000000"},
                 {"annotationComment", text},
                 {"annotationPosition",
                  {{"pageIndex", 0}, {"fontSize", 20}, {"rects", Json::array({{72, 300, 540, 340}})}}}};
        auto out = tmp.path / "box.pdf";
        auto png = tmp.path / "box.png";
        doc->renderPng(0, 1, {}, {box}, false, png);
        auto image = Document::open(png)->render(0, 1);
        size_t dark = 0;
        for (size_t i = 0; i + 2 < image.pixels.size(); i += 3)
            dark += image.pixels[i] < 128;
        return dark;
    };
    // (the Japanese font, taken for all before, has no 读, 电 or 节)
    for (auto* c : {"读", "电", "节", "关", "讀", "電", "節", "読", "の", "한"}) {
        INFO(c);
        CHECK(inked(c) > 20);
    }
    // in a sentence each adds its ink, whichever the others are
    CHECK(inked("psi 是imu读出来的pelvis, 不是yaw电机关节角") > inked("psi 是imu出来的pelvis, 不是yaw机关角") + 60);
    CHECK(inked("これは読む本") > inked("これはむ本") + 20);
    CHECK(inked("讀書筆記") > inked("書筆記") + 20);
}

TEST_CASE("a picture on a page is drawn and exported whole, in its place, upright on a turned page too")
{
    TempDir tmp;
    // 40 x 20: its top left quarter red, the rest blue
    auto picture = tmp.path / "picture.ppm";
    {
        std::ofstream out(picture, std::ios::binary);
        out << "P6\n40 20\n255\n";
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 40; ++x)
                out.write(x < 20 && y < 10 ? "\xff\0\0" : "\0\0\xff", 3);
    }
    for (int turned : {0, 90, 180, 270}) {
        CAPTURE(turned);
        auto file = tmp.path / ("page" + std::to_string(turned) + ".pdf");
        writeSamplePdf(file, turned);
        auto doc = Document::open(file);
        // a box 200 x 200, for a picture twice as wide as tall: 200 x 100 in its middle
        auto r = doc->pageToPdf(0, Rect{300, 300, 500, 500});
        Json a{{"annotationType", "image"},
               {"annotationPictureFile", pathString(picture)},
               {"annotationPosition", {{"pageIndex", 0}, {"rects", Json::array({{r.x0, r.y0, r.x1, r.y1}})}}}};
        auto check = [&](Document& of, const std::vector<Json>& annotations, const char* name) {
            CAPTURE(name);
            auto png = tmp.path / (std::string(name) + std::to_string(turned) + ".png");
            of.renderPng(0, 1, {}, annotations, true, png);
            auto shown = Document::open(png);
            auto size = shown->pageSize(0);
            auto page = of.pageSize(0);
            auto image = shown->render(0, page.width / size.width);
            auto at = [&](int x, int y) {
                auto* p = image.pixels.data() + y * image.stride + x * 3;
                return std::string(p[0] > 200 && p[1] < 60 && p[2] < 60   ? "red"
                                   : p[2] > 200 && p[0] < 60 && p[1] < 60 ? "blue"
                                   : p[0] > 200 && p[1] > 200             ? "white"
                                                                          : "other");
            };
            CHECK(at(350, 375) == "red");
            CHECK(at(450, 375) == "blue");
            CHECK(at(350, 425) == "blue");
            CHECK(at(450, 425) == "blue");
            CHECK(at(310, 340) == "white");
            CHECK(at(490, 460) == "white");
        };
        check(*doc, {a}, "drawn");
        auto out = tmp.path / ("out" + std::to_string(turned) + ".pdf");
        doc->exportWithAnnotations(out, {a});
        auto exported = Document::open(out);
        check(*exported, {}, "exported");
    }
    // a picture that is not there: its place, as an area
    auto file = tmp.path / "page0.pdf";
    auto doc = Document::open(file);
    auto out = tmp.path / "missing.pdf";
    doc->exportWithAnnotations(out, {Json{{"annotationType", "image"},
                                          {"annotationPictureFile", pathString(tmp.path / "none.png")},
                                          {"annotationPosition",
                                           {{"pageIndex", 0}, {"rects", Json::array({{300, 300, 400, 400}})}}}}});
    auto anns = Document::open(out)->embeddedAnnotations();
    REQUIRE(anns.size() == 1);
    CHECK(anns[0]["annotationType"] == "image");
}

TEST_CASE("a page drawn in parts by several threads at once is the page as it is drawn whole")
{
    TempDir tmp;
    auto file = tmp.path / "pictures.pdf";
    writePicturesPdf(file);
    auto doc = pdf::Document::open(file);
    const float scale = 5;
    const auto whole = doc->render(0, scale);
    REQUIRE(doc->prepareParts(0));
    constexpr int kThreads = 6, kRounds = 4;
    std::atomic<int> other{0}, failed{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
        threads.emplace_back([&, t] {
            for (int round = 0; round < kRounds; ++round)
                try {
                    const int from = whole.height * t / kThreads, to = whole.height * (t + 1) / kThreads;
                    const auto part = std::as_const(*doc).renderPrepared(0, scale, 0, from, whole.width, to);
                    if (part.width != whole.width || part.height != to - from) {
                        ++failed;
                        continue;
                    }
                    for (int y = 0; y < part.height; ++y) {
                        auto *a = part.pixels.data() + size_t(y) * part.stride, *b = whole.pixels.data() + size_t(from + y) * whole.stride;
                        for (int x = 0; x < part.width * 3; ++x)  // (a picture is laid on the pixels a little otherwise)
                            other += std::abs(a[x] - b[x]) > 24;
                    }
                } catch (const std::exception&) {
                    ++failed;
                }
        });
    for (auto& t : threads)
        t.join();
    CHECK(failed == 0);
    CHECK(other < whole.width * whole.height * 3 * kRounds / 200);
    CHECK_THROWS(doc->renderPrepared(1, scale, 0, 0, 10, 10));  // (not prepared)
}

namespace {
std::vector<std::string> spokenSentences(const pdf::SpokenPage& page)
{
    std::vector<std::string> out(1);
    for (auto& w : page.words) {
        out.back() += (out.back().empty() || w.joined ? "" : " ") + w.text;
        if (w.ends)
            out.emplace_back();
    }
    if (out.back().empty())
        out.pop_back();
    return out;
}
} // namespace

TEST_CASE("read aloud: the words of a paper in reading order, without what is not read")
{
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writePaperPdf(file);
    auto doc = pdf::Document::open(file);
    auto one = pdf::spokenPage(*doc, 0);
    CHECK(spokenSentences(one) ==
          std::vector<std::string>{"A Paper to Be Read Aloud", "1 Introduction", "Papers can be read aloud.",
                                   "Each spoken word is marked where it stands on this page, while it is heard.",
                                   "All the text of a column is read before that of the next one, which goes on up there.",
                                   "The second column comes after the first, as one reads it; see for more.",
                                   "Its last sentence is not yet at its end here, since it goes on and on over to the"});
    CHECK(one.goesOn);
    CHECK(!one.broken);
    auto two = pdf::spokenPage(*doc, 1);
    CHECK(two.fromBefore);
    CHECK(!two.goesOn);
    CHECK(spokenSentences(two) ==
          std::vector<std::string>{"next page of this paper, where it ends at last.",
                                   "Figure 1: What a caption says is read after the sentence it is in the middle of.",
                                   "Then comes another one which says that x equals 5 here.",
                                   "The last words of the second page are these."});
    REQUIRE(two.first < (int)two.words.size());
    CHECK(two.words[(size_t)two.first].text == "next");
    CHECK(spokenSentences(pdf::spokenPage(*doc, 2)) ==
          std::vector<std::string>{"2 Conclusion", "This is the end of a very short paper, in one sentence that is as long as others."});
    CHECK(pdf::spokenPage(*doc, 3).words.empty());

    // each word leads back to where it is; one broken at a line's end to both of its places
    auto& text = doc->text(0);
    for (auto& w : one.words) {
        REQUIRE(w.from >= 0);
        REQUIRE(w.to >= w.from);
        REQUIRE(!w.boxes.empty());
        CHECK(w.boxes.size() == (w.text == "spoken" ? 2 : 1));
        CHECK(std::tolower((int)text.chars[(size_t)w.from].c) == std::tolower((unsigned char)w.text[w.text.find_first_not_of('(')]));
    }
    auto spoken = std::find_if(one.words.begin(), one.words.end(), [](auto& w) { return w.text == "spoken"; });
    REQUIRE(spoken != one.words.end());
    CHECK(spoken->boxes[0].x0 > 200);
    CHECK(spoken->boxes[1].x0 < 80);
    CHECK(spoken->boxes[1].y0 > spoken->boxes[0].y0 + 8);
}

TEST_CASE("read aloud: a word broken at the end of a line is one again")
{
    CHECK(pdf::joinBroken("imple-", "mentation") == "implementation");
    CHECK(pdf::joinBroken("peg-in-", "hole") == "peg-in-hole");
    CHECK(pdf::joinBroken("imple\xC2\xAD", "mentation.") == "implementation.");
    CHECK(pdf::joinBroken("whole", "word") == "wholeword");
}

TEST_CASE("the column of text at a point: half a page in a paper of two columns, the whole text else")
{
    PageText two, one;
    auto line = [](PageText& page, float x0, float x1, float y) {
        TextLine l;
        l.box = {x0, y, x1, y + 10};
        page.lines.push_back(l);
    };
    line(two, 100, 500, 40);  // a title over both
    for (int i = 0; i < 40; ++i) {
        line(two, 50, i % 7 == 6 ? 180.0f : 295.0f, 100.0f + 14 * i);
        line(two, 315, 560, 100.0f + 14 * i);
        line(one, i % 9 == 0 ? 90.0f : 72.0f, 540, 80.0f + 15 * i);
    }
    const auto left = two.column({120, 300}), right = two.column({400, 300}), all = one.column({200, 300});
    CHECK(std::abs(left.x0 - 50) < 5);
    CHECK(std::abs(left.x1 - 295) < 5);
    CHECK(left.y0 == 100);
    CHECK(left.y1 == 100 + 14 * 39 + 10);
    CHECK(std::abs(right.x0 - 315) < 5);
    CHECK(std::abs(right.x1 - 560) < 5);
    CHECK(std::abs(all.x0 - 72) < 5);
    CHECK(all.width() > 440);
    CHECK(all.y0 == 80);
    CHECK(two.column({305, 300}).isEmpty() == (two.column({305, 300}).width() == 0));
    CHECK(PageText().column({10, 10}).width() == 0);
}

TEST_CASE("new text on a page is as large as the page's own, or as the text box changed last")
{
    TempDir tmp;
    writeSamplePdf(tmp.path / "a.pdf");
    auto doc = pdf::Document::open(tmp.path / "a.pdf");
    REQUIRE(!doc->text(0).chars.empty());
    CHECK(doc->newTextSize(0, {}) == doctest::Approx(doc->text(0).chars[0].size).epsilon(0.03));
    auto box = [](double size, const char* when) {
        return Json{{"annotationType", "text"}, {"dateModified", when}, {"annotationPosition", Json{{"pageIndex", 3}, {"fontSize", size}}}};
    };
    const auto older = box(20, "2026-01-01T00:00:00Z"), newer = box(8, "2026-01-02T00:00:00Z");
    CHECK(doc->newTextSize(0, {older, newer}) == 8);
    CHECK(doc->newTextSize(0, {newer, older}) == 8);
    auto inFile = box(30, "2026-01-03T00:00:00Z"), asText = newer, odd = newer;
    inFile["annotationIsExternal"] = true;  // (one of the PDF's own does not count)
    asText["annotationPosition"] = asText["annotationPosition"].dump();
    odd["annotationPosition"] = "not a place";
    CHECK(doc->newTextSize(0, {inFile, asText, odd}) == 8);
}

TEST_CASE("where a link leads is shown as wide as its column, not as the number or the words that stand there")
{
    TempDir tmp;
    auto file = tmp.path / "columns.pdf";
    // page 1: two columns of text; a list of references in the right one, its numbers set apart from
    // their text (lines of their own); over them a figure, of which there are only small words, and at
    // the foot of the left one an equation's number, with nothing under it
    std::vector<PdfTextLine> one, two;
    for (int i = 0; i < 38; ++i)
        one.push_back({54, 60.0 + 16 * i, "The left column goes on with its words to its end, line " + std::to_string(10 + i), 10});
    one.push_back({272, 700, "(13)", 10});
    one.push_back({400, 66, "0.5", 6});
    one.push_back({360, 90, "reach", 6});
    one.push_back({318, 190, "Figure 2: What is written under a figure, here", 10});
    for (int i = 0; i < 12; ++i) {
        one.push_back({318, 400.0 + 24 * i, "[" + std::to_string(30 + i) + "]", 8});
        one.push_back({343, 400.0 + 24 * i, "A. Author, B. Author and C. Author, \"The paper's title", 8});
        one.push_back({343, 410.0 + 24 * i, "goes on\", Journal, 2013.", 8});
    }
    // page 2: one column, a heading whose number stands apart at its foot; a page of a few words only
    for (int i = 0; i < 30; ++i)
        two.push_back({72, 60.0 + 20 * i, "A line of a paper that goes from one side of the page to the other side, line " + std::to_string(i), 12});
    two.push_back({72, 690, "4.1", 12});
    two.push_back({110, 690, "Set-up", 12});
    writeTextPdf(file, {one, two, {{200, 300, "Two words", 12}}});
    auto doc = pdf::Document::open(file);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto across = [&](int page, float x, float y) {
        auto [left, right] = doc->textAcross(page, x, y);
        INFO("page " << page << ", " << x << ", " << y << ": " << left << " to " << right);
        CHECK(left <= (std::isfinite(x) ? x : 612));
        return std::pair<int, int>(int(left), int(right));
    };
    // (is it as in the papers? The number is a line of its own)
    bool apart = false;
    for (auto& line : doc->text(0).lines)
        apart = apart || (line.box.x0 > 310 && line.box.x1 < 340 && line.box.y0 > 395);
    REQUIRE(apart);
    auto reference = across(0, 318, 520);
    CHECK(reference.first == 310);
    CHECK(reference.second > 500);
    // the figure's: its own column, by what is written under it; not the left one's lines
    auto figure = across(0, 318, 62);
    CHECK(figure.first == 310);
    CHECK(figure.second > 500);
    // the equation's, at the page's foot: the column over it, not the one beside it
    auto equation = across(0, 272, 700);
    CHECK(equation.first == 46);
    CHECK(equation.second > 270);
    CHECK(equation.second < 318);
    // a place in the left column as before
    auto left = across(0, 54, 300);
    CHECK(left.first == 46);
    CHECK(left.second < 318);
    auto heading = across(1, 72, 690);
    CHECK(heading.first == 64);
    CHECK(heading.second > 450);
    CHECK(across(1, nan, 690) == heading);
    // nothing there is as wide as a column: the page
    CHECK(across(2, 200, 300) == std::pair<int, int>(0, 612));
}
