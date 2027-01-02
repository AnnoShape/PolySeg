# Unit tests for PolySeg

set(POLYSEG_TEST_SOURCES
    projectconfig_test.cpp
    projectcreator_test.cpp
    metadataimporter_test.cpp
    datafileimport_test.cpp
    flirimage_test.cpp
    numericpng_test.cpp
    npyfile_test.cpp
    numerictiff_test.cpp
    rawdata_test.cpp
    thermalpalette_test.cpp
    edgeassist_lookup_test.cpp
    unlabeledsearch_test.cpp
    imagenavigator_test.cpp
    imageremoval_test.cpp
    viewtransform_test.cpp
    viewfiltersummary_test.cpp
    classlookup_test.cpp
    imageresume_test.cpp
    projectconfig_export_test.cpp
    plugincommand_test.cpp
    pluginserveprotocol_test.cpp
    plugintrust_test.cpp
    edgeassist_subpixel_test.cpp
    pluginpoints_test.cpp
    imageextensions_test.cpp
    trainingdataset_test.cpp
    builtinplugins_test.cpp
    batchreport_test.cpp
)

add_executable(PolySeg_tests ${POLYSEG_TEST_SOURCES})

target_link_libraries(PolySeg_tests PRIVATE
    gtest_main
    PolySeg_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
)

