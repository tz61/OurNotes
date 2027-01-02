#include "gui/preferences.h"
#include "gui/update_check.h"

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QSysInfo>
#include <QTabWidget>
#include <QToolButton>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "core/hash.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/connector_server.h"
#include "gui/icons.h"
#include "gui/note_editor.h"
#include "gui/note_numbers.h"
#include "gui/read_aloud.h"
#include "gui/reading_timer.h"
#include "gui/reader/translation_popup.h"
#include "gui/speaker_google.h"
#include "gui/server_dialogs.h"
#include "gui/signing_in.h"
#include "gui/sync_controller.h"
#include "gui/theme.h"
#include "gui/ui_scale.h"
#include "gui/voice_trial.h"
#include "gui/volume_slider.h"
#include "sync/http_transport.h"

namespace on::gui {

namespace {
// The name of a part of a page, over its rows
void addHeading(QFormLayout* form, const QString& text)
{
    auto* heading = new QLabel(text, form->parentWidget());
    QFont f = heading->font();
    f.setBold(true);
    heading->setFont(f);
    heading->setContentsMargins(0, form->rowCount() > 0 ? 12 : 0, 0, 2);
    form->addRow(heading);
}
// A row with a control as wide as what is in it needs, at the left, not over the whole window
void addControl(QFormLayout* form, const QString& label, QWidget* control)
{
    auto* row = new QHBoxLayout;
    row->addWidget(control);
    row->addStretch();
    form->addRow(label, row);
    if (auto* named = qobject_cast<QLabel*>(form->labelForField(row)))
        named->setBuddy(control);
}
// Which voice PDFs are read aloud with: the system's or Google's, and which of these for a language
void addVoices(QFormLayout* form, QWidget* page)
{
    auto* with = new QComboBox(page);
    with->setObjectName("readAloudVoice");
    with->addItem(PreferencesDialog::tr("This computer's voice"));
    with->addItem(PreferencesDialog::tr("Google's voices (WaveNet)"));
    with->setToolTip(PreferencesDialog::tr("Google's sound better. They are online: the text that is read goes to Google, with the key that your server has."));
    addControl(form, PreferencesDialog::tr("Read aloud with:"), with);

    auto* language = new QComboBox(page);
    language->setObjectName("readAloudLanguage");
    for (auto& l : GoogleSpeaker::languages())
        language->addItem(l.name, l.code);
    auto* voice = new QComboBox(page);
    voice->setObjectName("readAloudVoices");
    voice->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    auto* hear = new QToolButton(page);
    hear->setObjectName("readAloudTry");
    auto* row = new QHBoxLayout;
    row->addWidget(language);
    row->addWidget(voice);
    row->addWidget(hear);
    row->addStretch();
    form->addRow(PreferencesDialog::tr("Google's voice for:"), row);
    if (auto* named = qobject_cast<QLabel*>(form->labelForField(row)))
        named->setBuddy(language);

    auto* trial = new VoiceTrial(page);
    auto fill = [language, voice] {
        const QSignalBlocker blocker(voice);
        voice->clear();
        const auto code = language->currentData().toString();
        for (auto& v : GoogleSpeaker::voices(code))
            voice->addItem(v.name, v.code);
        voice->setCurrentIndex(voice->findData(GoogleSpeaker::voiceFor(code)));
    };
    auto follow = [form, row, with, hear, trial] {
        const bool there = GoogleSpeaker::isAvailable(), google = there && GoogleSpeaker::isWanted();
        const QSignalBlocker blocker(with);
        with->setCurrentIndex(google ? 1 : 0);
        if (auto* model = qobject_cast<QStandardItemModel*>(with->model()))
            model->item(1)->setEnabled(there);  // (without a key there are none)
        with->setItemText(1, there ? PreferencesDialog::tr("Google's voices (WaveNet)") : PreferencesDialog::tr("Google's voices (WaveNet), once your server has a key"));
        form->setRowVisible(row, google);
        hear->setIcon(icon(trial->isOn() ? "pause" : "play"));
        hear->setToolTip(trial->isOn() ? PreferencesDialog::tr("Stop") : PreferencesDialog::tr("Hear this voice"));
    };
    QObject::connect(with, &QComboBox::currentIndexChanged, page, [trial, follow](int i) {
        trial->stop();
        GoogleSpeaker::setWanted(i == 1);
        follow();
    });
    QObject::connect(language, &QComboBox::currentIndexChanged, page, [trial, fill] {
        trial->stop();
        fill();
    });
    QObject::connect(voice, &QComboBox::activated, page, [language, voice, trial] {
        const auto code = language->currentData().toString();
        GoogleSpeaker::setVoiceFor(code, voice->currentData().toString());
        trial->play(code);
    });
    QObject::connect(hear, &QToolButton::clicked, page, [language, trial] { trial->isOn() ? trial->stop() : trial->play(language->currentData().toString()); });
    QObject::connect(trial, &VoiceTrial::changed, page, follow);
    QObject::connect(trial, &VoiceTrial::failed, page, [hear](const QString& message) { QToolTip::showText(hear->mapToGlobal(QPoint(0, hear->height())), message, hear, {}, 7000); });
    QObject::connect(&AppContext::get(), &AppContext::googleVoicesChanged, page, follow);
    fill();
    follow();
    GoogleSpeaker::look();
}

// A label that explains, smaller and softer than what it explains
QLabel* explanation(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    QFont f = label->font();
    f.setPointSizeF(f.pointSizeF() * 0.9);
    label->setFont(f);
    return label;
}
} // namespace

PreferencesDialog::PreferencesDialog(SyncController* sync, QWidget* parent) : QDialog(parent), sync_(sync)
{
    setWindowTitle(tr("OurNotes Preferences"));
    resize(620, 520);
    auto* v = new QVBoxLayout(this);
    tabs_ = new QTabWidget(this);
    tabs_->addTab(generalPage(), tr("General"));  // (in the order of Page)
    tabs_->addTab(readingPage(), tr("Reading and Notes"));
    tabs_->addTab(syncPage(), tr("Sync"));
    tabs_->addTab(advancedPage(), tr("Advanced"));
    v->addWidget(tabs_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    v->addWidget(buttons);
    connect(this, &QDialog::finished, this, &PreferencesDialog::save);
}

void PreferencesDialog::showPage(int page) { tabs_->setCurrentIndex(page); }

QWidget* PreferencesDialog::generalPage()
{
    auto& cfg = AppContext::get().config();
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    addHeading(form, tr("Library"));
    auto* dataDir = new QLabel(qpath(AppContext::get().library().dataDir()), page);
    dataDir->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* dirRow = new QHBoxLayout;
    dirRow->addWidget(dataDir, 1);
    auto* change = new QPushButton(tr("Change…"), page);
    dirRow->addWidget(change);
    auto* open = new QPushButton(tr("Show"), page);
    dirRow->addWidget(open);
    form->addRow(tr("Data directory:"), dirRow);
    connect(open, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(qpath(AppContext::get().library().dataDir())));
    });
    connect(change, &QPushButton::clicked, this, [this, dataDir] {
        auto dir = QFileDialog::getExistingDirectory(this, tr("Choose Data Directory"), dataDir->text());
        if (dir.isEmpty())
            return;
        AppContext::get().config().setDataDir(fspath(dir));
        AppContext::get().config().save();
        dataDir->setText(dir);
        QMessageBox::information(this, tr("Data Directory"),
                                 tr("OurNotes will use the new data directory after a restart. Existing data is not "
                                    "moved; copy the folder yourself if you want to keep it."));
    });
    subcollections_ = new QCheckBox(tr("Show items from subcollections"), page);
    subcollections_->setChecked(cfg.get("/ui/showSubcollectionItems", false).get<bool>());
    form->addRow(QString(), subcollections_);
    fulltext_ = new QCheckBox(tr("Index the text of PDFs for full-text search"), page);
    fulltext_->setChecked(cfg.get("/fulltext/enabled", true).get<bool>());
    form->addRow(QString(), fulltext_);

