#include <doctest.h>

#include <httplib.h>

#include <atomic>
#include <set>
#include <thread>

#include "core/json.h"
#include "core/util.h"
#include "formats/speech.h"

using namespace on;
using namespace on::formats;

namespace {

SpeechRequest request(const std::string& text)
{
    SpeechRequest r;
    r.text = text;
    r.voice = "en-US-Wavenet-F";
    for (size_t i = 0; i < text.size();) {
        const size_t end = std::min(text.find(' ', i), text.size());
        r.words.push_back({i, end - i});
        i = end + 1;
    }
    return r;
}

} // namespace

TEST_CASE("speech: a voice for each language, by whatever name it goes")
{
    CHECK(speechVoices().size() > 150);
    std::set<std::string> names;
    for (auto& v : speechVoices()) {
        CHECK(names.insert(v.name()).second);
        CHECK(findSpeechVoice(v.name()) == &v);
        REQUIRE(defaultSpeechVoice(v.language));
        CHECK(defaultSpeechVoice(v.language)->language == v.language);
    }
    CHECK(speechLanguage("en-US") == "en-US");
    CHECK(speechLanguage("en_GB") == "en-GB");
    CHECK(speechLanguage("en-NZ") == "en-US");
    CHECK(speechLanguage("en") == "en-US");
    CHECK(speechLanguage("zh-CN") == "cmn-CN");
    CHECK(speechLanguage("zh") == "cmn-CN");
    CHECK(speechLanguage("zh-Hant-TW") == "cmn-TW");
    CHECK(speechLanguage("zh-HK") == "cmn-TW");
    CHECK(speechLanguage("iw") == "he-IL");
    CHECK(speechLanguage("ar-SA") == "ar-XA");
    CHECK(speechLanguage("nn-NO") == "nb-NO");
    CHECK(speechLanguage("es") == "es-ES");
    CHECK(speechLanguage("es-MX") == "es-US");
    CHECK(speechLanguage("pt") == "pt-BR");
    CHECK(speechLanguage("la") == "");
    CHECK(defaultSpeechVoice("la") == nullptr);
    CHECK(defaultSpeechVoice("en-US")->name() == "en-US-Wavenet-F");
    CHECK(defaultSpeechVoice("zh-CN")->name() == "cmn-CN-Wavenet-A");
    CHECK(findSpeechVoice("en-US-Wavenet-Z") == nullptr);
}

TEST_CASE("speech: a mark before each word, and what is counted")
{
    auto r = request("We use A & B.");
    CHECK(speechMarkup(r) == "<speak><mark name=\"0\"/>We <mark name=\"1\"/>use <mark name=\"2\"/>A "
                             "<mark name=\"3\"/>&amp; <mark name=\"4\"/>B.</speak>");
    CHECK(speechCharacters(r) == 13 + 4 + 15);  // (the text, what & is longer, <speak> and </speak>)
    auto chinese = request("\xE4\xBD\xA0\xE5\xA5\xBD");
    CHECK(speechCharacters(chinese) == 2 + 15);
    CHECK(speechMarkup(request("a\x01" "b")) == "<speak><mark name=\"0\"/>a b</speak>");
    // (words that are not in the text, or not in their order, are left out)
    r.words = {{3, 3}, {0, 2}, {99, 1}};
    CHECK(speechMarkup(r) == "<speak>We <mark name=\"0\"/>use A &amp; B.</speak>");
}

TEST_CASE("speech: a very long sentence has a mark at some of its words, and stays under what Google takes")
{
    std::string text;
    for (int i = 0; i < 660; ++i)
        text += (i ? " " : "") + std::string("ab");
    auto r = request(text);
    REQUIRE(r.words.size() == 660);
    const auto markup = speechMarkup(r);
    CHECK(markup.size() <= 5000);
    CHECK(markup.size() > 4000);
    size_t marks = 0;
    for (size_t at = 0; (at = markup.find("<mark", at)) != std::string::npos; ++at)
        ++marks;
    CHECK(marks > 100);
}

