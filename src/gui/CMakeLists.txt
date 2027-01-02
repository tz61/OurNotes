find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg Network)
include(MicroTeX)
include(Speaker)

set(OURNOTES_GUI_SOURCES
    app_context.cpp
    close_shortcut.cpp
    collection_tree.cpp
    colors.cpp
    connector_server.cpp
    continue_reading.cpp
    cover_image.cpp
    even_lines.cpp
    fancy_progress.cpp
    flow_layout.cpp
    formats_actions.cpp
    fulltext_indexer.cpp
    glyphs.cpp
    icons.cpp
    input_methods.cpp
    item_pane.cpp
    items_model.cpp
    library_view.cpp
    link_handler.cpp
    look.cpp
    main_window.cpp
    math_colors.cpp
    math_dialog.cpp
    math_parts.cpp
    math_render.cpp
    math_text.cpp
    memory.cpp
    metadata_progress.cpp
    new_items.cpp
    note_editor.cpp
    note_formula_parts.cpp
    note_html.cpp
    note_layout.cpp
    note_marks.cpp
    note_numbers.cpp
    note_outline.cpp
    note_pictures.cpp
    note_place.cpp
    note_tab.cpp
    note_text.cpp
    preferences.cpp
    read_aloud.cpp
    reading_day.cpp
    reading_timer.cpp
    reading_window.cpp
    recent_reading.cpp
    shift_wheel.cpp
    shortcuts_window.cpp
    search_field.cpp
    sound.cpp
    speaker.cpp
    speaker_google.cpp
    volume_slider.cpp
    voice_trial.cpp
    server_dialogs.cpp
    side_pane.cpp
    signing_in.cpp
    sync_controller.cpp
    sync_history.cpp
    sync_texts.cpp
    storage_window.cpp
    tab_widget.cpp
    tag_selector.cpp
    theme.cpp
    page_colors.cpp
    page_painter.cpp
    comment_sign.cpp
    translation.cpp
    ui_scale.cpp
    update_check.cpp
    wrap_toolbar.cpp
    x11_size_hints.cpp
    reader/annotation_sidebar.cpp
    reader/comment_bubble.cpp
    reader/ink_shapes.cpp
    reader/pdf_view.cpp
    reader/read_aloud_bar.cpp
    reader/picture_source.cpp
    reader/reader_tab.cpp
    reader/render_worker.cpp
    reader/translation_popup.cpp
    rich_text_images.cpp
)

# Everything but main() is a library so tests can drive the widgets.
add_library(ournotes_gui STATIC ${OURNOTES_GUI_SOURCES})
on_embed_file(ournotes_gui "${PROJECT_SOURCE_DIR}/resources/shortcuts.json" on_shortcuts_json)
set_target_properties(ournotes_gui PROPERTIES AUTOMOC ON AUTORCC ON)
on_add_speaker(ournotes_gui)
target_link_libraries(ournotes_gui PUBLIC ournotes_core ournotes_sync ournotes_pdf ournotes_formats Qt6::Widgets Qt6::Svg
    PRIVATE on_microtex Qt6::Network)
# (its private headers are for its very version; without them the lines of notes are less even)
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6GuiPrivate ${Qt6_VERSION} EXACT QUIET)
if(TARGET Qt6::GuiPrivate)
    target_link_libraries(ournotes_gui PRIVATE Qt6::GuiPrivate)
    set_source_files_properties(note_layout.cpp PROPERTIES COMPILE_DEFINITIONS OURNOTES_QT_PRIVATE)
else()
    message(STATUS "Qt's private headers were not found: lines with formulas in notes are laid out by Qt")
endif()
target_compile_definitions(ournotes_gui PRIVATE OURNOTES_MICROTEX_BUILD_RES="${OURNOTES_MICROTEX_RES}")
if(UNIX AND NOT APPLE)
    # X11 window size hints (x11_size_hints.cpp); libxcb is there wherever Qt's xcb plugin is
    find_path(OURNOTES_XCB_INCLUDE_DIR xcb/xcb.h)
    find_library(OURNOTES_XCB_LIBRARY xcb)
    if(OURNOTES_XCB_INCLUDE_DIR AND OURNOTES_XCB_LIBRARY)
        target_compile_definitions(ournotes_gui PRIVATE ON_HAVE_XCB)
        target_include_directories(ournotes_gui PRIVATE "${OURNOTES_XCB_INCLUDE_DIR}")
        target_link_libraries(ournotes_gui PRIVATE "${OURNOTES_XCB_LIBRARY}")
    else()
        message(WARNING "xcb/xcb.h not found (libxcb1-dev): maximized windows may end short of the screen's edge")
    endif()
endif()
if(APPLE)
    target_sources(ournotes_gui PRIVATE mac_fullscreen.mm)
    target_link_libraries(ournotes_gui PRIVATE "-framework AppKit")
endif()

set(OURNOTES_ICON_DIR "${PROJECT_SOURCE_DIR}/resources/icons")
set(OURNOTES_PLATFORM_SOURCES)
if(WIN32)
    list(APPEND OURNOTES_PLATFORM_SOURCES ournotes.rc)
elseif(APPLE)
    set(OURNOTES_PLATFORM_SOURCES "${OURNOTES_ICON_DIR}/ournotes.icns")
    set_source_files_properties("${OURNOTES_ICON_DIR}/ournotes.icns" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()

# The time of the build, for About: written at every build into a file of its own, which only
# the program (not ournotes_gui, so not the tests) is linked with
set(_build_time "${CMAKE_CURRENT_BINARY_DIR}/generated/build_time.cpp")
add_custom_target(ournotes_build_time
    COMMAND "${CMAKE_COMMAND}" "-DOUT=${_build_time}" -P "${PROJECT_SOURCE_DIR}/cmake/BuildTime.cmake"
    BYPRODUCTS "${_build_time}"
    COMMENT "Build time for About"
    VERBATIM)
qt_add_executable(ournotes WIN32 MACOSX_BUNDLE main.cpp resources.qrc "${_build_time}" ${OURNOTES_PLATFORM_SOURCES})
add_dependencies(ournotes ournotes_build_time)
set_target_properties(ournotes PROPERTIES
    AUTORCC ON
    MACOSX_BUNDLE_BUNDLE_NAME OurNotes
    MACOSX_BUNDLE_GUI_IDENTIFIER org.ournotes.OurNotes
    MACOSX_BUNDLE_ICON_FILE ournotes.icns
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
target_link_libraries(ournotes PRIVATE ournotes_gui)
on_copy_runtime_dlls(ournotes)

install(TARGETS ournotes RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)
if(UNIX AND NOT APPLE)
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/ournotes.desktop" "${PROJECT_SOURCE_DIR}/packaging/ournotes-links.desktop" DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES "${OURNOTES_ICON_DIR}/ournotes.svg" DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    install(DIRECTORY "${OURNOTES_ICON_DIR}/hicolor/" DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor)
endif()

# Self-contained installs (the per-user install script, app bundles): copy the Qt
# libraries and plugins next to the application.
option(OURNOTES_DEPLOY_QT "Copy the Qt runtime into the install prefix" OFF)
if(OURNOTES_DEPLOY_QT)
    qt_generate_deploy_app_script(TARGET ournotes OUTPUT_SCRIPT ournotes_deploy_script
        NO_UNSUPPORTED_PLATFORM_ERROR NO_TRANSLATIONS)
    install(SCRIPT "${ournotes_deploy_script}")
    if(WIN32)
        # the Visual C++ runtime, for computers without its redistributable
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
        include(InstallRequiredSystemLibraries)
    endif()
endif()