    addHeading(form, tr("Appearance"));
    // light/dark theme, applied immediately
    appearance_ = new QComboBox(page);
    appearance_->setObjectName("appearance");
    appearance_->addItem(tr("Follow system"), appearanceKey(Appearance::System));
    appearance_->addItem(tr("Light"), appearanceKey(Appearance::Light));
    appearance_->addItem(tr("Dark"), appearanceKey(Appearance::Dark));
    appearance_->addItem(tr("HUD"), appearanceKey(Appearance::Hud));
    appearance_->setCurrentIndex(appearance_->findData(appearanceKey(appearanceFromConfig(cfg))));
    addControl(form, tr("Colours:"), appearance_);
    connect(appearance_, &QComboBox::currentIndexChanged, this, [this] {
        auto& config = AppContext::get().config();
        config.set("/ui/appearance", ss(appearance_->currentData().toString()));
        config.save();
        applyAppearance(appearanceFromConfig(config));
        emit AppContext::get().appearanceChanged();
    });
    // interface scale (applied at startup, so changes need a restart)
    scale_ = new QComboBox(page);
    scale_->setObjectName("interfaceScale");
    int current = interfaceScale(cfg);
    if (interfaceScaleFromEnvironment())
        if (double factor = qEnvironmentVariable("QT_SCALE_FACTOR").toDouble(); factor > 0)
            current = qRound(factor * 100);
    for (int percent : {100, 110, 125, 150, 175, 200, 250, 300})
        scale_->addItem(QString("%1%").arg(percent), percent);
    if (scale_->findData(current) < 0)
        scale_->addItem(QString("%1%").arg(current), current);
    scale_->setCurrentIndex(scale_->findData(current));
    auto* scaleRow = new QHBoxLayout;
    scaleRow->addWidget(scale_);
    scaleHint_ = new QLabel(page);
    scaleHint_->setWordWrap(true);
    scaleRow->addWidget(scaleHint_, 1);
    auto* restart = new QPushButton(tr("Restart Now"), page);
    restart->setVisible(false);
    scaleRow->addWidget(restart);
    form->addRow(tr("Interface scale:"), scaleRow);
    if (interfaceScaleFromEnvironment()) {
        scale_->setEnabled(false);
        scaleHint_->setText(tr("Set by the QT_SCALE_FACTOR environment variable."));
    }
    connect(scale_, &QComboBox::currentIndexChanged, this, [this, restart, current] {
        bool changed = scale_->currentData().toInt() != current;
        scaleHint_->setText(changed ? tr("Takes effect after restarting OurNotes.") : QString());
        restart->setVisible(changed);
        AppContext::get().config().set("/ui/scale", scale_->currentData().toInt());
    });
    connect(restart, &QPushButton::clicked, this, [this] {
        restart_ = true;
        accept();
    });
    auto* bands = new QCheckBox(tr("Show a background picture behind the item list, a different one every two hours"),
                                page);
    bands->setObjectName("bandBackground");
    bands->setToolTip(tr("Pictures of your own in the data directory under backgrounds/bands are shown instead."));
    bands->setChecked(cfg.get("/ui/bandBackground", true).get<bool>());
    form->addRow(QString(), bands);
    connect(bands, &QCheckBox::toggled, this, [](bool on) {
        auto& ctx = AppContext::get();
        ctx.config().set("/ui/bandBackground", on);
        ctx.config().save();
        emit ctx.appearanceChanged();
    });

