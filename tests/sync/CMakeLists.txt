on_add_test(test_sync
    test_store.cpp
    test_local_transport.cpp
    test_http.cpp
    test_engine_e2e.cpp
    LIBS ournotes_sync ournotes_formats)
