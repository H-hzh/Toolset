cmake_minimum_required(VERSION 3.16)
project(Toolset LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(CTest)
set(CMAKE_AUTOMOC ON)

# Output directory
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# --- Qt ---
find_package(Qt5 COMPONENTS Core Gui Widgets Network QUIET)
if(NOT Qt5_FOUND)
    find_package(Qt6 COMPONENTS Core Gui Widgets Network REQUIRED)
    set(QT_LIBS Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network)
else()
    set(QT_LIBS Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network)
endif()

# --- OpenCV (optional) ---
set(USE_OPENCV OFF)
if(WIN32 AND EXISTS "D:/opencv/build")
    set(OpenCV_DIR "D:/opencv/build" CACHE PATH "OpenCV build directory")
    find_package(OpenCV QUIET)
    if(OpenCV_FOUND)
        set(USE_OPENCV ON)
        message(STATUS "OpenCV found: ${OpenCV_VERSION}")
    endif()
endif()

# --- Sources ---
set(SOURCES
    src/main.cpp
    src/core/aiextractor.cpp
    src/core/aiprofilemanager.cpp
    src/core/curveanalyzer.cpp
    src/core/curveextractor.cpp
    src/core/copyservice.cpp
    src/core/copyworker.cpp
    src/core/videocurvecontroller.cpp
    src/core/videocurveworker.cpp
    src/ui/curveanalysispage.cpp
    src/ui/curvedisplaywidget.cpp
    src/ui/historydetaildialog.cpp
    src/ui/listpanel.cpp
    src/ui/mainwindow.cpp
    src/ui/progressdialog.cpp
)

set(HEADERS
    src/core/aiextractor.h
    src/core/aiprofilemanager.h
    src/common/opencvhelper.h
    src/common/pathutils.h
    src/core/curveanalyzer.h
    src/core/curvemodel.h
    src/core/curveextractor.h
    src/core/copyplan.h
    src/core/copyservice.h
    src/core/copyworker.h
    src/core/videocurvecontroller.h
    src/core/videocurveworker.h
    src/ui/curveanalysispage.h
    src/ui/curvedisplaywidget.h
    src/ui/historydetaildialog.h
    src/ui/listpanel.h
    src/ui/mainwindow.h
    src/ui/progressdialog.h
)

add_executable(${PROJECT_NAME} ${SOURCES} ${HEADERS})

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/common
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui
)

target_link_libraries(${PROJECT_NAME} PRIVATE ${QT_LIBS})

if(BUILD_TESTING)
    add_executable(CurveAnalyzerRegressionTests
        tests/curveanalyzer_regression.cpp
        src/core/curveanalyzer.cpp
        src/core/curveanalyzer.h
        src/core/curvemodel.h
    )
    target_include_directories(CurveAnalyzerRegressionTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    )
    target_link_libraries(CurveAnalyzerRegressionTests PRIVATE ${QT_LIBS})
    add_test(NAME CurveAnalyzerRegressionTests COMMAND CurveAnalyzerRegressionTests)
endif()

# --- OpenCV linking ---
if(USE_OPENCV)
    target_compile_definitions(${PROJECT_NAME} PRIVATE USE_OPENCV)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${OpenCV_LIBS})
    target_include_directories(${PROJECT_NAME} PRIVATE ${OpenCV_INCLUDE_DIRS})

    # Synthetic regression tests for HSV seam handling and invalid coordinate geometry.
    include(CTest)
    if(BUILD_TESTING)
        add_executable(CurveExtractorRegressionTests
            tests/curveextractor_regression.cpp
            src/core/curveextractor.cpp
            src/core/curveextractor.h
            src/core/curvemodel.h
        )
        target_include_directories(CurveExtractorRegressionTests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
            ${CMAKE_CURRENT_SOURCE_DIR}/src/core
            ${OpenCV_INCLUDE_DIRS}
        )
        target_compile_definitions(CurveExtractorRegressionTests PRIVATE USE_OPENCV)
        target_link_libraries(CurveExtractorRegressionTests PRIVATE ${QT_LIBS} ${OpenCV_LIBS})
        add_test(NAME CurveExtractorRegressionTests COMMAND CurveExtractorRegressionTests)
    endif()

    # Copy OpenCV DLLs to output directory
    if(WIN32)
        file(GLOB OPENCV_DLLS "${OpenCV_DIR}/x64/vc16/bin/*.dll")
        foreach(DLL ${OPENCV_DLLS})
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DLL} $<TARGET_FILE_DIR:${PROJECT_NAME}>
            )
        endforeach()
    endif()
endif()