    addHeading(form, tr("Updates"));
    auto* updates = new QCheckBox(tr("Say when a new version of OurNotes is out, at each start"), page);
    updates->setObjectName("remindUpdates");
    updates->setChecked(UpdateCheck::reminds());
    updates->setToolTip(tr("Asks GitHub for the latest release. Nothing is downloaded or installed."));
    form->addRow(QString(), updates);
    connect(updates, &QCheckBox::toggled, this, [](bool on) { UpdateCheck::setReminds(on); });
    return page;
}

// PDFs, what is done with them, and notes
QWidget* PreferencesDialog::readingPage()
{
    auto& cfg = AppContext::get().config();
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    addHeading(form, tr("PDFs"));
    openPdf_ = new QComboBox(page);
    openPdf_->addItem(tr("in OurNotes"), "tab");
    openPdf_->addItem(tr("with the system PDF viewer"), "external");
    openPdf_->setCurrentIndex(openPdf_->findData(qs(cfg.get("/ui/openPdfIn", "tab").get<std::string>())));
    addControl(form, tr("Open PDFs:"), openPdf_);
    auto* darkPages = new QCheckBox(tr("Show PDF pages in dark colours in dark mode"), page);
    darkPages->setObjectName("darkPages");
    darkPages->setChecked(cfg.get("/reader/darkPages", true).get<bool>());
    form->addRow(QString(), darkPages);
    connect(darkPages, &QCheckBox::toggled, this, [](bool on) {
        auto& ctx = AppContext::get();
        ctx.config().set("/reader/darkPages", on);
        ctx.config().save();
        emit ctx.appearanceChanged();
    });
    auto* adapt = new QCheckBox(tr("Adjust the colours of dark and gray pages to their paper"), page);
    adapt->setObjectName("adaptPageColors");
    adapt->setToolTip(tr("Headings, links and figures keep their hues and get as light, or as dark, as reads well on the paper "
                         "that the slider in the toolbar gives. Off: dark pages have their colours turned around as they are."));
    adapt->setChecked(adaptPageColors());
    form->addRow(QString(), adapt);
    connect(adapt, &QCheckBox::toggled, this, [](bool on) { setAdaptPageColors(on); });
    auto* links = new QCheckBox(tr("Mark links in PDFs: blue when they have no colour of their own"), page);
    links->setObjectName("highlightLinks");
    links->setToolTip(tr("Some PDFs do not mark their links (a reference's number, a figure's) apart from the text."));
    links->setChecked(highlightPdfLinks());
    form->addRow(QString(), links);
    connect(links, &QCheckBox::toggled, this, [](bool on) { setHighlightPdfLinks(on); });

    auto* readAloud = new QComboBox(page);
    readAloud->setObjectName("readAloudSpeed");
    auto speeds = ReadAloud::speeds();
    const double speed = ReadAloud::defaultSpeed();
    for (double s : speeds)
        readAloud->addItem(ReadAloud::speedName(s), s);
    int speedAt = int(std::find_if(speeds.begin(), speeds.end(), [&](double s) { return std::abs(s - speed) < 0.005; }) - speeds.begin());
    if (speedAt == (int)speeds.size())  // (set by hand)
        readAloud->addItem(ReadAloud::speedName(speed), speed);
    readAloud->setCurrentIndex(speedAt);
    readAloud->setToolTip(tr("How fast PDFs are read aloud (R in a PDF); one that has a speed of its own keeps it."));
    addControl(form, tr("Read aloud at:"), readAloud);
    connect(readAloud, &QComboBox::currentIndexChanged, this,
            [readAloud] { ReadAloud::setDefaultSpeed(readAloud->currentData().toDouble()); });
    addControl(form, tr("Read aloud volume:"), new VolumeSlider(page));
    addVoices(form, page);

    addHeading(form, tr("Notes"));
    // the size of notes that were not given one of their own with −/+ (Ctrl+wheel)
    auto* noteZoom = new QComboBox(page);
    noteZoom->setObjectName("noteZoomDefault");
    int zoom = NoteEditor::defaultZoom();
    for (int percent : {80, 90, 100, 110, 125, 150, 175, 200})
        noteZoom->addItem(QString("%1%").arg(percent), percent);
    if (noteZoom->findData(zoom) < 0)
        noteZoom->addItem(QString("%1%").arg(zoom), zoom);
    noteZoom->setCurrentIndex(noteZoom->findData(zoom));
    noteZoom->setToolTip(tr("The text size of notes; one made larger or smaller with its \u2212 and + buttons or "
                            "Ctrl+wheel keeps its own."));
    addControl(form, tr("Text size:"), noteZoom);
    connect(noteZoom, &QComboBox::currentIndexChanged, this, [noteZoom] {
        auto& ctx = AppContext::get();
        ctx.config().set("/notes/zoom", noteZoom->currentData().toInt());
        ctx.config().save();
        emit ctx.appearanceChanged();
    });
    form->addRow(tr("Formula colour:"), formulaColorRow(page));
    auto* numberNew = new QCheckBox(tr("Number new display formulas ($$…$$): (1), (2)…"), page);
    numberNew->setObjectName("numberFormulas");
    numberNew->setChecked(numbersNewFormulas());
    numberNew->setToolTip(tr("Each formula's number can be put on or taken off by itself in its menu (a right-click), "
                             "and those of a whole note with the formula button over it."));
    form->addRow(QString(), numberNew);
    connect(numberNew, &QCheckBox::toggled, this, [](bool on) { setNumbersNewFormulas(on); });

    addHeading(form, tr("Reading Time"));
    // reading time (see ReadingTimer)
    auto changedReading = [](const char* pointer, const Json& value) {
        auto& ctx = AppContext::get();
        ctx.config().set(pointer, value);
        ctx.config().save();
        emit ctx.readingSettingsChanged();
    };
    auto* reading = new QCheckBox(tr("Count the time spent on PDFs and notes, kept in your own library and synced with it"),
                                  page);
    reading->setObjectName("readingEnabled");
    reading->setChecked(cfg.get("/reading/enabled", true).get<bool>());
    form->addRow(QString(), reading);
    auto* idle = new QSpinBox(page);
    idle->setObjectName("readingIdleMinutes");
    idle->setRange(1, 30);
    idle->setSuffix(tr(" min"));
    idle->setValue(ReadingTimer::idleMinutes());
    auto* idleRow = new QWidget(page);
    auto* idleLayout = new QHBoxLayout(idleRow);
    idleLayout->setContentsMargins(0, 0, 0, 0);
    idleLayout->addWidget(new QLabel(tr("Count up to"), idleRow));
    idleLayout->addWidget(idle);
    idleLayout->addWidget(new QLabel(tr("without mouse or keyboard input"), idleRow), 1);
    idleRow->setToolTip(tr("A page is read without touching anything: so long counts as well, and what is beyond it does "
                           "not, until the next input. A PDF read aloud counts throughout. In another window or program, "
                           "or minimized, nothing counts. The same on all your devices."));
    form->addRow(QString(), idleRow);
    auto* showReading = new QCheckBox(tr("Show today's reading time in the status bar"), page);
    showReading->setObjectName("readingInStatusBar");
    showReading->setChecked(cfg.get("/reading/showInStatusBar", true).get<bool>());
    form->addRow(QString(), showReading);
    auto follow = [reading, idleRow, showReading] {
        idleRow->setEnabled(reading->isChecked());
        showReading->setEnabled(reading->isChecked());
    };
    follow();
    connect(reading, &QCheckBox::toggled, this, [changedReading, follow](bool on) {
        changedReading("/reading/enabled", on);
        follow();
    });
    connect(idle, &QSpinBox::valueChanged, this, [](int v) {
        ReadingTimer::setIdleMinutes(v);
        emit AppContext::get().readingSettingsChanged();
    });
    connect(showReading, &QCheckBox::toggled, this,
            [changedReading](bool on) { changedReading("/reading/showInStatusBar", on); });

    addHeading(form, tr("Translation"));
    // translation of text chosen in a PDF (see TranslationPopup)
    auto* translateTo = new QComboBox(page);
    translateTo->setObjectName("translateTarget");
    TranslationPopup::fillLanguages(translateTo, TranslationPopup::targetLanguage());
    addControl(form, tr("Translate into:"), translateTo);
    auto* translateAuto = new QCheckBox(tr("Translate text in a PDF as soon as it is selected (else T, or the "
                                           "Translate button over it)"),
                                        page);
    translateAuto->setObjectName("translateAtOnce");
    translateAuto->setChecked(TranslationPopup::translateAtOnce());
    translateAuto->setToolTip(tr("The text is sent to Google Translate."));
    form->addRow(QString(), translateAuto);
    connect(translateTo, &QComboBox::currentIndexChanged, this,
            [translateTo] { TranslationPopup::setTargetLanguage(translateTo->currentData().toString()); });
    connect(translateAuto, &QCheckBox::toggled, this, [](bool on) {
        auto& ctx = AppContext::get();
        ctx.config().set("/translate/auto", on);
        ctx.config().save();
    });
    return page;
}

