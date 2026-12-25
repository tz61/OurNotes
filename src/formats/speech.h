#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "formats/metadata.h"

// Text read aloud by Google's WaveNet voices (Cloud Text-to-Speech, with a key), and when each
// of its words is said. The calls that go online are synchronous; call them from a worker thread.
namespace on::formats {

struct SpeechVoice {
    std::string language;  // Google's code: "en-US", "cmn-CN"
    char letter;
    bool female;
    std::string name() const { return language + "-Wavenet-" + letter; }
};

// All of them, by language
const std::vector<SpeechVoice>& speechVoices();

// Google's code of the language a voice is there for ("zh-CN" -> "cmn-CN", "en-NZ" -> "en-US",
// "he" -> "he-IL"); empty: there is none
std::string speechLanguage(const std::string& language);

// The voice a language is read with unless another was chosen
const SpeechVoice* defaultSpeechVoice(const std::string& language);
const SpeechVoice* findSpeechVoice(const std::string& name);

struct SpeechRequest {
    std::string text;  // UTF-8
    std::vector<std::pair<size_t, size_t>> words;  // where they are in it: offset and length, in bytes
    std::string voice;  // "en-US-Wavenet-F"
    double rate = 1;  // 0.25 to 4
    bool compressed = false;  // MP3, else 16 bit samples (WAV)
};

struct Speech {
    std::string sound;
    std::vector<std::pair<size_t, double>> words;  // which one, and the seconds at which it begins
};

struct SpeechError : MetadataError {
    enum Kind { Other, Key, Quota };  // Key: it is not good (any more), or not for this service
    Kind kind;
    SpeechError(Kind k, const std::string& message) : MetadataError(message), kind(k) {}
};

// What is sent. No more than 5,000 bytes are taken: with very many words only some are timed
std::string speechMarkup(const SpeechRequest& request);
std::string speechBody(const SpeechRequest& request);
// What Google counts, and charges beyond the free ones: all but the marks at the words
int64_t speechCharacters(const SpeechRequest& request);

Speech parseSpeech(const std::string& body);  // throws MetadataError
SpeechError speechError(int status, const std::string& body);

// Keeps its connection: the next sentence comes sooner. For one thread at a time
class SpeechService {
public:
    explicit SpeechService(std::string origin = "https://texttospeech.googleapis.com");
    ~SpeechService();
    Speech ask(const std::string& key, const SpeechRequest& request);  // throws MetadataError, SpeechError

private:
    struct Connection;
    std::string origin_;
    std::unique_ptr<Connection> connection_;
};

} // namespace on::formats
