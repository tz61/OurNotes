#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTimer>

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "pdf/spoken_text.h"

namespace on::gui {

class Speaker;

// Reads a PDF aloud from a word on, over the ends of its pages, and tells which word is being
// said and where it is. Pages in points from their top left. One PDF at a time is read in the
// program: another one that begins ends it.
class ReadAloud : public QObject {
    Q_OBJECT
public:
    enum State { Off, Reading, Paused };
    struct Place {
        int page = 0;
        QRectF box;
    };

    explicit ReadAloud(QObject* parent = nullptr);
    ~ReadAloud() override;

    void setDocument(pdf::Document* doc);  // null before it goes away; ends what is read of it
    void setTitle(const QString& title) { title_ = title; }  // for a phone's lock screen

    State state() const { return state_; }
    bool isOn() const { return state_ != Off; }
    // Reading, but the voice has not begun with what it was given (it may have to be fetched, or
    // to start), for longer than one would not notice
    bool isGettingReady() const { return gettingReady_; }
    // From a character of a page (pdf::PageText) on, or what is read next after it. False: no text
    // from there on
    bool start(int page, int character);
    bool startAt(int page, QPointF at);  // the word there; false: none near
    // Where it was ended if that is in sight, else the first sentence in sight, or the first word
    bool startIn(int page, const QRectF& sight);
    void pause();
    void resume();
    static void pauseAll();  // whichever PDF is being read
    void toggle() { state_ == Reading ? pause() : resume(); }
    void stop();
    void step(int by);  // sentences: 1: the next, -1: this one again, or the one before when it has just begun

    std::vector<Place> word() const;  // being said; two boxes when it is broken at a line's end
    std::vector<Place> sentence() const;  // a box for each of its lines
    Place column() const;  // of text, that the word is in (pdf::PageText::column); page -1: none
    QString text() const;  // the word

    // How fast: 1 as the voice speaks by itself. The one of the settings, or this PDF's own
    double speed() const { return own_ ? *own_ : defaultSpeed(); }
    void setSpeed(double speed);  // this PDF's own if it has one, else the settings'
    std::optional<double> ownSpeed() const { return own_; }
    void setOwnSpeed(std::optional<double> speed);
    static double defaultSpeed();
    static void setDefaultSpeed(double speed);
    static const std::vector<double>& speeds();  // to choose from
    static QString speedName(double speed);      // "1.25×"

    struct Colors {
        QColor word, edge, sentence;
    };
    static Colors colors(bool darkPages);

    // The language of a sentence, by its letters. english: the page is (a German system reads an
    // English paper in English)
    static QString languageOf(const QString& text, bool english, bool japanese);

    static constexpr int kMostBytes = 2000;  // of a text given to the voice (services take up to 5,000)
    static int patience;  // milliseconds without a word from the voice, until it is asked once more

signals:
    void stateChanged();  // isGettingReady() as well
    void moved();         // to another word
    void speedChanged();
    void failed(const QString& message);  // there is no voice, or no text
    void switched(const QString& why);    // the voice that was chosen cannot go on, the system's does

private:
    struct Word {
        int offset = 0, length = 0;  // in the sentence's text
        int page = 0, from = 0, to = 0;  // its characters
        int restPage = -1, restTo = -1;  // of its other half, on the page after
        std::vector<Place> places;
    };
    struct Sentence {
        QString text, language;
        std::vector<Word> words;
    };
    struct Spot {
        int page = 0, sentence = 0, word = 0;
        bool operator==(const Spot& o) const { return page == o.page && sentence == o.sentence && word == o.word; }
    };
    struct Said {  // given to the speaker
        int id = 0;
        Spot from;
        int offset = 0;  // of the text that was given in the sentence's
    };

    const pdf::SpokenPage& spoken(int page);
    bool goesOnFrom(int page);  // the page before it, in a sentence
    const std::vector<Sentence>& sentences(int page);
    const Sentence* at(const Spot& s) const;
    std::optional<Spot> find(int page, int character);
    std::optional<Spot> after(Spot s);
    std::optional<Spot> before(Spot s);
    void use(std::shared_ptr<Speaker> speaker);
    bool begin(std::optional<Spot> spot);
    void setState(State state);
    void setGettingReady(bool on);
    void put(const Spot& s, int length = 1);
    void say(const Spot& from);  // instead of what is being said
    void hush();                 // nothing is said any more
    void fill();
    void onStarted(int id);
    void onWord(int id, int offset, int length);
    void onFinished(int id);
    void onFailed(const QString& message);
    void guess();
    void await();  // something of the voice, or it has got stuck

    pdf::Document* doc_ = nullptr;
    QString title_;
    std::shared_ptr<Speaker> speaker_;
    State state_ = Off;
    bool gettingReady_ = false;
    QTimer readyTimer_;
    std::map<int, pdf::SpokenPage> spoken_;
    std::map<int, std::vector<Sentence>> sentences_;
    std::map<int, std::pair<bool, bool>> tongues_;  // a page is English, Japanese
    Spot spot_;
    int length_ = 1;  // words that are said now (Chinese: some letters)
    std::optional<std::pair<int, int>> ended_;  // where it was: page, character
    std::deque<Said> said_;
    bool held_ = false;  // paused by the speaker's own means: it can go on within the word
    mutable Place column_{-1, {}};  // looked for last
    std::optional<double> own_;
    QTimer respeak_;  // after the speed was changed
    QTimer stuck_;
    bool asked_ = false;  // once more, and it has said nothing since

    // A voice that does not tell its words: where it is by the time that has gone by
    QTimer guess_;
    QElapsedTimer since_;
    bool tells_ = false;
    double pace_ = 0;  // letters a second at the speed 1, as it was with the sentences before
};

} // namespace on::gui