// Formulas in notes use the text colour (white in dark mode) unless a colour is chosen.
QWidget* PreferencesDialog::formulaColorRow(QWidget* page)
{
    auto* row = new QWidget(page);
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    auto* mode = new QComboBox(row);
    mode->setObjectName("formulaColor");
    mode->addItem(tr("Same as text"), false);
    mode->addItem(tr("Custom"), true);
    auto* swatch = new QPushButton(row);
    swatch->setObjectName("formulaColorSwatch");
    swatch->setToolTip(tr("Choose the formula colour"));
    h->addWidget(mode);
    h->addWidget(swatch);
    auto* hint = new QLabel(tr("Single formulas can use \\textcolor{red}{…}."), row);
    hint->setObjectName("formulaColorHint");
    hint->setForegroundRole(QPalette::PlaceholderText);
    // one line: wrapped, macOS's form kept it as narrow as its size hint, on two lines
    // without room for the second
    h->addWidget(hint, 1);

    auto stored = [] { return qs(AppContext::get().config().get("/notes/formulaColor", "").get<std::string>()); };
    auto refresh = [mode, swatch, stored] {
        QColor c(stored());
        bool custom = c.isValid();
        QSignalBlocker block(mode);
        mode->setCurrentIndex(custom ? 1 : 0);
        swatch->setVisible(custom);
        int s = swatch->fontMetrics().height();
        swatch->setIcon(colorIcon(custom ? c.name() : QString(), s));
        swatch->setText(custom ? c.name() : QString());
    };
    auto store = [](const QString& value) {
        auto& config = AppContext::get().config();
        config.set("/notes/formulaColor", ss(value));
        config.save();
        emit AppContext::get().appearanceChanged();
    };
    auto choose = [this, stored, store, refresh] {
        QColor start(stored());
        auto c = QColorDialog::getColor(start.isValid() ? start : palette().color(QPalette::Text), this,
                                        tr("Formula Colour"));
        if (c.isValid())
            store(c.name());
        refresh();
    };
    connect(mode, &QComboBox::currentIndexChanged, this, [mode, store, refresh, choose] {
        if (mode->currentData().toBool())
            choose();
        else {
            store(QString());
            refresh();
        }
    });
    connect(swatch, &QPushButton::clicked, this, choose);
    refresh();
    return row;
}