TEST_CASE("speech: what is asked for")
{
    auto r = request("One two");
    r.rate = 1.5;
    r.compressed = true;
    auto j = Json::parse(speechBody(r));
    CHECK(j["voice"]["languageCode"] == "en-US");
    CHECK(j["voice"]["name"] == "en-US-Wavenet-F");
    CHECK(j["audioConfig"]["audioEncoding"] == "MP3");
    CHECK(j["audioConfig"]["speakingRate"] == 1.5);
    CHECK(j["enableTimePointing"][0] == "SSML_MARK");
    r.rate = 9;
    r.compressed = false;
    j = Json::parse(speechBody(r));
    CHECK(j["audioConfig"]["speakingRate"] == 4.0);
    CHECK(j["audioConfig"]["audioEncoding"] == "LINEAR16");
}

TEST_CASE("speech: the sound and the times, and answers that are none")
{
    auto s = parseSpeech(R"({"audioContent":"UklGRg==","timepoints":[{"markName":"1","timeSeconds":0.5},{"markName":"0"},{"markName":"x","timeSeconds":3}]})");
    CHECK(s.sound == "RIFF");
    REQUIRE(s.words.size() == 2);
    CHECK(s.words[0].first == 0);
    CHECK(s.words[0].second == 0);
    CHECK(s.words[1].second == 0.5);
    CHECK_THROWS_AS(parseSpeech("nothing"), MetadataError);
    CHECK_THROWS_AS(parseSpeech(R"({"audioContent":""})"), MetadataError);
    CHECK_THROWS_AS(parseSpeech(R"({"timepoints":[]})"), MetadataError);

    CHECK(speechError(400, R"({"error":{"code":400,"message":"API key not valid.","status":"INVALID_ARGUMENT","details":[{"reason":"API_KEY_INVALID"}]}})").kind ==
          SpeechError::Key);
    CHECK(speechError(403, R"({"error":{"message":"Requests are blocked."}})").kind == SpeechError::Key);
    CHECK(speechError(429, "").kind == SpeechError::Quota);
    CHECK(speechError(400, R"({"error":{"message":"Voice does not exist."}})").kind == SpeechError::Other);
    CHECK(std::string(speechError(500, "<html>").what()).find("500") != std::string::npos);
}

TEST_CASE("speech: the service keeps its connection, and makes a new one when that was ended")
{
    std::atomic<int> asked{0};
    std::string key, sent;
    auto serve = [&](httplib::Server& server) {
        server.Post("/v1beta1/text:synthesize", [&](const httplib::Request& q, httplib::Response& a) {
            ++asked;
            key = q.get_header_value("X-Goog-Api-Key");
            sent = q.body;
            if (key == "bad") {
                a.status = 403;
                a.set_content(R"({"error":{"message":"no"}})", "application/json");
            } else {
                a.set_content(R"({"audioContent":"UklGRg=="})", "application/json");
            }
        });
    };
    auto first = std::make_unique<httplib::Server>();
    serve(*first);
    const int port = first->bind_to_any_port("127.0.0.1");
    REQUIRE(port > 0);
    std::thread thread([&] { first->listen_after_bind(); });
    first->wait_until_ready();
    SpeechService service("http://127.0.0.1:" + std::to_string(port));
    CHECK(service.ask("k", request("One two")).sound == "RIFF");
    CHECK(key == "k");
    CHECK(Json::parse(sent)["input"]["ssml"] == speechMarkup(request("One two")));
    try {
        service.ask("bad", request("One"));
        FAIL("taken");
    } catch (const SpeechError& e) {
        CHECK(e.kind == SpeechError::Key);
    }
    first->stop();
    thread.join();
    CHECK_THROWS_AS(service.ask("k", request("One")), MetadataError);  // (nobody there)
    first = std::make_unique<httplib::Server>();
    serve(*first);
    REQUIRE(first->bind_to_port("127.0.0.1", port));
    thread = std::thread([&] { first->listen_after_bind(); });
    first->wait_until_ready();
    CHECK(service.ask("k", request("One")).sound == "RIFF");
    CHECK(asked == 3);
    first->stop();
    thread.join();
}
