add_library(ournotes_formats STATIC
    bibtex.cpp
    citation.cpp
    common.cpp
    csljson.cpp
    formats.cpp
    http.cpp
    latex_source.cpp
    metadata.cpp
    pdf_metadata.cpp
    ris.cpp
    speech.cpp
    translate.cpp
    updates.cpp
)
target_link_libraries(ournotes_formats PUBLIC ournotes_core ournotes_pdf PRIVATE on_httplib)