QWidget* PreferencesDialog::syncPage()
{
    auto& cfg = AppContext::get().config();
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    auto* intro = new QLabel(tr("Sync your libraries with a <b>ournotesd</b> server (run it on any machine you "
                                "control) or with a <b>folder</b> such as a USB drive or a network share. "
                                "The active target is used by the Sync button."),
                             page);
    intro->setWordWrap(true);
    v->addWidget(intro);
    targets_ = new QListWidget(page);
    targets_->setObjectName("syncTargets");
    v->addWidget(targets_, 1);
    noTargets_ = new QLabel(tr("No server or folder yet: this library is on this computer only."), targets_->viewport());
    noTargets_->setObjectName("noSyncTargets");
    noTargets_->setForegroundRole(QPalette::PlaceholderText);
    noTargets_->setAlignment(Qt::AlignCenter);
    noTargets_->setWordWrap(true);
    auto* over = new QVBoxLayout(targets_->viewport());
    over->addWidget(noTargets_);
    auto* row = new QHBoxLayout;
    auto* addServer = new QPushButton(icon("sync"), tr("Add Server…"), page);
    auto* addFolder = new QPushButton(icon("folder"), tr("Add Folder…"), page);
    auto* makeActive = new QPushButton(tr("Use for Sync"), page);
    makeActive->setObjectName("useForSync");
    auto* remove = new QPushButton(tr("Remove"), page);
    remove->setObjectName("removeSyncTarget");
    row->addWidget(addServer);
    row->addWidget(addFolder);
    row->addStretch();
    row->addWidget(makeActive);
    row->addWidget(remove);
    v->addLayout(row);
    auto* serverRow = new QHBoxLayout;  // of the server selected
    auto* another = new QPushButton(tr("Sign In Another Device…"), page);
    another->setObjectName("signInAnother");
    another->setToolTip(tr("A code that signs a phone or another computer in to this server, without the password"));
    auto* google = new QPushButton(tr("Key for Google…"), page);
    google->setObjectName("googleKeyOfServer");
    google->setToolTip(tr("One key for translation and for reading aloud, used by every device signed in to this server"));
    serverRow->addWidget(another);
    serverRow->addWidget(google);
    serverRow->addStretch();
    v->addLayout(serverRow);
    connect(another, &QPushButton::clicked, this, [this] {
        if (auto t = chosenServer())
            SignInCodeDialog(*t, this).exec();
    });
    connect(google, &QPushButton::clicked, this, [this] {
        if (auto t = chosenServer())
            GoogleKeyDialog(*t, this).exec();
    });
    connect(addServer, &QPushButton::clicked, this, &PreferencesDialog::addServer);
    connect(addFolder, &QPushButton::clicked, this, &PreferencesDialog::addFolder);
    connect(makeActive, &QPushButton::clicked, this, [this] {
        if (auto* item = targets_->currentItem()) {
            AppContext::get().config().setActiveTarget(ss(item->data(Qt::UserRole).toString()));
            AppContext::get().config().save();
            reloadTargets();
            sync_->reloadSettings();
        }
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        auto* item = targets_->currentItem();
        if (!item)
            return;
        if (QMessageBox::question(this, tr("Remove Sync Target"),
                                  tr("Remove \"%1\"? Nothing is deleted on the server or in the folder.")
                                      .arg(item->text())) != QMessageBox::Yes)
            return;
        auto id = ss(item->data(Qt::UserRole).toString());
        if (auto t = AppContext::get().config().target(id); t && t->kind == "remote" && !t->token.empty()) {
            try {
                sync::HttpTransport(t->url, t->token, t->verifyTls).logout();
            } catch (const std::exception&) {
            }
        }
        AppContext::get().config().removeTarget(id);
        AppContext::get().config().save();
        reloadTargets();
        sync_->reloadSettings();
    });

    auto follow = [this, makeActive, remove, another, google] {  // (they are for the one selected)
        auto* item = targets_->currentItem();
        const bool server = chosenServer().has_value();
        another->setEnabled(server);
        google->setEnabled(server);
        remove->setEnabled(item);
        makeActive->setEnabled(item && !item->data(Qt::UserRole + 1).toBool());
    };
    connect(targets_, &QListWidget::currentItemChanged, this, follow);
    follow();

    auto* options = new QGroupBox(tr("Options"), page);
    auto* form = new QFormLayout(options);
    autoSync_ = new QCheckBox(tr("Sync automatically after changes, here or on another computer"), options);
    autoSync_->setToolTip(tr("Another computer's changes arrive within seconds from a server (OurNotes 0.1.10 or "
                             "later), within a few seconds from a folder."));
    autoSync_->setChecked(cfg.get("/sync/auto", true).get<bool>());
    form->addRow(autoSync_);
    interval_ = new QSpinBox(options);
    interval_->setRange(0, 1440);
    interval_->setSuffix(tr(" min"));
    interval_->setSpecialValueText(tr("never"));
    interval_->setValue(cfg.get("/sync/intervalMinutes", 15).get<int>());
    addControl(form, tr("Also sync every:"), interval_);
    fileMode_ = new QComboBox(options);
    fileMode_->addItem(tr("Download attachment files during sync"), "on_sync");
    fileMode_->addItem(tr("Download attachment files when opened"), "on_demand");
    fileMode_->setCurrentIndex(fileMode_->findData(qs(cfg.get("/sync/files", "on_sync").get<std::string>())));
    addControl(form, tr("Files:"), fileMode_);
    v->addWidget(options);

    auto* syncRow = new QHBoxLayout;
    syncStatus_ = new QLabel(page);
    syncStatus_->setWordWrap(true);
    auto* syncNow = new QPushButton(icon("sync"), tr("Sync Now"), page);
    syncRow->addWidget(syncStatus_, 1);
    syncRow->addWidget(syncNow);
    v->addLayout(syncRow);
    connect(syncNow, &QPushButton::clicked, this, [this] {
        save();
        sync_->syncNow();
    });
    connect(sync_, &SyncController::progress, syncStatus_, &QLabel::setText);
    connect(sync_, &SyncController::finished, this,
            [this](bool ok, const QString& summary) { syncStatus_->setText((ok ? tr("Done: ") : tr("Failed: ")) + summary); });
    reloadTargets();
    return page;
}

