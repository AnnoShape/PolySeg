add_library(segcore STATIC
    src/artifact.cpp
    src/history.cpp
    src/geometry.cpp
    src/rings.cpp
    src/interpolate.cpp
    src/shared_edges.cpp
    src/normalized_format_serializer.cpp
    src/coco_serializer.cpp
    src/display.cpp
    src/annotation_set.cpp
    src/mask_polygons.cpp
    src/rasterize.cpp
    src/project.cpp
)

target_include_directories(segcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(segcore PUBLIC imgproc)
set_target_properties(segcore PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
)

target_compile_options(segcore PRIVATE ${POLYSEG_COMPILE_OPTIONS})
