# The app for phones and tablets (Android, iOS): a touch interface in QML over the same
# library, sync and PDF code as the desktop's. It also builds and runs on a desktop, for
# its tests (tests/mobile).
find_package(Qt6 6.9 REQUIRED COMPONENTS Quick QuickControls2 Svg Widgets)
qt_standard_project_setup(REQUIRES 6.9)
include(MicroTeX)
include(Speaker)

# From the desktop's interface: what draws or syncs without its windows
set(_shared app_context colors comment_sign cover_image even_lines fulltext_indexer glyphs icons look math_colors math_render math_text memory new_items note_html note_layout note_marks note_numbers note_place note_text page_colors page_painter read_aloud reading_day reading_timer recent_reading rich_text_images signing_in sound speaker speaker_google voice_trial sync_controller sync_texts theme
    translation reader/picture_source reader/ink_shapes)
list(TRANSFORM _shared PREPEND "${PROJECT_SOURCE_DIR}/src/gui/")
list(TRANSFORM _shared APPEND ".cpp")
add_library(ournotes_mobile_shared STATIC ${_shared})
set_target_properties(ournotes_mobile_shared PROPERTIES AUTOMOC ON)
on_add_speaker(ournotes_mobile_shared)
target_link_libraries(ournotes_mobile_shared PUBLIC ournotes_core ournotes_sync ournotes_pdf ournotes_formats Qt6::Widgets Qt6::Svg
    PRIVATE on_microtex)

qt_add_library(ournotes_mobile STATIC)
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(ournotes_mobile
    URI OurNotesMobile
    VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/OurNotesMobile"
    SOURCES
        accounts.cpp accounts.h
        adder.cpp adder.h
        app.cpp app.h
        beside.cpp beside.h
        code_scanner.cpp code_scanner.h
        covers.cpp covers.h
        formula_text.cpp formula_text.h
        item_fields.cpp
        items_model.cpp items_model.h
        keyboard.cpp keyboard.h
        link_inbox.cpp link_inbox.h
        note_editing.cpp note_editing.h
        packed_image.cpp packed_image.h
        page_images.cpp page_images.h
        page_items.cpp page_items.h
        page_renderer.cpp page_renderer.h
        reader.cpp reader.h
        server_side.cpp server_side.h
        session.cpp session.h
        share.cpp share.h
        setup.cpp setup.h
        swipe_back.cpp swipe_back.h
        tools.cpp tools.h
        touch_area.cpp touch_area.h
        translator.cpp translator.h
        voices.cpp voices.h
    QML_FILES
        qml/Main.qml
        qml/LanguageSheet.qml
        qml/VoiceSheet.qml
        qml/Widths.qml
        qml/LibraryPage.qml
        qml/LibraryPanel.qml
        qml/LinkCard.qml
        qml/ItemPage.qml
        qml/EditPage.qml
        qml/FormulaDialog.qml
        qml/Name.qml qml/NotePage.qml
        qml/ReaderPage.qml
        qml/ReaderLists.qml
        qml/SettingsPage.qml
        qml/CodePage.qml
        qml/ConflictsPage.qml
        qml/DuplicatesPage.qml
        qml/HistoryPage.qml
        qml/Nothing.qml
        qml/ReadingPage.qml
        qml/RunPage.qml
        qml/ScrollPage.qml
        qml/StoragePage.qml
        qml/ToolsPage.qml
        qml/Slim.qml
        qml/Theme.qml
        qml/AppPage.qml
        qml/AskDialog.qml
        qml/Brightness.qml qml/Slide.qml qml/Volume.qml qml/Card.qml
        qml/CardRow.qml qml/Chip.qml
        qml/Cover.qml
        qml/Dots.qml
        qml/Field.qml
        qml/FilingSheet.qml
        qml/Float.qml
        qml/Icon.qml
        qml/IconButton.qml
        qml/ListRow.qml
        qml/Paces.qml
        qml/PartRow.qml
        qml/PillButton.qml
        qml/PopMenu.qml
        qml/MenuRow.qml
        qml/SearchField.qml
        qml/Segments.qml
        qml/Sheet.qml
        qml/TextDialog.qml
        qml/Toggle.qml
        qml/TopList.qml
        qml/TranslationCard.qml
        qml/TopBar.qml)