QWidget* PreferencesDialog::advancedPage()
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    auto add = [&](const QString& text, const QString& help, auto slot) {
        auto* b = new QPushButton(text, page);
        connect(b, &QPushButton::clicked, this, slot);
        v->addWidget(b, 0, Qt::AlignLeft);
        v->addWidget(explanation(help, page));
        v->addSpacing(10);
    };
    add(tr("Import from Zotero…"), tr("Copies libraries, collections, items, notes, annotations and files from a "
                                       "Zotero data directory. Running it again updates items changed in Zotero."),
        [this] { emit importZoteroRequested(); });
    add(tr("Rebuild Full-Text Index"), tr("Re-extracts the text of all PDFs used by the \"Everything\" search mode."),
        [this] { emit rebuildIndexRequested(); });
    add(tr("Sync Conflicts…"), tr("Shows edits that were replaced during sync by a newer change made elsewhere."),
        [this] { emit conflictsRequested(); });
    add(tr("Open Configuration Folder"), qpath(AppContext::get().config().path()), [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(qpath(AppContext::get().config().path().parent_path())));
    });
    auto* connector = new QCheckBox(tr("Let the OurNotes Connector browser extension save pages"), page);
    connector->setObjectName("connectorEnabled");
    connector->setChecked(AppContext::get().config().get("/connector/enabled", true).get<bool>());
    v->addWidget(connector);
    v->addWidget(explanation(tr("The extension (in the browser folder of OurNotes' source) sends the page you are reading "
                                "to OurNotes at 127.0.0.1:%1, into the collection selected in the library. Only browser "
                                "extensions can use it, and only on this computer.")
                                 .arg(ConnectorServer::kDefaultPort),
                             page));
    connect(connector, &QCheckBox::toggled, this, [this](bool on) {
        auto& cfg = AppContext::get().config();
        cfg.set("/connector/enabled", on);
        cfg.save();
        emit connectorToggled(on);
    });
    v->addStretch();
    return page;
}

