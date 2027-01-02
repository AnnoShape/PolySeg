cmake_minimum_required(VERSION 3.20)

# Single source of the application version: bump it here to cut a release
# (DEVELOPMENT.md, "Cutting a release"); polyseg_version.h is generated from it.
project(PolySeg
    VERSION 1.0.0
    DESCRIPTION "Secure offline polygon annotation tool for instance segmentation datasets"
    LANGUAGES CXX
)

# Set C++17 standard (matching CONFIG += c++17 strict_c++ from qmake)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)

option(POLYSEG_BUILD_TESTS "Build the unit tests (needs the external/googletest submodule)" ON)

# Fail before any download when the test framework submodule is not checked out
if(POLYSEG_BUILD_TESTS AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/googletest/CMakeLists.txt")
    message(FATAL_ERROR
        "external/googletest is missing (git submodule not checked out).\n"
        "Run:  git submodule update --init\n"
        "or configure without tests:  -DPOLYSEG_BUILD_TESTS=OFF"
    )
endif()

# Sanitizers (GCC/Clang), e.g. -DPOLYSEG_SANITIZE=address,undefined; see
# DEVELOPMENT.md. Set for the whole tree before any target exists, so the
# libraries, the application, the tests and the bundled spdlog and googletest
# are all instrumented. The first undefined behaviour report aborts the test.
set(POLYSEG_SANITIZE "" CACHE STRING
    "Comma-separated sanitizers to build with (GCC/Clang), e.g. address,undefined")
if(POLYSEG_SANITIZE)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR "POLYSEG_SANITIZE needs GCC or Clang")
    endif()
    message(STATUS "Sanitizers enabled: ${POLYSEG_SANITIZE}")
    add_compile_options(
        -fsanitize=${POLYSEG_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${POLYSEG_SANITIZE})
endif()

# Find Qt6 components (matching QT += core gui network widgets)
# Set CMAKE_PREFIX_PATH to help find Qt6 in common locations
if(NOT Qt6_FOUND AND NOT CMAKE_PREFIX_PATH)
    # Try common Qt installation paths
    if(UNIX AND NOT APPLE)
        list(APPEND CMAKE_PREFIX_PATH
            "/usr/lib/cmake"
            "/usr/lib64/cmake"
            "/opt/qt6"
            "$ENV{HOME}/Qt/6.8.3/gcc_64"
            "$ENV{HOME}/Qt/*/gcc_64"
        )
    elseif(APPLE)
        list(APPEND CMAKE_PREFIX_PATH
            "/opt/homebrew/lib/cmake"
            "/usr/local/lib/cmake"
            "$ENV{HOME}/Qt/6.8.3/clang_64"
        )
    elseif(WIN32)
        list(APPEND CMAKE_PREFIX_PATH
            "$ENV{HOME}/Qt/6.8.3/msvc2019_64"
            "$ENV{HOME}/Qt/6.8.3/mingw_64"
            "C:/Qt/6.8.3/msvc2019_64"
            "C:/Qt/6.8.3/mingw_64"
        )
    endif()
endif()

find_package(Qt6 COMPONENTS Core Gui Widgets Network Concurrent)

if(NOT Qt6_FOUND)
    message(FATAL_ERROR
        "Qt6 not found. Please install Qt6 or set CMAKE_PREFIX_PATH to your Qt6 installation.\n"
        "For example:\n"
        "  cmake -DCMAKE_PREFIX_PATH=/path/to/Qt/6.8.3/gcc_64 ..\n"
        "or set the Qt6_DIR variable:\n"
        "  cmake -DQt6_DIR=/path/to/Qt/6.8.3/gcc_64/lib/cmake/Qt6 ..\n"
        "or install Qt6 system-wide:\n"
        "  sudo apt install qt6-base-dev qt6-tools-dev  # Ubuntu/Debian\n"
        "  brew install qt6  # macOS with Homebrew"
    )
endif()

# Qt6 policies (if needed, uncomment and adjust version-specific policies)
# qt_policy(SET QTP0001 NEW)

# Include directories (matching INCLUDEPATH += src)
include_directories(src)

# Collect all source files
set(POLYSEG_SOURCES
    src/main.cpp
    src/mainwindow.cpp
    src/modelcomparisondialog.cpp
    src/modeldownloadmanager.cpp
    src/modelregistrationdialog.cpp
    src/polygoncanvas.cpp
    src/qtadapter.cpp
    src/projectconfig.cpp
    src/imageextensions.cpp
    src/trainingdataset.cpp
    src/trainingrun.cpp
    src/projectcreator.cpp
    src/newprojectdialog.cpp
    src/pythonenvironmentmanager.cpp
    src/settingstabbase.cpp
    src/projectsettingstab.cpp
    src/classguidelinewindow.cpp
    src/aimodelsettingstab.cpp
    src/importexportsettingstab.cpp
    src/settingsdialog.cpp
    src/shortcuteditdialog.cpp
    src/shortcuthelp.cpp
    src/shortcutssettingstab.cpp
    src/aipluginmanager.cpp
    src/datasetexportrequest.cpp
    src/labelimportdialog.cpp
    src/classlookup.cpp
    src/imagelistmodel.cpp
    src/edgelevelbar.cpp
    src/polygonsimplify.cpp
    src/imagestateicon.cpp
    src/imageresume.cpp
    src/imagelistdock.cpp
    src/objectlist.cpp
    src/pluginwizard.cpp
    src/builtinplugins.cpp
    src/plugincommand.cpp
    src/pluginrunner.cpp
    src/pluginserveprotocol.cpp
    src/pluginservesession.cpp
    src/batchdetectcontroller.cpp
    src/batchreport.cpp
    src/oneshotpluginsession.cpp
    src/plugintrust.cpp
    src/plugintrustdialog.cpp
    src/edgedetector.cpp
    src/edgeassist.cpp
    src/edgefieldbuilder.cpp
    src/edgeassistdialogs.cpp
    src/interpolationdialog.cpp
    src/labelinterpolation.cpp
    src/viewtransform.cpp
    src/imagenavigator.cpp
    src/imageremoval.cpp
    src/pluginpoints.cpp
    src/metadataimporter.cpp
    src/thermalpalette.cpp
    src/datafileimport.cpp
    src/flirimage.cpp
    src/numericpng.cpp
    src/npyfile.cpp
    src/numerictiff.cpp
    src/rawdata.cpp
    src/displaypalette.cpp
    src/displaycolours.cpp
    src/displayrangedialog.cpp
    src/colourbar.cpp
    src/gradientedit.cpp
    src/paletteeditor.cpp
    src/metadataimportsettingsdialog.cpp
    src/wizardpages/welcomepage.cpp
    src/wizardpages/pluginselectionpage.cpp
    src/wizardpages/custompluginpage.cpp
    src/wizardpages/modelselectionpage.cpp
    src/wizardpages/modelselectionpage_detectron2.cpp
    src/wizardpages/modelselectionpage_smp.cpp
    src/wizardpages/pretrainedmodelpage.cpp
    src/wizardpages/pretrainedmodelpage_detectron2.cpp
    src/wizardpages/pretrainedmodelpage_smp.cpp
    src/wizardpages/downloadpage.cpp
    src/wizardpages/configurationpage.cpp
    src/wizardpages/customconfigurationpage.cpp
    src/wizardpages/summarypage.cpp
    src/wizardpages/environmentpage.cpp
)

# Collect all headers
set(POLYSEG_HEADERS
    src/mainwindow.h
    src/modelcomparisondialog.h
    src/modeldownloadmanager.h
    src/modelregistrationdialog.h
    src/polygoncanvas.h
    src/projectconfig.h
    src/imageextensions.h
    src/trainingdataset.h
    src/trainingrun.h
    src/projectcreator.h
    src/newprojectdialog.h
    src/pythonenvironmentmanager.h
    src/settingstabbase.h
    src/projectsettingstab.h
    src/classguidelinewindow.h
    src/aimodelsettingstab.h
    src/importexportsettingstab.h
    src/settingsdialog.h
    src/shortcuteditdialog.h
    src/shortcutssettingstab.h
    src/aipluginmanager.h
    src/datasetexportrequest.h
    src/labelimportdialog.h
    src/classlookup.h
    src/imagelistmodel.h
    src/edgelevelbar.h
    src/polygonsimplify.h
    src/imagestateicon.h
    src/imageresume.h
    src/imagelistdock.h
    src/objectlist.h
    src/pluginwizard.h
    src/builtinplugins.h
    src/plugincommand.h
    src/pluginrunner.h
    src/pluginserveprotocol.h
    src/pluginservesession.h
    src/batchdetectcontroller.h
    src/batchreport.h
    src/oneshotpluginsession.h
    src/plugintrust.h
    src/plugintrustdialog.h
    src/edgedetector.h
    src/edgeassist.h
    src/edgefieldbuilder.h
    src/edgeassistdialogs.h
    src/interpolationdialog.h
    src/labelinterpolation.h
    src/importedimagename.h
    src/navigationkeys.h
    src/viewfiltersummary.h
    src/imagenavigator.h
    src/imageremoval.h
    src/unlabeledsearch.h
    src/viewtransform.h
    src/pluginpoints.h
    src/metadataimporter.h
    src/thermalpalette.h
    src/datafileimport.h
    src/flirimage.h
    src/numericpng.h
    src/npyfile.h
    src/numerictiff.h
    src/pixelvalues.h
    src/rawdata.h
    src/displaypalette.h
    src/displaycolours.h
    src/displayrangedialog.h
    src/colourbar.h
    src/gradientedit.h
    src/paletteeditor.h
    src/metadataimportsettingsdialog.h
    src/wizardpages/welcomepage.h
    src/wizardpages/pluginselectionpage.h
    src/wizardpages/custompluginpage.h
    src/wizardpages/modelselectionpage.h
    src/wizardpages/modelselectionpage_detectron2.h
    src/wizardpages/modelselectionpage_smp.h
    src/wizardpages/pretrainedmodelpage.h
    src/wizardpages/pretrainedmodelpage_detectron2.h
    src/wizardpages/pretrainedmodelpage_smp.h
    src/wizardpages/downloadpage.h
    src/wizardpages/configurationpage.h
    src/wizardpages/customconfigurationpage.h
    src/wizardpages/summarypage.h
    src/wizardpages/environmentpage.h
)

# Collect all UI files
set(POLYSEG_UI_FILES
    src/mainwindow.ui
    src/settingsdialog.ui
    src/aimodelsettingstab.ui
    src/projectsettingstab.ui
    src/importexportsettingstab.ui
    src/shortcutssettingstab.ui
    src/shortcuteditdialog.ui
    src/modelcomparisondialog.ui
    src/modelregistrationdialog.ui
    src/metadataimportsettingsdialog.ui
    src/wizardpages/welcomepage.ui
    src/wizardpages/pluginselectionpage.ui
    src/wizardpages/custompluginpage.ui
    src/wizardpages/modelselectionpage.ui
    src/wizardpages/modelselectionpage_detectron2.ui
    src/wizardpages/modelselectionpage_smp.ui
    src/wizardpages/pretrainedmodelpage.ui
    src/wizardpages/pretrainedmodelpage_detectron2.ui
    src/wizardpages/pretrainedmodelpage_smp.ui
    src/wizardpages/downloadpage.ui
    src/wizardpages/configurationpage.ui
    src/wizardpages/customconfigurationpage.ui
    src/wizardpages/summarypage.ui
)

# Qt resource files
set(POLYSEG_RESOURCES
    resources/resources.qrc
)

# Enable Qt's automoc, autouic, and autorcc
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
# Cross-compiling uses the rcc of the host Qt, which may compress with zstd
# although the target Qt (the Windows packages) cannot read it.
if(NOT QT_FEATURE_zstd)
    set(CMAKE_AUTORCC_OPTIONS --no-zstd)
endif()

# spdlog for structured logging: by default the pinned release is fetched and
# statically compiled into PolySeg_lib, so every build uses the same version.
# Offline builds: -DPOLYSEG_USE_SYSTEM_SPDLOG=ON with an installed package, or
# -DFETCHCONTENT_SOURCE_DIR_SPDLOG=<local copy>.
option(POLYSEG_USE_SYSTEM_SPDLOG "Use an installed spdlog if find_package finds one" OFF)
if(POLYSEG_USE_SYSTEM_SPDLOG)
    find_package(spdlog 1.9 CONFIG QUIET)
endif()
if(spdlog_FOUND)
    message(STATUS "Using installed spdlog ${spdlog_VERSION} (${spdlog_DIR})")
else()
    if(POLYSEG_USE_SYSTEM_SPDLOG)
        message(WARNING "POLYSEG_USE_SYSTEM_SPDLOG=ON but no installed spdlog 1.9+ was found; "
                        "falling back to FetchContent (needs network)")
    endif()
    message(STATUS "Using spdlog v1.15.3 via FetchContent")
    include(FetchContent)
    FetchContent_Declare(
        spdlog
        GIT_REPOSITORY https://github.com/gabime/spdlog.git
        GIT_TAG        v1.15.3
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(spdlog)
endif()

# Version header generated from project(VERSION). The short git hash is
# appended when the source is a git checkout (.git is a directory, or a
# file in worktrees); a tarball builds without it, also when unpacked
# inside another repository.
set(POLYSEG_GIT_HASH "")
find_package(Git QUIET)
if(GIT_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE POLYSEG_GIT_HASH
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE polyseg_git_result
    )
    if(NOT polyseg_git_result EQUAL 0)
        set(POLYSEG_GIT_HASH "")
    endif()
    # Re-run configure when HEAD moves, so the hash does not go stale.
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --absolute-git-dir
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE polyseg_git_dir
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(polyseg_git_dir AND EXISTS "${polyseg_git_dir}/logs/HEAD")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${polyseg_git_dir}/logs/HEAD")
    endif()
endif()
set(POLYSEG_VERSION_DISPLAY_SUFFIX "")
if(POLYSEG_GIT_HASH)
    set(POLYSEG_VERSION_DISPLAY_SUFFIX " (${POLYSEG_GIT_HASH})")
endif()
configure_file(src/polyseg_version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/polyseg_version.h @ONLY)

add_library(polyseg_version INTERFACE)
target_include_directories(polyseg_version INTERFACE ${CMAKE_CURRENT_BINARY_DIR}/generated)

# Atomic (QSaveFile based) writes of user data files, file stamps and backup
# names for external change detection; QtCore only
add_library(atomicfile STATIC
    src/atomicfile.cpp
    src/atomicfile.h
    src/filestamp.cpp
    src/filestamp.h
)

target_include_directories(atomicfile PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(atomicfile PUBLIC
    Qt6::Core
)

# Label file I/O and review state; QtCore only so it can be tested without widgets
add_library(labelstore STATIC
    src/labelstore.cpp
    src/labelstore.h
    src/classidrewrite.cpp
    src/classidrewrite.h
)

target_include_directories(labelstore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(labelstore PUBLIC
    Qt6::Core
    segcore
    atomicfile
)

# Dataset export (normalized .txt, boxes, COCO JSON, PNG masks); no widgets, QtGui for images
add_library(datasetexport STATIC
    src/datasetexporter.cpp
    src/datasetexporter.h
    src/datasetexportoptions.h
)

target_include_directories(datasetexport PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(datasetexport PUBLIC
    Qt6::Core
    Qt6::Gui
    labelstore
    segcore
)

# Import of COCO, YOLO and LabelMe labels; no widgets, QtGui only for image sizes
add_library(datasetimport STATIC
    src/datasetimporter.cpp
    src/datasetimporter.h
)

target_include_directories(datasetimport PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(datasetimport PUBLIC
    Qt6::Core
    Qt6::Gui
    labelstore
    segcore
    edgefit
)

# Class annotation guidelines (example image paths and copies); QtCore only
add_library(classguidelines STATIC
    src/classguidelines.cpp
    src/classguidelines.h
)

target_include_directories(classguidelines PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(classguidelines PUBLIC
    Qt6::Core
    atomicfile
)

# Create a library with core functionality (excluding main.cpp for testability)
set(POLYSEG_LIB_SOURCES ${POLYSEG_SOURCES})
list(REMOVE_ITEM POLYSEG_LIB_SOURCES src/main.cpp)

add_library(PolySeg_lib
    ${POLYSEG_LIB_SOURCES}
    ${POLYSEG_HEADERS}
    ${POLYSEG_UI_FILES}
    ${POLYSEG_RESOURCES}
)

# Include directories
target_include_directories(PolySeg_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/libs
)

# Link Qt libraries to the library
target_link_libraries(PolySeg_lib PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Concurrent
    imgproc
    segcore
    edgefit
    labelstore
    atomicfile
    datasetexport
    datasetimport
    classguidelines
    spdlog::spdlog
)

# Create the main PolySeg executable
add_executable(PolySeg
    src/main.cpp
)

if(WIN32)
    # GUI subsystem (no console window), icon and version information
    set_target_properties(PolySeg PROPERTIES WIN32_EXECUTABLE ON)
    if(MINGW)
        enable_language(RC)
    endif()
    configure_file(resources/windows/polyseg.rc.in
        ${CMAKE_CURRENT_BINARY_DIR}/generated/polyseg.rc @ONLY)
    target_sources(PolySeg PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated/polyseg.rc)
endif()

# Link the library to the executable
target_link_libraries(PolySeg PRIVATE
    PolySeg_lib
    polyseg_version
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
)

# Compiler-specific warning flags (matching qmake configuration)
set(POLYSEG_COMPILE_OPTIONS "")
set(POLYSEG_COMPILE_DEFINITIONS "")

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    list(APPEND POLYSEG_COMPILE_OPTIONS
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wnon-virtual-dtor
        -Wold-style-cast
        -Wcast-align
        -Wunused
        -Woverloaded-virtual
        -Wnull-dereference
        -Wdouble-promotion
        -Wfloat-conversion
        -Wformat=2
        -Wimplicit-fallthrough
    )

    # GCC-specific warnings (when not using Clang)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        list(APPEND POLYSEG_COMPILE_OPTIONS
            -Wduplicated-cond
            -Wduplicated-branches
            -Wlogical-op
        )
    endif()
elseif(MSVC)
    list(APPEND POLYSEG_COMPILE_OPTIONS
        /W4
        /permissive-
    )
endif()

# Configuration-specific flags
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        list(APPEND POLYSEG_COMPILE_OPTIONS
            -g3
            -fno-omit-frame-pointer
        )
    elseif(MSVC)
        list(APPEND POLYSEG_COMPILE_OPTIONS /Zi)
    endif()
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        list(APPEND POLYSEG_COMPILE_OPTIONS -O2)
    elseif(MSVC)
        list(APPEND POLYSEG_COMPILE_OPTIONS /O2)
    endif()
    list(APPEND POLYSEG_COMPILE_DEFINITIONS NDEBUG)
endif()

# Apply compile options to both library and executable
target_compile_options(atomicfile PRIVATE ${POLYSEG_COMPILE_OPTIONS})
target_compile_definitions(atomicfile PRIVATE ${POLYSEG_COMPILE_DEFINITIONS})
target_compile_options(labelstore PRIVATE ${POLYSEG_COMPILE_OPTIONS})
target_compile_definitions(labelstore PRIVATE ${POLYSEG_COMPILE_DEFINITIONS})
target_compile_options(datasetexport PRIVATE ${POLYSEG_COMPILE_OPTIONS})
target_compile_definitions(datasetexport PRIVATE ${POLYSEG_COMPILE_DEFINITIONS})
target_compile_options(datasetimport PRIVATE ${POLYSEG_COMPILE_OPTIONS})
target_compile_definitions(datasetimport PRIVATE ${POLYSEG_COMPILE_DEFINITIONS})
target_compile_options(classguidelines PRIVATE ${POLYSEG_COMPILE_OPTIONS})
target_compile_definitions(classguidelines PRIVATE ${POLYSEG_COMPILE_DEFINITIONS})
target_compile_options(PolySeg_lib PRIVATE ${POLYSEG_COMPILE_OPTIONS})
target_compile_definitions(PolySeg_lib PRIVATE ${POLYSEG_COMPILE_DEFINITIONS})
target_compile_options(PolySeg PRIVATE ${POLYSEG_COMPILE_OPTIONS})
target_compile_definitions(PolySeg PRIVATE ${POLYSEG_COMPILE_DEFINITIONS})

# Code Coverage Configuration
option(ENABLE_COVERAGE "Enable code coverage reporting" OFF)

if(ENABLE_COVERAGE AND NOT POLYSEG_BUILD_TESTS)
    message(FATAL_ERROR "ENABLE_COVERAGE=ON requires POLYSEG_BUILD_TESTS=ON")
endif()

if(ENABLE_COVERAGE)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        # Applied to POLYSEG_COVERAGE_TARGETS once libs/ is added (below).
        set(COVERAGE_FLAGS --coverage -fprofile-arcs -ftest-coverage)

        message(STATUS "Code coverage enabled")

        # Find gcov/llvm-cov
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU")
            find_program(GCOV_PATH gcov)
            if(GCOV_PATH)
                message(STATUS "Found gcov: ${GCOV_PATH}")
            endif()
        elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            find_program(LLVM_COV_PATH llvm-cov)
            if(LLVM_COV_PATH)
                message(STATUS "Found llvm-cov: ${LLVM_COV_PATH}")
            endif()
        endif()
    else()
        message(WARNING "Code coverage only supported for GCC and Clang")
    endif()
endif()

add_subdirectory(libs/imgproc)
add_subdirectory(libs/segcore)
add_subdirectory(libs/edgefit)

if(POLYSEG_BUILD_TESTS)
    enable_testing()
    # Test framework only: not part of the installed application
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    add_subdirectory(external/googletest)
    add_subdirectory(tests)
endif()

# Documentation screenshot generator (tools/screenshots/README.md); not part of the
# default build, CI or the installed application.
option(POLYSEG_BUILD_SCREENSHOTS "Build the documentation screenshot generator" OFF)
if(POLYSEG_BUILD_SCREENSHOTS)
    find_package(Qt6 COMPONENTS Test REQUIRED)
    add_executable(PolySeg_screenshots tools/screenshots/screenshots.cpp)
    target_link_libraries(PolySeg_screenshots PRIVATE PolySeg_lib Qt6::Test)
    target_compile_options(PolySeg_screenshots PRIVATE ${POLYSEG_COMPILE_OPTIONS})
    target_compile_definitions(PolySeg_screenshots PRIVATE ${POLYSEG_COMPILE_DEFINITIONS})
endif()

# Coverage: instrument the application and libraries, run every test via
# ctest and report on src/ and libs/ (tests and third-party code excluded).
# Every first-party compiled library belongs in this list (imgproc is
# header-only and is measured through the targets that include it).
set(POLYSEG_COVERAGE_TARGETS
    PolySeg_lib
    atomicfile
    labelstore
    datasetexport
    datasetimport
    classguidelines
    segcore
    edgefit
)

if(ENABLE_COVERAGE AND (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
    foreach(target IN LISTS POLYSEG_COVERAGE_TARGETS)
        target_compile_options(${target} PRIVATE ${COVERAGE_FLAGS})
        # PUBLIC so every executable linking the library links the runtime.
        target_link_options(${target} PUBLIC --coverage)
    endforeach()

    find_program(LCOV_PATH lcov)
    find_program(GENHTML_PATH genhtml)

    if(LCOV_PATH AND GENHTML_PATH)
        set(LCOV_IGNORE --ignore-errors mismatch,unused)
        add_custom_target(coverage
            COMMAND ${LCOV_PATH} --directory . --zerocounters
            COMMAND ${LCOV_PATH} --directory . --capture --initial --output-file coverage_base.info ${LCOV_IGNORE}
            COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
            COMMAND ${LCOV_PATH} --directory . --capture --output-file coverage_test.info ${LCOV_IGNORE}
            COMMAND ${LCOV_PATH} --add-tracefile coverage_base.info --add-tracefile coverage_test.info --output-file coverage.info ${LCOV_IGNORE}
            COMMAND ${LCOV_PATH} --extract coverage.info '${CMAKE_SOURCE_DIR}/src/*' '${CMAKE_SOURCE_DIR}/libs/*' --output-file coverage_project.info ${LCOV_IGNORE}
            COMMAND ${GENHTML_PATH} coverage_project.info --output-directory coverage_html
            COMMAND echo "Coverage report generated in coverage_html/index.html"
            WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
            DEPENDS PolySeg_tests segcore_tests edgefit_tests polygoncanvas_tests edgeassist_tests
                    ui_smoke_tests atomicfile_tests labelstore_tests datasetexport_tests
                    classguidelines_tests datasetimport_tests
            COMMENT "Generating code coverage report (src/ and libs/)"
        )
    else()
        message(STATUS "lcov or genhtml not found, coverage target not available")
    endif()
endif()

# Installation rules (GNUInstallDirs layout; docs/building.md).
# Documentation and licenses go to share/doc/PolySeg, example plugins to
# share/PolySeg/examples/plugins, desktop integration to share/applications,
# share/metainfo and share/icons/hicolor. On Windows the prefix is the application folder:
# PolySeg.exe at the top, next to doc/, examples/ and palettes/ (the Qt
# libraries are added by tools/build_windows_zip.sh).
if(WIN32)
    set(POLYSEG_BIN_DIR .)
    set(POLYSEG_DOC_DIR doc)
    set(POLYSEG_DATA_DIR .)
else()
    set(POLYSEG_BIN_DIR ${CMAKE_INSTALL_BINDIR})
    set(POLYSEG_DOC_DIR ${CMAKE_INSTALL_DATADIR}/doc/PolySeg)
    set(POLYSEG_DATA_DIR ${CMAKE_INSTALL_DATADIR}/PolySeg)
endif()

if(WIN32 OR (UNIX AND NOT ANDROID))
    install(TARGETS PolySeg
        RUNTIME DESTINATION ${POLYSEG_BIN_DIR}
    )
endif()

install(FILES LICENSE NOTICE THIRD-PARTY-LICENSES.md README.md
    DESTINATION ${POLYSEG_DOC_DIR}
)

# The manual README.md links to
install(DIRECTORY docs/
    DESTINATION ${POLYSEG_DOC_DIR}/docs
    FILES_MATCHING
        PATTERN "*.md"
        PATTERN "*.png"
        PATTERN "*.gif"
)

install(DIRECTORY examples/plugins/
    DESTINATION ${POLYSEG_DATA_DIR}/examples/plugins
    FILES_MATCHING
        PATTERN "*.py"
        PATTERN "*.txt"
        PATTERN "*.json"
        PATTERN "__pycache__" EXCLUDE
)

# Built-in palettes (also compiled in), as templates for user and project palette files
install(DIRECTORY resources/palettes/
    DESTINATION ${POLYSEG_DATA_DIR}/palettes
    FILES_MATCHING PATTERN "*.json"
)

if(UNIX AND NOT APPLE AND NOT ANDROID)
    install(FILES resources/linux/polyseg.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
    )
    install(FILES resources/linux/io.gitlab.lustachowicz.PolySeg.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo
    )
    install(FILES resources/icons/polyseg.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
    )
    install(FILES resources/icons/polyseg-256.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
        RENAME polyseg.png
    )
endif()

# Licenses of the fetched spdlog and its bundled {fmt} (both statically linked,
# SPDLOG_FMT_EXTERNAL is off). An installed spdlog ships its licenses with the
# distribution package, so there is no source tree to copy them from.
if(spdlog_SOURCE_DIR)
    install(FILES ${spdlog_SOURCE_DIR}/LICENSE
        DESTINATION ${POLYSEG_DOC_DIR}/licenses
        RENAME spdlog-LICENSE.txt
    )
    install(FILES ${spdlog_SOURCE_DIR}/include/spdlog/fmt/bundled/fmt.license.rst
        DESTINATION ${POLYSEG_DOC_DIR}/licenses
        RENAME fmt-LICENSE.txt
    )
endif()
