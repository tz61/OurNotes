# The commands apart from main(), for the tests too
add_library(ournotes_cli STATIC
    extra_commands.cpp
    agent_commands.cpp
    edit_commands.cpp
    annotation_commands.cpp
    mcp_server.cpp
    mcp_http.cpp
    mcp_oauth.cpp
    kept_changes.cpp
    paper_commands.cpp
)
target_link_libraries(ournotes_cli PUBLIC ournotes_core ournotes_sync ournotes_pdf ournotes_formats)
# docs/agents.md, built in for `ournotes-cli guide`: as raw string literals of at most 12000
# bytes each, cut at the end of a line, which the compiler joins. (MSVC takes no single
# literal longer than about 16 KB, and no joined one longer than 64 KB.)
set(_guide "${PROJECT_SOURCE_DIR}/docs/agents.md")
file(READ "${_guide}" _text)
string(LENGTH "${_text}" _length)  # (bytes)
if(_length GREATER 60000)
    message(FATAL_ERROR "docs/agents.md is too long to be built into ournotes-cli (over 60000 bytes)")
endif()
set(OURNOTES_AGENT_GUIDE "")
while(_length GREATER 0)
    if(_length GREATER 12000)
        string(SUBSTRING "${_text}" 0 12000 _piece)
        string(FIND "${_piece}" "\n" _cut REVERSE)
        if(_cut LESS 0)
            message(FATAL_ERROR "docs/agents.md has a line longer than 12000 bytes")
        endif()
        math(EXPR _cut "${_cut} + 1")
        string(SUBSTRING "${_text}" 0 ${_cut} _piece)
        string(SUBSTRING "${_text}" ${_cut} -1 _text)
    else()
        set(_piece "${_text}")
        set(_text "")
    endif()
    if(NOT OURNOTES_AGENT_GUIDE STREQUAL "")
        string(APPEND OURNOTES_AGENT_GUIDE "\n    ")
    endif()
    string(APPEND OURNOTES_AGENT_GUIDE "R\"OURNOTES_GUIDE(${_piece})OURNOTES_GUIDE\"")
    string(LENGTH "${_text}" _length)
endwhile()
configure_file(agent_guide.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/cli/agent_guide.h" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_guide}")
target_include_directories(ournotes_cli PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

add_executable(ournotes-cli main.cpp)
target_link_libraries(ournotes-cli PRIVATE ournotes_cli)
if(WIN32)
    target_link_libraries(ournotes-cli PRIVATE shell32)  # CommandLineToArgvW
    target_link_libraries(ournotes_cli PRIVATE shell32)  # ShellExecuteW (open)
endif()
on_copy_runtime_dlls(ournotes-cli)
install(TARGETS ournotes-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# For AI agents: what OurNotes can do from the command line, beside the programs (at the
# top of the install folder: ~/.local/opt/ournotes, the tar.gz's and the zip's folder;
# build-dmg.sh puts it in OurNotes.app/Contents/Resources)
install(FILES "${PROJECT_SOURCE_DIR}/docs/agents.md" DESTINATION . RENAME AGENTS.md)
