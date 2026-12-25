#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <random>

#include "core/login_link.h"
#include "core/qr_code.h"
#include "core/util.h"

using namespace on;

namespace {

const std::string kCode = "0123456789abcdef0123456789abcdef";

struct Picture {
    int w = 0, h = 0;
    std::vector<uint8_t> gray;
    std::optional<std::string> read() const { return qr::decode(gray.data(), w, h, w); }
};

// A code as a camera sees it: turned by `angle`, `module` pixels a module, askew, one side in the
// shade, noisy, before a background that is neither black nor white
Picture seen(const qr::Code& code, double module, double angle, double askew, double shade, double noise)
{
    Picture p{640, 480, {}};
    p.gray.resize((size_t)(p.w * p.h));
    std::mt19937 random(5);
    std::normal_distribution<double> rough(0, noise);
    const double c = std::cos(angle), s = std::sin(angle);
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            double sum = 0;
            for (int i = 0; i < 4; ++i) {
                const double dx = x + 0.25 + 0.5 * (i % 2) - p.w / 2.0, dy = y + 0.25 + 0.5 * (i / 2) - p.h / 2.0;
                const double k = module * (1 + askew * dy / (p.h / 2.0));
                const double mx = (c * dx + s * dy) / k + code.size / 2.0, my = (-s * dx + c * dy) / k + code.size / 2.0;
                const bool paper = mx >= -qr::kBorder && my >= -qr::kBorder && mx < code.size + qr::kBorder && my < code.size + qr::kBorder;
                sum += !paper ? 90 + (x / 40 + y / 30) % 4 * 30 : code.dark((int)std::floor(mx), (int)std::floor(my)) ? 40 : 220;
            }
            p.gray[(size_t)(y * p.w + x)] = (uint8_t)std::clamp(sum / 4 * (1 - shade * x / p.w) + rough(random), 0.0, 255.0);
        }
    return p;
}

} // namespace

TEST_CASE("sign-in links: written and read back")
{
    LoginLink link{"https://sync.example.org:8642", "alice", kCode, true};
    auto url = loginLinkUrl(link);
    CHECK(url == "ournotes://login?server=https://sync.example.org:8642&user=alice&code=" + kCode);
    auto back = parseLoginLink(url);
    REQUIRE(back);
    CHECK(back->server == link.server);
    CHECK(back->user == "alice");
    CHECK(back->code == kCode);
    CHECK(back->verifyTls);
    link = {"https://[2001:db8::1]:8642/ournotes", "b.o-b_2", kCode, false};
    back = parseLoginLink("  " + loginLinkUrl(link) + "\n");
    REQUIRE(back);
    CHECK(back->server == link.server);
    CHECK(back->user == link.user);
    CHECK_FALSE(back->verifyTls);
    // as another program may give it on: all encoded, in another order, in capitals
    back = parseLoginLink("OurNotes://Login?code=" + kCode + "&user=alice&server=https%3A%2F%2Fexample.org%2F&new=1");
    REQUIRE(back);
    CHECK(back->server == "https://example.org");
}

TEST_CASE("sign-in links: what is none, or cannot be right, is not taken")
{
    const std::string rest = "&user=alice&code=" + kCode;
    CHECK(isLoginLink("ournotes://login?x"));
    CHECK(isLoginLink("ournotes://login"));
    CHECK_FALSE(isLoginLink("ournotes://loginx?server=a"));
    CHECK_FALSE(isLoginLink("ournotes://item/LIB/ABCD2345"));
    for (auto& bad : {std::string(), std::string("ournotes://login"), std::string("https://login?server=https://a.org") + rest,
                      std::string("ournotes://login?server=a.org") + rest,                      // (no scheme)
                      std::string("ournotes://login?server=ftp://a.org") + rest,
                      std::string("ournotes://login?server=https://") + rest,
                      std::string("ournotes://login?server=https://a.org%40evil.org") + rest,     // (looks like a.org)
                      std::string("ournotes://login?server=https://a.org%0a.evil.org") + rest,
                      std::string("ournotes://login?server=https://ex%C3%A4mple.org") + rest,
                      std::string("ournotes://login?server=https://a.org/x%3Fy") + rest,
                      std::string("ournotes://login?server=https://a.org&user=&code=") + kCode,
                      std::string("ournotes://login?server=https://a.org&user=al%20ice&code=") + kCode,
                      std::string("ournotes://login?server=https://a.org&user=alice"),
                      std::string("ournotes://login?server=https://a.org&user=alice&code=short"),
                      std::string("ournotes://login?server=https://a.org&user=alice&code=0123456789abcdef%22"),
                      "ournotes://login?server=https://" + std::string(400, 'a') + rest}) {
        CAPTURE(bad);
        CHECK_FALSE(parseLoginLink(bad));
    }
}