target_include_directories(PolySeg_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

# Apply coverage flags if enabled
if(ENABLE_COVERAGE AND (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
    target_compile_options(PolySeg_tests PRIVATE ${COVERAGE_FLAGS})
    target_link_libraries(PolySeg_tests PRIVATE ${COVERAGE_FLAGS})
endif()

# Project file fixtures (tests/data/projectconfig/*.polyseg).
target_compile_definitions(PolySeg_tests PRIVATE
    POLYSEG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    # Options the example plugins accept; compared with the arguments the wizard writes.
    POLYSEG_EXAMPLE_PLUGIN_ARGS="${CMAKE_CURRENT_SOURCE_DIR}/plugins/example_plugin_args.json"
    POLYSEG_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

add_test(NAME PolySeg_unit_tests COMMAND PolySeg_tests)

add_executable(segcore_tests
    segcore/history_test.cpp
    segcore/types_test.cpp
    segcore/geometry_test.cpp
    segcore/rings_test.cpp
    segcore/interpolate_test.cpp
    segcore/shared_edges_test.cpp
    segcore/normalized_format_serializer_test.cpp
    segcore/coco_serializer_test.cpp
    segcore/display_test.cpp
    segcore/annotation_set_test.cpp
    segcore/mask_polygons_test.cpp
    segcore/rasterize_test.cpp
    segcore/project_test.cpp
)

target_link_libraries(segcore_tests PRIVATE gtest_main segcore)

target_include_directories(segcore_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME segcore_unit_tests COMMAND segcore_tests)

add_executable(edgefit_tests
    edgefit/canny_test.cpp
    edgefit/edge_field_test.cpp
    edgefit/isolines_test.cpp
    edgefit/livewire_test.cpp
    edgefit/temperature_file_test.cpp
    edgefit/format_compat_test.cpp
    edgefit/temperature_stats_test.cpp
    edgefit/value_region_test.cpp
)

target_link_libraries(edgefit_tests PRIVATE gtest_main edgefit segcore)
target_compile_options(edgefit_tests PRIVATE ${POLYSEG_COMPILE_OPTIONS})

target_include_directories(edgefit_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME edgefit_unit_tests COMMAND edgefit_tests)

# LabelStore links QtCore and segcore only: no widgets, no QApplication.
add_executable(labelstore_tests
    labelstore_test.cpp
)

target_link_libraries(labelstore_tests PRIVATE gtest_main labelstore)

target_include_directories(labelstore_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME labelstore_unit_tests COMMAND labelstore_tests)

# Class id usage and rewriting in label files; part of the labelstore library.
add_executable(classidrewrite_tests
    classidrewrite_test.cpp
)

target_link_libraries(classidrewrite_tests PRIVATE gtest_main labelstore)

target_include_directories(classidrewrite_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME classidrewrite_unit_tests COMMAND classidrewrite_tests)

# Atomic write helper: QtCore only.
add_executable(atomicfile_tests
    atomicfile_test.cpp
    filestamp_test.cpp
)

target_link_libraries(atomicfile_tests PRIVATE gtest_main atomicfile)

target_include_directories(atomicfile_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME atomicfile_unit_tests COMMAND atomicfile_tests)

# Dataset export links QtCore, QtGui, LabelStore and segcore: no widgets.
add_executable(datasetexport_tests
    datasetexporter_test.cpp
)

target_link_libraries(datasetexport_tests PRIVATE gtest_main datasetexport)

target_include_directories(datasetexport_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME datasetexport_unit_tests COMMAND datasetexport_tests)

# Label import links QtCore, QtGui, LabelStore, segcore and edgefit: no widgets.
add_executable(datasetimport_tests
    datasetimporter_test.cpp
)

target_link_libraries(datasetimport_tests PRIVATE gtest_main datasetimport)

target_include_directories(datasetimport_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME datasetimport_unit_tests COMMAND datasetimport_tests)

# Class guideline paths and example image copies: QtCore only.
add_executable(classguidelines_tests
    classguidelines_test.cpp
)

target_link_libraries(classguidelines_tests PRIVATE gtest_main classguidelines)

target_include_directories(classguidelines_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

if(ENABLE_COVERAGE AND (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
    target_link_libraries(classguidelines_tests PRIVATE ${COVERAGE_FLAGS})
endif()

add_test(NAME classguidelines_unit_tests COMMAND classguidelines_tests)

find_package(Qt6 COMPONENTS Test REQUIRED)

add_executable(polygoncanvas_tests
    polygoncanvas_test.cpp
    edgeassistdialogs_test.cpp
    navigationkeys_test.cpp
)

target_link_libraries(polygoncanvas_tests PRIVATE
    gtest
    gmock
    PolySeg_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)

target_include_directories(polygoncanvas_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
    ${CMAKE_SOURCE_DIR}/external/googletest/googlemock/include
)

add_test(NAME polygoncanvas_unit_tests COMMAND polygoncanvas_tests)

set_tests_properties(polygoncanvas_unit_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(edgeassist_tests
    qt_test_main.cpp
    edgeassist_test.cpp
    edgeassist_settings_test.cpp
    edgefieldbuilder_test.cpp
    edgedetector_test.cpp
)

target_link_libraries(edgeassist_tests PRIVATE
    gtest
    PolySeg_lib
    Qt6::Core
    Qt6::Gui
)

target_include_directories(edgeassist_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

if(ENABLE_COVERAGE AND (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
    target_link_libraries(edgeassist_tests PRIVATE ${COVERAGE_FLAGS})
endif()

add_test(NAME edgeassist_unit_tests COMMAND edgeassist_tests)

set_tests_properties(edgeassist_unit_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

# AIPluginManager file writes (.meta from plugin output, approve). Needs a
# QApplication for QPixmap; runs with the offscreen platform.
add_executable(aipluginmanager_tests
    aipluginmanager_test.cpp
    aipluginmanager_runner_test.cpp
)
# QProcessPluginRunner tests run /bin/sh scripts.
if(UNIX)
    target_sources(aipluginmanager_tests PRIVATE pluginrunner_test.cpp)
endif()

target_link_libraries(aipluginmanager_tests PRIVATE
    gtest
    PolySeg_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)

target_include_directories(aipluginmanager_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME aipluginmanager_unit_tests COMMAND aipluginmanager_tests)

set_tests_properties(aipluginmanager_unit_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    SKIP_RETURN_CODE 77
    TIMEOUT 60
)

# QProcessPluginServeSession against a fake serve plugin built here (no
# interpreter needed) and BatchDetectController with a fake session. Needs an
# event loop; runs offscreen.
add_executable(fake_serve_plugin plugins/fake_serve_plugin.cpp)
target_link_libraries(fake_serve_plugin PRIVATE Qt6::Core)
target_compile_options(fake_serve_plugin PRIVATE ${POLYSEG_COMPILE_OPTIONS})

# Stands in for python3 in the environment setup tests (venv, pip, imports).
add_executable(fake_python plugins/fake_python.cpp)
target_compile_options(fake_python PRIVATE ${POLYSEG_COMPILE_OPTIONS})

add_executable(pluginservesession_tests
    qt_test_main.cpp
    pluginservesession_test.cpp
    batchdetectcontroller_test.cpp
    pythonenvironmentmanager_test.cpp
    modeldownloadmanager_test.cpp
)
# These tests drive /bin/sh and POSIX signals (kill, pid_t).
if(UNIX)
    target_sources(pluginservesession_tests PRIVATE
        oneshotpluginsession_test.cpp
        trainingrun_test.cpp
    )
endif()

target_link_libraries(pluginservesession_tests PRIVATE
    gtest
    PolySeg_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Test
)

target_include_directories(pluginservesession_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

target_compile_definitions(pluginservesession_tests PRIVATE
    FAKE_SERVE_PLUGIN="$<TARGET_FILE:fake_serve_plugin>"
    FAKE_PYTHON="$<TARGET_FILE:fake_python>"
)
add_dependencies(pluginservesession_tests fake_serve_plugin fake_python)

if(ENABLE_COVERAGE AND (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
    target_link_libraries(pluginservesession_tests PRIVATE ${COVERAGE_FLAGS})
endif()

add_test(NAME pluginservesession_unit_tests COMMAND pluginservesession_tests)

set_tests_properties(pluginservesession_unit_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 300
)

add_executable(ui_smoke_tests
    ui_smoke_test.cpp
    imagelistmodel_test.cpp
)

target_link_libraries(ui_smoke_tests PRIVATE
    gtest
    PolySeg_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)

target_include_directories(ui_smoke_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

# The shortcut test reads MainWindow's action table from the source tree.
target_compile_definitions(ui_smoke_tests PRIVATE
    POLYSEG_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    FAKE_PYTHON="$<TARGET_FILE:fake_python>"
)
add_dependencies(ui_smoke_tests fake_python)

add_test(NAME ui_smoke_tests COMMAND ui_smoke_tests)

set_tests_properties(ui_smoke_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

# MainWindow project state (New Project). Needs a QApplication; runs offscreen.
add_executable(mainwindow_tests
    mainwindow_test.cpp
    mainwindow_imagelist_test.cpp
    mainwindow_objectlist_test.cpp
    objectlist_test.cpp
    mainwindow_navigation_test.cpp
    mainwindow_review_test.cpp
    labelinterpolation_test.cpp
    polygonsimplify_test.cpp
    mainwindow_external_change_test.cpp
    mainwindow_removeimage_test.cpp
    mainwindow_unsaved_test.cpp
    mainwindow_labelimport_test.cpp
    mainwindow_rawdata_test.cpp
    displaypalette_test.cpp
    paletteeditor_test.cpp
)

target_link_libraries(mainwindow_tests PRIVATE
    gtest
    PolySeg_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)

target_include_directories(mainwindow_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME mainwindow_unit_tests COMMAND mainwindow_tests)

# The test redirects QSettings to a temporary directory and exits without
# running (exit code 77, reported as skipped) when that is not possible, so real user settings are never touched.
set_tests_properties(mainwindow_unit_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_IM_MODULE="
    SKIP_RETURN_CODE 77
    TIMEOUT 60
)

# Class guideline widgets (settings tab, guideline window) and class removal in the
# settings tab. Needs a QApplication; runs offscreen.
add_executable(classguidelines_ui_tests
    classguidelines_ui_test.cpp
    projectsettingstab_removeclass_test.cpp
)

target_link_libraries(classguidelines_ui_tests PRIVATE
    gtest
    PolySeg_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)

target_include_directories(classguidelines_ui_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME classguidelines_ui_unit_tests COMMAND classguidelines_ui_tests)

set_tests_properties(classguidelines_ui_unit_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_IM_MODULE="
    TIMEOUT 60
)

# New Project dialog validation. Needs a QApplication; runs offscreen.
add_executable(newprojectdialog_tests
    newprojectdialog_test.cpp
)

target_link_libraries(newprojectdialog_tests PRIVATE
    gtest
    PolySeg_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)

target_include_directories(newprojectdialog_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/googletest/googletest/include
)

add_test(NAME newprojectdialog_unit_tests COMMAND newprojectdialog_tests)

set_tests_properties(newprojectdialog_unit_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_IM_MODULE="
    TIMEOUT 60
)

# Example plugins (examples/plugins/*.py): argument parsing, label masks, train data,
# error replies and serve mode, with torch, OpenCV etc. replaced by tests/plugins/stubs.
# Needs python3 with numpy and pyyaml only. Without them the test is still
# registered and reported by ctest as Skipped, naming what is missing;
# POLYSEG_REQUIRE_PYTHON_TESTS=ON (CI) makes that a configure error instead.
option(POLYSEG_REQUIRE_PYTHON_TESTS
    "Fail configuration when the example plugin tests cannot run" OFF)
find_package(Python3 COMPONENTS Interpreter)
set(PLUGIN_TEST_MISSING "")
if(Python3_Interpreter_FOUND)
    foreach(module numpy yaml)
        execute_process(
            COMMAND ${Python3_EXECUTABLE} -c "import ${module}"
            RESULT_VARIABLE module_result
            OUTPUT_QUIET ERROR_QUIET
        )
        if(NOT module_result EQUAL 0)
            list(APPEND PLUGIN_TEST_MISSING "python module ${module}")
        endif()
    endforeach()
else()
    list(APPEND PLUGIN_TEST_MISSING "python3 interpreter")
endif()
if(NOT PLUGIN_TEST_MISSING)
    add_test(NAME example_plugins_py_tests
        COMMAND ${Python3_EXECUTABLE} -m unittest discover
            -s ${CMAKE_CURRENT_SOURCE_DIR}/plugins -p "test_*.py" -v
    )
    set_tests_properties(example_plugins_py_tests PROPERTIES
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1"
        TIMEOUT 120
    )
else()
    list(JOIN PLUGIN_TEST_MISSING ", " PLUGIN_TEST_MISSING_TEXT)
    set(PLUGIN_TEST_SKIP_MESSAGE
        "example plugin tests skipped, missing: ${PLUGIN_TEST_MISSING_TEXT} (python3 with numpy and pyyaml needed)")
    if(POLYSEG_REQUIRE_PYTHON_TESTS)
        message(FATAL_ERROR "POLYSEG_REQUIRE_PYTHON_TESTS is ON but the ${PLUGIN_TEST_SKIP_MESSAGE}")
    endif()
    message(WARNING "${PLUGIN_TEST_SKIP_MESSAGE}")
    # Prints the reason; SKIP_REGULAR_EXPRESSION makes ctest report Skipped, not Passed.
    add_test(NAME example_plugins_py_tests
        COMMAND ${CMAKE_COMMAND} -E echo "SKIPPED: ${PLUGIN_TEST_SKIP_MESSAGE}"
    )
    set_tests_properties(example_plugins_py_tests PROPERTIES
        SKIP_REGULAR_EXPRESSION "SKIPPED: "
    )
endif()

# Relative links in the Markdown documentation point to existing files.
# Needs only a Python 3 interpreter; without one the tests are missing and
# configure prints a warning.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    file(GLOB doc_pages RELATIVE ${CMAKE_SOURCE_DIR} CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/docs/*.md)
    add_test(NAME markdown_links
        COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tools/check_markdown_links.py
            ${CMAKE_SOURCE_DIR}
            README.md DEVELOPMENT.md CHANGELOG.md THIRD-PARTY-LICENSES.md plugins/README.md
            tools/screenshots/README.md ${doc_pages}
    )
    # The checker must report the one dead link in the fixture.
    add_test(NAME markdown_links_detect_dead
        COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tools/check_markdown_links.py
            ${CMAKE_CURRENT_SOURCE_DIR}/data/markdownlinks dead_link.md
    )
    set_tests_properties(markdown_links_detect_dead PROPERTIES
        PASS_REGULAR_EXPRESSION "dead_link.md:4: dead link 'missing-file.md#section'"
    )
    # Release tools: publishing scripts against a local fake GitLab and
    # a fake gh (needs bash, curl and sha256sum), DLL collection.
    if(NOT CMAKE_HOST_WIN32)
        add_test(NAME release_tools_py_tests
            COMMAND Python3::Interpreter -m unittest discover -b
                -s ${CMAKE_CURRENT_SOURCE_DIR}/tools -p "test_*.py"
        )
        set_tests_properties(release_tools_py_tests PROPERTIES
            ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1"
            TIMEOUT 120
        )
    endif()
    # CHANGELOG.md describes the version being built: its section becomes the
    # release notes, so a version bump without one fails before the tag.
    add_test(NAME changelog_has_version
        COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tools/publish_gitlab_release.py
            v${PROJECT_VERSION} --print-notes
    )
    # The newest release in the AppStream file is the version being built.
    add_test(NAME metainfo_has_version
        COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tools/check_metainfo_version.py
            ${CMAKE_SOURCE_DIR}/resources/linux/io.gitlab.lustachowicz.PolySeg.metainfo.xml
            ${PROJECT_VERSION}
    )
else()
    message(WARNING "Python 3 not found: markdown_links, release tool and changelog tests "
                    "are not registered")
endif()

# The version printed by the application comes from project(VERSION)
# through the generated polyseg_version.h.
add_test(NAME polyseg_version_output
    COMMAND ${CMAKE_COMMAND}
        -DPOLYSEG_EXE=$<TARGET_FILE:PolySeg>
        -DEXPECTED_VERSION=${PROJECT_VERSION}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/check_version.cmake
)

set_tests_properties(polyseg_version_output PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_IM_MODULE="
)