void PreferencesDialog::reloadTargets()
{
    targets_->clear();
    auto& cfg = AppContext::get().config();
    auto active = cfg.activeTarget();
    for (auto& t : cfg.targets()) {
        bool isActive = active && active->id == t.id;
        auto* item = new QListWidgetItem(icon(t.kind == "local" ? "folder" : "sync"),
                                         qs(t.describe()) + (isActive ? "   " + tr("(active)") : QString()), targets_);
        item->setData(Qt::UserRole, qs(t.id));
        item->setData(Qt::UserRole + 1, isActive);
        if (isActive) {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
        }
    }
    noTargets_->setVisible(targets_->count() == 0);
    if (targets_->count() == 1)
        targets_->setCurrentRow(0);
}

std::optional<SyncTarget> PreferencesDialog::chosenServer() const
{
    auto* item = targets_->currentItem();
    auto t = item ? AppContext::get().config().target(ss(item->data(Qt::UserRole).toString())) : std::nullopt;
    return t && t->kind == "remote" ? t : std::nullopt;
}

void PreferencesDialog::addServer()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Add ournotesd Server"));
    auto* form = new QFormLayout(&dlg);
    auto* link = new QLineEdit(&dlg);
    link->setObjectName("signInLink");
    link->setPlaceholderText(tr("ournotes://login?… instead of all the rest"));
    link->setToolTip(tr("A device that is signed in makes one: Sign In Another Device"));
    form->addRow(tr("Sign-in link:"), link);
    dlg.setMinimumWidth(440);
    auto* name = new QLineEdit(&dlg);
    auto* url = new QLineEdit(&dlg);
    url->setPlaceholderText("https://example.org:8642");
    auto* user = new QLineEdit(&dlg);
    auto* pass = new QLineEdit(&dlg);
    pass->setEchoMode(QLineEdit::Password);
    auto* verify = new QCheckBox(tr("Verify TLS certificate"), &dlg);
    verify->setChecked(true);
    auto* help = new QLabel(tr("Create an account on the server with <code>ournotesd useradd NAME</code>. "
                               "Only a sign-in token is stored, not the password."),
                            &dlg);
    help->setWordWrap(true);
    form->addRow(tr("Name:"), name);
    form->addRow(tr("Server URL:"), url);
    form->addRow(tr("Username:"), user);
    form->addRow(tr("Password:"), pass);
    form->addRow(QString(), verify);
    form->addRow(help);
    name->setObjectName("serverName");
    url->setObjectName("serverUrl");
    user->setObjectName("serverUser");
    pass->setObjectName("serverPassword");
    verify->setObjectName("serverVerify");
    auto* about = new QLabel(&dlg);  // what the link does: read before one agrees to it
    about->setObjectName("signInLinkAbout");
    about->setWordWrap(true);
    about->setTextFormat(Qt::PlainText);
    about->hide();
    form->addRow(about);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Sign In"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    std::optional<LoginLink> with;
    auto followLink = [&] {
        const auto text = ss(link->text());
        const bool one = isLoginLink(trim(text));
        with = parseLoginLink(text);
        if (with) {
            url->setText(qs(with->server));
            user->setText(qs(with->user));
            verify->setChecked(with->verifyTls);
            pass->clear();
        }
        for (QWidget* w : {(QWidget*)url, (QWidget*)user, (QWidget*)pass, (QWidget*)verify})
            w->setEnabled(!with);
        pass->setPlaceholderText(with ? tr("not needed") : QString());
        const bool first = AppContext::get().config().targets().empty();
        about->setText(with ? QStringList{signInQuestion(*with), first ? tr("Your library here is synced with that server then.") : QString(),
                                          signInWarning(*with)}.join(' ').simplified()
                            : one ? tr("This link is damaged: copy it again, or make another one.") : QString());
        about->setVisible(!about->text().isEmpty());
        help->setVisible(!with);
        fitHeight(&dlg);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(with || trim(text).empty());
    };
    connect(link, &QLineEdit::textChanged, &dlg, followLink);
    connect(url, &QLineEdit::textChanged, &dlg, [&] {
        if (auto pasted = url->text(); !with && isLoginLink(trim(ss(pasted)))) {  // (into the wrong place: that is where it goes)
            url->clear();
            link->setText(pasted.trimmed());
        }
    });
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        auto u = url->text().trimmed();
        if (!u.contains("://"))
            u = "https://" + u;
        try {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            auto device = QSysInfo::machineHostName();
            auto token = with ? signInWith(*with, ss("OurNotes on " + device)).token
                              : sync::HttpTransport::login(ss(u), ss(user->text().trimmed()), ss(pass->text()),
                                                           ss("OurNotes on " + device), verify->isChecked());
            QApplication::restoreOverrideCursor();
            SyncTarget t;
            t.id = AppContext::get().config().accountId(ss(u), ss(user->text().trimmed()));
            t.kind = "remote";
            t.name = ss(name->text().trimmed().isEmpty() ? QUrl(u).host() : name->text().trimmed());
            for (auto& old : AppContext::get().config().targets())
                if (old.id == t.id && name->text().trimmed().isEmpty())
                    t.name = old.name;
            t.url = ss(u);
            t.username = ss(user->text().trimmed());
            t.token = token;
            t.verifyTls = verify->isChecked();
            auto& cfg = AppContext::get().config();
            cfg.upsertTarget(t);
            if (!cfg.get("/sync/active").is_string())
                cfg.setActiveTarget(t.id);
            cfg.save();
            dlg.accept();
        } catch (const std::exception& e) {
            QApplication::restoreOverrideCursor();
            QMessageBox::warning(&dlg, tr("Sign In"), asPlainText(tr("Could not sign in: %1").arg(qs(e.what()))));
        }
    });
    if (dlg.exec() == QDialog::Accepted) {
        reloadTargets();
        sync_->reloadSettings();
    }
}