TEST_CASE("a server's address")
{
    CHECK(serverAddress("example.org:8642/") == "https://example.org:8642");
    CHECK(serverAddress(" HTTP://Example.org/ournotes// ") == "http://Example.org/ournotes");
    CHECK_FALSE(serverAddress(""));
    CHECK_FALSE(serverAddress("https:///x"));
    CHECK_FALSE(serverAddress("file:///etc/passwd"));
    CHECK(hostOf("https://example.org:8642/a") == "example.org");
    CHECK(hostOf("https://[::1]:8642") == "::1");
    CHECK(isThisComputer("http://localhost:8642"));
    CHECK(isThisComputer("https://127.0.0.1"));
    CHECK(isThisComputer("http://[::1]:8642"));
    CHECK_FALSE(isThisComputer("https://localhost.example.org"));
    CHECK(isUserName("tz_6.1-a"));
    CHECK_FALSE(isUserName("a b"));
}

TEST_CASE("QR codes: every version is read back, and as the standard has it")
{
    // what is the same in each: the three corners, the lines between them
    auto small = qr::encode("OurNotes");
    CHECK(small.size == 21);
    for (int i = 0; i < 7; ++i) {
        CHECK(small.dark(i, 0));
        CHECK(small.dark(0, i));
        CHECK(small.dark(20 - i, 0));
        CHECK(small.dark(0, 20 - i));
        CHECK_FALSE(small.dark(7, i));
    }
    CHECK(small.dark(8, 6));
    CHECK_FALSE(small.dark(9, 6));
    CHECK(small.dark(8, 13));  // (the one that is always dark)
    std::mt19937 random(3);
    int last = 0;
    for (size_t n = 0; n <= 666; n += 9) {
        std::string text;
        for (size_t i = 0; i < n; ++i)
            text += (char)(random() & 0xff);
        auto code = qr::encode(text);
        CHECK(code.size >= last);
        last = code.size;
        const int side = (code.size + 2 * qr::kBorder) * 3;
        Picture flat{side, side, {}};
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                flat.gray.push_back(code.dark(x / 3 - qr::kBorder, y / 3 - qr::kBorder) ? 0 : 255);
        auto back = flat.read();
        CAPTURE(n);
        REQUIRE(back);
        CHECK(*back == text);
    }
    CHECK(last == 97);
    CHECK_THROWS_AS(qr::encode(std::string(667, 'a')), Error);
}

TEST_CASE("QR codes: read out of a camera's picture")
{
    const auto link = loginLinkUrl({"https://sync.example.org:8642", "alice", kCode, false});
    const auto code = qr::encode(link);
    CHECK(code.size <= 45);
    for (double angle : {0.0, 0.3, 1.2, 2.4, 3.14, 4.5}) {
        CAPTURE(angle);
        auto text = seen(code, 6, angle, 0.05, 0.4, 6).read();
        REQUIRE(text);
        CHECK(*text == link);
    }
    CHECK(seen(code, 6.5, 0.1, 0.15, 0.6, 4).read() == link);
    CHECK(seen(code, 4, 0.1, 0, 0.2, 12).read() == link);
    // part of it is covered: mended by what is written twice
    auto worn = seen(code, 6, 0, 0, 0, 0);
    for (int y = 240; y < 264; ++y)
        for (int x = 320; x < 350; ++x)
            worn.gray[(size_t)(y * worn.w + x)] = 30;
    CHECK(worn.read() == link);
    // none, too small a picture, half of one
    CHECK_FALSE(Picture{640, 480, std::vector<uint8_t>(640 * 480, 200)}.read());
    CHECK_FALSE(qr::decode(nullptr, 640, 480, 640));
    auto half = seen(code, 6, 0, 0, 0, 0);
    std::fill(half.gray.begin() + 640 * 240, half.gray.end(), (uint8_t)200);
    CHECK_FALSE(half.read());
}

TEST_CASE("QR codes: in a terminal, two modules a character")
{
    auto code = qr::encode("OurNotes");
    auto plain = qr::terminalText(code, false), colored = qr::terminalText(code, true);
    auto lines = split(plain, '\n');
    CHECK(lines.size() == 15);  // (21 + 2 * 4) / 2, up
    // the first two lines are border; then the corners' tops
    CHECK(trim(lines[0]).empty());
    CHECK(startsWith(lines[2], "    \xe2\x96\x88\xe2\x96\x80\xe2\x96\x80\xe2\x96\x80\xe2\x96\x80\xe2\x96\x80\xe2\x96\x88 "));
    CHECK(colored.find("\x1b[38;5;16;48;5;231m") == 0);
    CHECK(endsWith(colored, "\x1b[0m\n"));
}
