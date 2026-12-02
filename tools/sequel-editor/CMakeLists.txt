cmake_minimum_required(VERSION 3.21)
project(WZ2120_Sequel_Editor LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Core Widgets OpenGL OpenGLWidgets)
add_executable(wz2120_sequel_editor WIN32 src/main.cpp src/DataManager.h src/DataManager.cpp src/PieViewerWidget.h src/PieViewerWidget.cpp src/MainWindow.h src/MainWindow.cpp)
target_link_libraries(wz2120_sequel_editor PRIVATE Qt6::Core Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets opengl32)

add_custom_command(TARGET wz2120_sequel_editor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "C:/Games/warzone2100_source/SequelStudio"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:wz2120_sequel_editor>" "C:/Games/warzone2100_source/SequelStudio/wz2120_sequel_editor.exe"
)