void PreferencesDialog::addFolder()
{
    auto dir = QFileDialog::getExistingDirectory(this, tr("Choose a Sync Folder"));
    if (dir.isEmpty())
        return;
    SyncTarget t;
    t.id = randomToken(4);
    t.kind = "local";
    t.name = ss(QFileInfo(dir).fileName().isEmpty() ? dir : QFileInfo(dir).fileName());
    t.path = ss(dir);
    auto& cfg = AppContext::get().config();
    cfg.upsertTarget(t);
    if (!cfg.get("/sync/active").is_string())
        cfg.setActiveTarget(t.id);
    cfg.save();
    reloadTargets();
    sync_->reloadSettings();
}

void PreferencesDialog::save()
{
    auto& cfg = AppContext::get().config();
    if (scale_->isEnabled())  // (else what the environment sets)
        cfg.set("/ui/scale", scale_->currentData().toInt());
    cfg.set("/ui/openPdfIn", ss(openPdf_->currentData().toString()));
    cfg.set("/ui/showSubcollectionItems", subcollections_->isChecked());
    cfg.set("/fulltext/enabled", fulltext_->isChecked());
    cfg.set("/sync/auto", autoSync_->isChecked());
    cfg.set("/sync/intervalMinutes", interval_->value());
    cfg.set("/sync/files", ss(fileMode_->currentData().toString()));
    cfg.save();
    sync_->reloadSettings();
}

} // namespace on::gui