if(IOS)
    target_sources(ournotes_mobile PRIVATE ios/code_scanner.mm ios/edit_menu.mm ios/home_line.mm ios/keyboard.mm ios/photo_picker.mm ios/screen_buffers.mm ios/screen_rate.mm ios/share.mm ios/system_translation.mm ios/top_controller.h photo_picker.h)
    set_source_files_properties(ios/code_scanner.mm ios/edit_menu.mm ios/home_line.mm ios/keyboard.mm ios/photo_picker.mm ios/screen_buffers.mm ios/screen_rate.mm ios/share.mm ios/system_translation.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc" SKIP_PRECOMPILE_HEADERS ON)
    target_link_libraries(ournotes_mobile PUBLIC "-framework AVFoundation" "-framework IOSurface" "-framework PhotosUI" "-framework UniformTypeIdentifiers" "-framework UIKit")
    # The system's translation is for Swift only; a library of its own, that Qt's tools leave alone
    enable_language(Swift)
    add_library(ournotes_system_translation STATIC ios/translate.swift)
    set_target_properties(ournotes_system_translation PROPERTIES XCODE_ATTRIBUTE_SWIFT_VERSION 5.0 AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
        COMPILE_OPTIONS ""  # (the C++ compiler's)
        XCODE_ATTRIBUTE_SWIFT_OBJC_INTERFACE_HEADER_NAME "")
    target_link_libraries(ournotes_mobile PUBLIC ournotes_system_translation "-L$(SDKROOT)/usr/lib/swift"
        "-weak_framework Translation" "-weak_framework _Translation_SwiftUI")
endif()
target_include_directories(ournotes_mobile PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ournotes_mobile PUBLIC ournotes_mobile_shared ournotes_formats Qt6::Quick Qt6::QuickControls2)
# (its private headers are for its very version; without them a little more is held behind other apps)
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6GuiPrivate ${Qt6_VERSION} EXACT QUIET)
if(TARGET Qt6::GuiPrivate)
    target_link_libraries(ournotes_mobile PRIVATE Qt6::GuiPrivate)
    set_source_files_properties(setup.cpp PROPERTIES COMPILE_DEFINITIONS OURNOTES_QT_PRIVATE)
    target_link_libraries(ournotes_mobile_shared PRIVATE Qt6::GuiPrivate)
    set_source_files_properties("${PROJECT_SOURCE_DIR}/src/gui/note_layout.cpp" PROPERTIES COMPILE_DEFINITIONS OURNOTES_QT_PRIVATE)
endif()

# Certificate authorities (Mozilla's, as curl publishes them): a phone has none OpenSSL finds
set(_cacert "${CMAKE_BINARY_DIR}/mobile-files/cacert.pem")
set(OURNOTES_CACERT "" CACHE FILEPATH "A cacert.pem to use instead of downloading one")
if(OURNOTES_CACERT)
    configure_file("${OURNOTES_CACERT}" "${_cacert}" COPYONLY)
else()
    file(DOWNLOAD https://curl.se/ca/cacert-2026-12-03.pem "${_cacert}"
        EXPECTED_HASH SHA256=e356a5219f234da64b8589947e3a6f1ed9fc0906358c8d354d804bf3c0ff2f12)
endif()
file(GLOB_RECURSE _microtex RELATIVE "${OURNOTES_MICROTEX_RES}" "${OURNOTES_MICROTEX_RES}/*" "${OURNOTES_MICROTEX_RES}/.*")
set(_microtex_files)
foreach(file ${_microtex})
    set_source_files_properties("${OURNOTES_MICROTEX_RES}/${file}" PROPERTIES QT_RESOURCE_ALIAS "microtex/${file}")
    list(APPEND _microtex_files "${OURNOTES_MICROTEX_RES}/${file}")
endforeach()
set_source_files_properties("${_cacert}" PROPERTIES QT_RESOURCE_ALIAS cacert.pem)
qt_add_resources(ournotes_mobile ournotes_mobile_files PREFIX "/ournotes/files" FILES ${_microtex_files} "${_cacert}")

# The time of the build, for the settings page: written at every build (as for the desktop's
# About), into a file that only the program is linked with
set(_build_time "${CMAKE_CURRENT_BINARY_DIR}/generated/build_time.cpp")
add_custom_target(ournotes_app_build_time
    COMMAND "${CMAKE_COMMAND}" "-DOUT=${_build_time}" -P "${PROJECT_SOURCE_DIR}/cmake/BuildTime.cmake"
    BYPRODUCTS "${_build_time}"
    COMMENT "Build time for the settings page"
    VERBATIM)
# (nothing for moc in it: with Xcode, moc looked for it before it was written)
set_source_files_properties("${_build_time}" PROPERTIES SKIP_AUTOGEN ON)
qt_add_executable(ournotes_app MANUAL_FINALIZATION main.cpp "${_build_time}")
add_dependencies(ournotes_app ournotes_app_build_time)
target_link_libraries(ournotes_app PRIVATE ournotes_mobile ournotes_mobileplugin)
string(REPLACE "." ";" _v "${PROJECT_VERSION}")
list(GET _v 0 _major)
list(GET _v 1 _minor)
list(GET _v 2 _patch)
math(EXPR _code "${_major} * 1000000 + ${_minor} * 1000 + ${_patch}")
set_target_properties(ournotes_app PROPERTIES
    OUTPUT_NAME OurNotes
    QT_ANDROID_PACKAGE_NAME org.ournotes.app
    QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
    QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
    QT_ANDROID_VERSION_CODE "${_code}"
    QT_ANDROID_LEGACY_PACKAGING TRUE  # (compressed in the package: half the download)
    QT_ANDROID_MIN_SDK_VERSION 28
    QT_ANDROID_TARGET_SDK_VERSION 36)
if(IOS)
    set(OURNOTES_BUNDLE_ID org.ournotes.app CACHE STRING "The iOS app's identifier")
    set(_assets "${CMAKE_CURRENT_SOURCE_DIR}/ios/Assets.xcassets")
    target_sources(ournotes_app PRIVATE "${_assets}")
    set_source_files_properties("${_assets}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(ournotes_app PROPERTIES
        LINKER_LANGUAGE CXX  # (not Swift, for the part of it that is: its driver does not take the C++ compiler's options)
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "${OURNOTES_BUNDLE_ID}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${OURNOTES_BUNDLE_ID}"
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon)
endif()
qt_finalize_executable(ournotes_app)
