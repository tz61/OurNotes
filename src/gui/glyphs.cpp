#include "gui/glyphs.h"

#include <QHash>
#include <QGuiApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QSvgRenderer>

namespace on::gui {

namespace {

// On a 24x24 grid; drawn with a line of 1.8 unless they say otherwise. CUR: the colour.
const QHash<QString, QString>& glyphs()
{
    static const QHash<QString, QString> g = {
        // --- moving about ---------------------------------------------------------------
        {"back", R"(<path d="M15 5l-7 7 7 7"/>)"},
        {"next", R"(<path d="M9 5l7 7-7 7"/>)"},
        {"up", R"(<path d="M5 15l7-7 7 7"/>)"},
        {"down", R"(<path d="M5 9l7 7 7-7"/>)"},
        {"close", R"(<path d="M6 6l12 12M18 6L6 18"/>)"},
        {"check", R"(<path d="M4.500 12.500l5 5L19.500 7"/>)"},
        {"menu", R"(<path d="M4 7h16M4 12h16M4 17h10"/>)"},
        {"more", R"(<circle cx="5.500" cy="12" r="1.7" fill="CUR" stroke="none"/><circle cx="12" cy="12" r="1.7" fill="CUR" stroke="none"/><circle cx="18.500" cy="12" r="1.7" fill="CUR" stroke="none"/>)"},
        {"search", R"(<circle cx="10.800" cy="10.800" r="6.800"/><path d="M15.800 15.800L20.500 20.500"/>)"},
        {"plus", R"(<path d="M12 5v14M5 12h14"/>)"},
        {"info", R"(<circle cx="12" cy="12" r="8.700"/><path d="M12 11.200v5"/><circle cx="12" cy="7.900" r="1.150" fill="CUR" stroke="none"/>)"},
        {"external", R"(<path d="M13.500 4.500h6v6M19.500 4.500L11 13"/><path d="M18 14v4a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h4"/>)"},
        {"sort", R"(<path d="M7.500 5v14M4 15.500L7.500 19l3.500-3.500M16.500 19V5M13 8.500L16.500 5 20 8.500"/>)"},
        {"settings", R"(<path d="M4 7.500h8.500M17.500 7.500H20M4 16.500h2.500M11.500 16.500H20"/><circle cx="15" cy="7.500" r="2.500"/><circle cx="9" cy="16.500" r="2.500"/>)"},
        {"trash", R"(<path d="M4.500 6.500h15M9 6.500V5a1.500 1.500 0 0 1 1.500-1.500h3A1.500 1.500 0 0 1 15 5v1.500M6.500 6.500l.8 12a2 2 0 0 0 2 1.900h5.400a2 2 0 0 0 2-1.900l.8-12M10.200 10.500v6M13.800 10.500v6"/>)"},
        {"copy", R"(<rect x="8.500" y="8.500" width="12" height="12" rx="2.500"/><path d="M15.500 8.500V6A2.500 2.500 0 0 0 13 3.500H6A2.500 2.500 0 0 0 3.500 6v7A2.500 2.500 0 0 0 6 15.500h2.500"/>)"},
        {"share", R"(<path d="M12 15V3.500M8 7l4-3.700L16 7"/><path d="M7.500 11H6.500a2 2 0 0 0-2 2v5.500a2 2 0 0 0 2 2h11a2 2 0 0 0 2-2V13a2 2 0 0 0-2-2h-1"/>)"},
        {"quote", R"(<path d="M4.500 13.500h5v5h-5zM4.500 13.500c0-4 1.300-6.500 4.500-8M14.500 13.500h5v5h-5zM14.500 13.500c0-4 1.300-6.500 4.500-8"/>)"},

        {"tools", R"(<path d="M5.500 8.500h13a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2v-7a2 2 0 0 1 2-2zM8.500 8.300V6.500a2 2 0 0 1 2-2h3a2 2 0 0 1 2 2v1.800M3.700 13.200h16.600M12 11.700v3"/>)"},
        {"history", R"(<path d="M4 5v4.300h4.300M4.300 9.300a8.300 8.300 0 1 1-.6 3.500M12 7.500v4.800l3.200 1.900"/>)"},
        {"differ", R"(<path d="M7.500 4.500v8.500a4 4 0 0 0 4 4h8M4.500 7.500l3-3 3 3M16.500 14l3 3-3 3"/>)"},
        {"merge", R"(<path d="M6.500 4.500v3.500a4 4 0 0 0 4 4h0M17.500 4.500v3.500a4 4 0 0 1-4 4h-3M12 12v7.500M9 16.500l3 3 3-3"/>)"},
        {"round", R"(<circle cx="12" cy="12" r="8.500"/>)"},

        // --- the library ----------------------------------------------------------------
        {"library", R"(<path d="M4.500 4.500v15M9.500 4.500v15M14 5l5.500 14.300"/>)"},
        {"folder", R"(<path d="M3.500 7.500a2 2 0 0 1 2-2h3.700a2 2 0 0 1 1.400.6l1.400 1.400h6.500a2 2 0 0 1 2 2V17a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2z"/>)"},
        {"tag", R"(<path d="M3.800 11.700V5.300a1.500 1.500 0 0 1 1.500-1.500h6.400a2 2 0 0 1 1.400.6l7 7a2 2 0 0 1 0 2.800l-5.900 5.900a2 2 0 0 1-2.800 0l-7-7a2 2 0 0 1-.6-1.400z"/><circle cx="8.200" cy="8.200" r="1.200" fill="CUR" stroke="none"/>)"},
        {"clock", R"(<circle cx="12" cy="12" r="8.700"/><path d="M12 7v5.200l3.300 2"/>)"},
        {"article", R"(<path d="M7.500 3.500h6L18.500 8.500V18.500a2 2 0 0 1-2 2h-9a2 2 0 0 1-2-2V5.500a2 2 0 0 1 2-2zM13.300 3.700v5h5M8.700 12.700h6.600M8.700 16.200h4.300"/>)"},
        {"book", R"(<path d="M5 18.300V5.700a2.200 2.200 0 0 1 2.200-2.200H19v14H7.200A2.200 2.200 0 0 0 5 19.200c0 .8.900 1.300 2 1.300h12v-3"/>)"},
        {"globe", R"(<circle cx="12" cy="12" r="8.700"/><path d="M3.300 12h17.400M12 3.300c2.600 2.500 3.700 5.400 3.700 8.700s-1.100 6.200-3.700 8.700c-2.600-2.500-3.700-5.400-3.700-8.700s1.100-6.200 3.700-8.700z"/>)"},
        {"cap", R"(<path d="M2.500 9.500L12 5l9.500 4.500L12 14zM6.500 11.500V16c0 1.400 2.500 2.500 5.500 2.500s5.500-1.100 5.500-2.500v-4.500M21.500 9.500V15"/>)"},
        {"slides", R"(<path d="M3.500 4.500h17M5 4.500V14a1.500 1.500 0 0 0 1.500 1.500h11A1.500 1.500 0 0 0 19 14V4.500M12 15.500v2.500M8.500 20.500L12 18l3.500 2.500M9 11.500V9.500M12 11.500V8M15 11.500v-1.500"/>)"},
        {"chart", R"(<path d="M4.500 4v14a1.500 1.500 0 0 0 1.500 1.500h14M9 15.500v-3M13 15.500v-7M17 15.500v-5"/>)"},
        {"code", R"(<path d="M8 7.500L3.500 12 8 16.500M16 7.500l4.500 4.500-4.500 4.500M13.700 5l-3.400 14"/>)"},
        {"data", R"(<ellipse cx="12" cy="6" rx="7.500" ry="2.700"/><path d="M4.500 6v12c0 1.500 3.300 2.700 7.500 2.700s7.500-1.200 7.500-2.700V6M4.500 12c0 1.500 3.300 2.700 7.500 2.700s7.500-1.200 7.500-2.700"/>)"},
        {"award", R"(<circle cx="12" cy="9" r="5.500"/><path d="M8.500 13.500L7.300 20.500 12 18l4.700 2.500-1.200-7"/>)"},
        {"media", R"(<rect x="3.500" y="5" width="17" height="14" rx="2.500"/><path d="M10.300 9v6l4.900-3z"/>)"},
        {"mail", R"(<rect x="3.500" y="5" width="17" height="14" rx="2.500"/><path d="M4.500 7.500l6.200 4.700a2.200 2.200 0 0 0 2.600 0l6.200-4.700"/>)"},
        {"note", R"(<path d="M6.500 3.800h11a2.200 2.200 0 0 1 2.200 2.200v7.800L13.800 20.200H6.500A2.200 2.200 0 0 1 4.300 18V6a2.200 2.200 0 0 1 2.200-2.200zM19.500 13.700h-3.700a2 2 0 0 0-2 2V20M8 8.300h8M8 11.800h4"/>)"},
        {"pdf", R"(<path d="M7.500 3.500h6L18.500 8.500V18.500a2 2 0 0 1-2 2h-9a2 2 0 0 1-2-2V5.500a2 2 0 0 1 2-2zM13.300 3.700v5h5"/><path d="M8.800 16.300c1.800-.7 3.300-2.600 3.300-4.600 0-1.100-1.300-1.100-1.300 0 0 2 2.200 3.700 4.200 3.700" stroke-width="1.400"/>)"},
        {"file", R"(<path d="M7.500 3.500h6L18.500 8.500V18.500a2 2 0 0 1-2 2h-9a2 2 0 0 1-2-2V5.500a2 2 0 0 1 2-2zM13.300 3.700v5h5"/>)"},
        {"link", R"(<path d="M10 14a4 4 0 0 0 5.700 0l3.200-3.200a4 4 0 0 0-5.700-5.700l-1.400 1.400"/><path d="M14 10a4 4 0 0 0-5.700 0l-3.200 3.200a4 4 0 0 0 5.700 5.700l1.400-1.400"/>)"},

        // --- sync, the account ------------------------------------------------------------
        {"sync", R"(<path d="M4.300 11a7.900 7.900 0 0 1 13.900-4l1.800 2M20 4.500V9h-4.500M19.700 13a7.900 7.900 0 0 1-13.900 4L4 15M4 19.500V15h4.500"/>)"},
        {"cloud", R"(<path d="M7 18.500a4.500 4.500 0 0 1-.6-8.960 6 6 0 0 1 11.500 1.100A4 4 0 0 1 17.500 18.500z"/>)"},
        {"cloud-down", R"(<path d="M8 17H7a4.300 4.300 0 0 1-.6-8.560 6 6 0 0 1 11.500 1.100A3.800 3.800 0 0 1 17.500 17H16M12 11.500V20M9 17.300l3 3 3-3"/>)"},
        {"cloud-alert", R"(<path d="M7.500 17.500H7a4.300 4.300 0 0 1-.6-8.560 6 6 0 0 1 11.500 1.100A3.800 3.800 0 0 1 17.500 17.500h-1M12 11.500v5"/><circle cx="12" cy="19.700" r="1.100" fill="CUR" stroke="none"/>)"},
        {"cloud-check", R"(<path d="M7 18.500a4.500 4.500 0 0 1-.6-8.960 6 6 0 0 1 11.500 1.100A4 4 0 0 1 17.500 18.500z"/><path d="M9.300 13.500l2 2 3.500-3.700"/>)"},
        {"server", R"(<rect x="3.500" y="4" width="17" height="6.500" rx="2"/><rect x="3.500" y="13.500" width="17" height="6.500" rx="2"/><path d="M7.300 7.250h.01M7.300 16.750h.01" stroke-width="2.200"/>)"},
        {"user", R"(<circle cx="12" cy="8" r="4"/><path d="M4.500 20c.6-3.700 3.600-6 7.500-6s6.900 2.300 7.500 6"/>)"},
        {"scan", R"(<path d="M4 8.500V6a2 2 0 0 1 2-2h2.500M15.500 4H18a2 2 0 0 1 2 2v2.500M20 15.500V18a2 2 0 0 1-2 2h-2.500M8.500 20H6a2 2 0 0 1-2-2v-2.500"/><path d="M8.500 8.500h3v3h-3zM15.500 8.500v3M8.500 15.500h3M15.500 14.500v1"/>)"},
        {"key", R"(<circle cx="8" cy="15.500" r="4"/><path d="M10.900 12.600L19.500 4M16 7.500l2.700 2.700M13.300 10.200l1.700 1.700"/>)"},
        {"devices", R"(<rect x="3.500" y="4.500" width="11" height="15" rx="2.200"/><path d="M8 16.700h2M17.500 9.500v7M14.500 13h6"/>)"},
        {"lock", R"(<rect x="5" y="10.500" width="14" height="10" rx="2.500"/><path d="M8 10.500V7.500a4 4 0 0 1 8 0v3"/>)"},
        {"shield", R"(<path d="M12 3.500l7 2.500v5.500c0 4.500-3 7.500-7 9-4-1.500-7-4.500-7-9V6z"/><path d="M9 12l2.200 2.200L15.200 10"/>)"},
        {"eye", R"(<path d="M2.800 12C4.800 8 8.100 5.800 12 5.800s7.200 2.200 9.200 6.200c-2 4-5.300 6.200-9.200 6.200S4.800 16 2.800 12z"/><circle cx="12" cy="12" r="2.900"/>)"},
        {"eye-off", R"(<path d="M9.500 6.100A9.700 9.700 0 0 1 12 5.800c3.900 0 7.200 2.200 9.200 6.200a13 13 0 0 1-2.400 3.300M6.300 7.700A12.300 12.300 0 0 0 2.800 12c2 4 5.300 6.200 9.200 6.200a9.500 9.500 0 0 0 4.500-1.100M4 4l16 16"/>)"},
        {"leave", R"(<path d="M10 4.500H6.500a2 2 0 0 0-2 2v11a2 2 0 0 0 2 2H10M15 8l4.500 4-4.500 4M19 12H10"/>)"},
        {"download", R"(<path d="M12 4v11M7.500 11l4.500 4.500 4.500-4.500M4.500 19.500h15"/>)"},

        // --- reading ----------------------------------------------------------------------
        {"moon", R"(<path d="M20 14.300A8.500 8.500 0 0 1 9.700 4 8.500 8.500 0 1 0 20 14.300z"/>)"},
        {"sun", R"(<circle cx="12" cy="12" r="4"/><path d="M12 3v1.500M12 19.500V21M3 12h1.500M19.500 12H21M5.600 5.600l1.100 1.100M17.300 17.300l1.100 1.100M5.600 18.400l1.100-1.100M17.300 6.700l1.100-1.100"/>)"},
        {"auto", R"(<circle cx="12" cy="12" r="8.500"/><path d="M12 3.500a8.500 8.500 0 0 1 0 17z" fill="CUR"/>)"},
        {"contents", R"(<path d="M9 6h11M9 12h11M9 18h11"/><path d="M4.500 6h.01M4.500 12h.01M4.500 18h.01" stroke-width="2.400"/>)"},
        {"pages", R"(<rect x="4" y="4" width="6.700" height="7" rx="1.500"/><rect x="13.300" y="4" width="6.700" height="7" rx="1.500"/><rect x="4" y="14" width="6.700" height="6" rx="1.500"/><rect x="13.300" y="14" width="6.700" height="6" rx="1.500"/>)"},
        {"goto", R"(<path d="M6.500 3.500h6L17 8v4M12.300 3.700v4.500H17M11 20.500H6.500a2 2 0 0 1-2-2V5.500a2 2 0 0 1 2-2M12.500 16.500h7.500M17 13.500l3 3-3 3"/>)"},
        {"read-aloud", R"(<path d="M4 9.500v5h3.500L12 18.500v-13L7.500 9.500z"/><path d="M15 9a4.200 4.200 0 0 1 0 6M17.500 6.300a8 8 0 0 1 0 11.400"/>)"},
        {"play", R"(<path d="M8.500 5.500l10 6.500-10 6.500z" fill="CUR"/>)"},
        {"pause", R"(<path d="M8.500 6v12M15.500 6v12" stroke-width="3.200"/>)"},
        {"sentence-back", R"(<path d="M18 6.500L10 12l8 5.500z" fill="CUR"/><path d="M6.500 6.500v11" stroke-width="2.200"/>)"},
        {"sentence-on", R"(<path d="M6 6.500l8 5.500-8 5.500z" fill="CUR"/><path d="M17.500 6.500v11" stroke-width="2.200"/>)"},
        {"fit", R"(<path d="M4 4.500v15M20 4.500v15M7.500 9h9M7.500 12h9M7.500 15h5.500"/>)"},
        {"undo", R"(<path d="M8 5L4 9l4 4M4.500 9H14a5.500 5.500 0 0 1 0 11h-3.500"/>)"},
        {"redo", R"(<path d="M16 5l4 4-4 4M19.500 9H10a5.500 5.500 0 0 0 0 11h3.500"/>)"},
        {"comment", R"(<path d="M6 4.500h12a2.500 2.500 0 0 1 2.500 2.500v7a2.500 2.500 0 0 1-2.500 2.500h-5.500L8 20.500v-4H6A2.500 2.500 0 0 1 3.500 14V7A2.500 2.500 0 0 1 6 4.500zM8 9h8M8 12.300h5"/>)"},
        {"hand", R"(<path d="M8.500 12.500V6a1.500 1.500 0 0 1 3 0v5M11.500 10.500V4.500a1.500 1.500 0 0 1 3 0v6M14.500 11V6.500a1.500 1.500 0 0 1 3 0V14c0 4-2 6.700-5.700 6.700-2.700 0-4.100-1.200-5.500-3.700L4 13.200c-.8-1.600 1-2.900 2.300-1.700l2.200 2.300"/>)"},
        {"cursor", R"(<path d="M5.500 4.500l5 14.500 2.300-6.200 6.200-2.300z"/>)"},
        {"highlight", R"(<path d="M9.500 13.500l-2 2.500.5 1.500-2.500 3h4l1.500-1.300 1.500.3 2.500-2M9.500 13.500l5.500 5M9.500 13.500L16.300 4.600a1.800 1.800 0 0 1 2.700-.2l.9.900a1.800 1.800 0 0 1-.1 2.600L15 18.500"/>)"},
        {"underline", R"(<path d="M7 4.500v6.300a5 5 0 0 0 10 0V4.500M5.500 20h13"/>)"},
        {"pen", R"(<path d="M4.500 19.500l1-4.500L16.200 4.300a1.900 1.900 0 0 1 2.700 0l.8.8a1.900 1.900 0 0 1 0 2.700L9 18.500zM14 6.500L17.500 10"/>)"},
        {"line", R"(<path d="M5 18.500L19 5.500"/>)"},
        {"arrow", R"(<path d="M5 18.500L17.200 6.300"/><path d="M11.200 6.300H17.700v6.500"/>)"},
        {"eraser", R"(<path d="M9 19.500l-4.400-4.400a2 2 0 0 1 0-2.800l8-8a2 2 0 0 1 2.800 0l4.300 4.300a2 2 0 0 1 0 2.800L12 19.500M9 19.500h11M8.700 8.300l7 7"/>)"},
        {"text", R"(<path d="M5 7.500V5h14v2.500M12 5v14M9 19h6"/>)"},
        {"text-smaller", R"(<path d="M4 18l4.500-11.500L13 18M5.500 14.300h6M15.500 9h5"/>)"},
        {"text-larger", R"(<path d="M3 18.500L8.500 4.500l5.500 14M4.900 14h7.200M15.500 8h6M18.500 5v6"/>)"},
        {"picture", R"(<rect x="3.500" y="4.500" width="17" height="15" rx="2.500"/><circle cx="8.700" cy="9.500" r="1.600"/><path d="M4 17l4.300-4 3.200 2.900 4-4.400 4.800 4.500"/>)"},
        {"insert", R"(<rect x="3.800" y="3.800" width="16.400" height="16.400" rx="4"/><path d="M12 8v8M8 12h8"/>)"},
        {"paste", R"(<rect x="5" y="5" width="14" height="15.500" rx="2.500"/><path d="M9 5a1.500 1.500 0 0 1 1.500-1.500h3A1.500 1.500 0 0 1 15 5v1.500H9zM8.500 11.500h7M8.500 15.500h4.500"/>)"},
        {"translate", R"(<path d="M4 6h9M8.500 4v2M11 6c-.7 3.500-3 6.300-6.500 8M6 9c1.200 2 3 3.700 5.200 4.700M12.500 20l4-9.500 4 9.500M13.800 17h5.400"/>)"},
        // --- writing ----------------------------------------------------------------------
        {"bold", R"(<path d="M7.500 5h5.300a3.400 3.400 0 0 1 0 6.900H7.500zM7.500 11.900h6.200a3.550 3.550 0 0 1 0 7.100H7.500z" stroke-width="2.200"/>)"},
        {"italic", R"(<path d="M10.500 5h6.500M7 19h6.500M14 5l-4 14"/>)"},
        {"strike", R"(<path d="M16.800 7.300C16 5.700 14.300 4.800 12 4.800c-2.700 0-4.600 1.300-4.600 3.500 0 1.400.8 2.400 2.300 3M4.500 12h15M7 16.200c.8 1.900 2.600 3 5 3 2.900 0 4.900-1.400 4.900-3.700 0-.5-.1-1-.3-1.400"/>)"},
        {"heading", R"(<path d="M6 5v14M17 5v14M6 12h11"/>)"},
        {"numbers", R"(<path d="M10 6h10M10 12h10M10 18h10"/><path d="M4 5l1.500-1v5M3.800 15.300c.2-.8.800-1.200 1.500-1.200.9 0 1.500.5 1.500 1.300 0 1.400-3 2-3 4h3.100" stroke-width="1.500"/>)"},
        {"formula", R"(<path d="M17.500 7.500V5H6.500l6 7-6 7h11v-2.500"/>)"},
        {"table", R"(<rect x="4" y="5" width="16" height="14" rx="2"/><path d="M4 10h16M10.700 10v9"/>)"},
        {"outline", R"(<path d="M4 5.500h12M8 10h12M8 14.500h8M4 19h10"/>)"},
        {"minus", R"(<path d="M6 12h12"/>)"},
        {"colour", R"(<path d="M7 15L12 4l5 11M8.700 11.300h6.600"/><path d="M5.500 20h13" stroke-width="2.600"/>)"},
        {"width-1", R"(<path d="M5 12h14" stroke-width="1.500"/>)"},
        {"width-2", R"(<path d="M5 12h14" stroke-width="3"/>)"},
        {"width-3", R"(<path d="M6 12h12" stroke-width="5.500"/>)"},
    };
    return g;
}

} // namespace

QImage glyph(const QString& name, const QColor& color, QSize size)
{
    auto body = glyphs().value(name);
    if (body.isEmpty())
        return {};
    QString svg = R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="CUR" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">)"
                  + body + "</svg>";
    svg.replace("CUR", color.name());
    QSvgRenderer renderer(svg.toUtf8());
    QImage image(size.isEmpty() ? QSize(24, 24) : size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setOpacity(color.alphaF());
    renderer.render(&p, QRectF(QPointF(0, 0), image.size()));
    p.end();
    return image.copy();  // (one that was painted on keeps what painted it, larger than itself)
}

QStringList glyphNames() { return glyphs().keys(); }

namespace {

class GlyphEngine : public QIconEngine {
public:
    explicit GlyphEngine(QString name) : name_(std::move(name)) {}
    void paint(QPainter* p, const QRect& rect, QIcon::Mode mode, QIcon::State) override
    {
        const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1;
        const int side = std::min(rect.width(), rect.height());
        const QRectF at(rect.x() + (rect.width() - side) / 2.0, rect.y() + (rect.height() - side) / 2.0, side, side);
        const auto group = mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active;
        p->drawImage(at, glyph(name_, QGuiApplication::palette().color(group, QPalette::ButtonText), (QSizeF(side, side) * dpr).toSize()));
    }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap out(size);
        out.fill(Qt::transparent);
        QPainter p(&out);
        paint(&p, QRect(QPoint(0, 0), size), mode, state);
        return out;
    }
    QIconEngine* clone() const override { return new GlyphEngine(name_); }

private:
    QString name_;
};

} // namespace

QIcon glyphIcon(const QString& name) { return QIcon(new GlyphEngine(name)); }

} // namespace on::gui
