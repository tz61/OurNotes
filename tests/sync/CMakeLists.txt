on_add_test(test_sync
    test_store.cpp
    test_local_transport.cpp
    test_http.cpp
    test_engine_e2e.cpp
    LIBS ournotes_sync)
if(TARGET ournotes_formats)  # (not where the server is built alone)
    target_link_libraries(test_sync PRIVATE ournotes_formats)
    target_compile_definitions(test_sync PRIVATE ON_TESTS_FORMATS)
endif()
