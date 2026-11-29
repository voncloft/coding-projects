cmake_minimum_required(VERSION 3.21)

project(Todolist VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

qt_standard_project_setup()

qt_add_executable(todolist
    assets/resources.qrc
    src/EditableLabel.cpp
    src/EditableLabel.h
    src/MainWindow.cpp
    src/MainWindow.h
    src/NotebookWindow.cpp
    src/NotebookWindow.h
    src/TodoItemWidget.cpp
    src/TodoItemWidget.h
    src/main.cpp
)

target_link_libraries(todolist PRIVATE Qt6::Widgets)

option(BUILD_TESTING "Build Todo List regression tests" OFF)
if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(todolist-tests
        tests/TodoListTest.cpp
        src/EditableLabel.cpp
        src/EditableLabel.h
        src/MainWindow.cpp
        src/MainWindow.h
        src/NotebookWindow.cpp
        src/NotebookWindow.h
        src/TodoItemWidget.cpp
        src/TodoItemWidget.h
    )
    target_include_directories(todolist-tests PRIVATE src)
    target_link_libraries(todolist-tests PRIVATE Qt6::Widgets Qt6::Test)
    add_test(NAME todolist-tests COMMAND todolist-tests)
    set_tests_properties(todolist-tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
