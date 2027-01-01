add_library(edgefit STATIC
    src/canny.cpp
    src/edge_field.cpp
    src/isolines.cpp
    src/livewire.cpp
    src/temperature_file.cpp
    src/temperature_stats.cpp
    src/value_region.cpp
)

target_include_directories(edgefit PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(edgefit PUBLIC segcore)
set_target_properties(edgefit PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
)

target_compile_options(edgefit PRIVATE ${POLYSEG_COMPILE_OPTIONS})
