# The app for phones and tablets, driven with touches on an off-screen window.
find_package(Qt6 REQUIRED COMPONENTS Quick QuickControls2 Test)
add_executable(test_mobile test_mobile.cpp)
set_target_properties(test_mobile PROPERTIES AUTOMOC ON)
target_include_directories(test_mobile PRIVATE "${CMAKE_SOURCE_DIR}/tests")
target_link_libraries(test_mobile PRIVATE on_doctest ournotes_mobile ournotes_mobileplugin Qt6::Test)
qt_import_qml_plugins(test_mobile)
add_test(NAME test_mobile COMMAND test_mobile)
set_tests_properties(test_mobile PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
