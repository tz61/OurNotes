add_library(ournotes_core STATIC
    config.cpp
    formula_tag.cpp
    fulltext.cpp
    hash.cpp
    library.cpp
    links.cpp
    login_link.cpp
    net.cpp
    note_markdown.cpp
    passages.cpp
    qr_code.cpp
    reading_log.cpp
    schema.cpp
    sqlite.cpp
    util.cpp
    zotero_importer.cpp
    sync/engine.cpp
    sync/history.cpp
    sync/protocol.cpp
)
on_embed_file(ournotes_core "${PROJECT_SOURCE_DIR}/resources/schema.json" on_schema_json)
on_embed_file(ournotes_core "${PROJECT_SOURCE_DIR}/resources/tex_commands.txt" on_tex_commands)

target_include_directories(ournotes_core PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
    "${PROJECT_BINARY_DIR}/generated")
target_link_libraries(ournotes_core PUBLIC on_json on_sqlite3 Threads::Threads)
if(WIN32)
    target_link_libraries(ournotes_core PUBLIC bcrypt)
elseif(APPLE)
    target_link_libraries(ournotes_core PUBLIC "-framework CoreFoundation")
endif()
