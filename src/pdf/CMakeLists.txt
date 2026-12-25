add_library(ournotes_pdf STATIC document.cpp spoken_text.cpp)
target_link_libraries(ournotes_pdf PUBLIC ournotes_core PRIVATE MuPDF::MuPDF)
