add_library(display STATIC
    src/display.c
    src/display-geometry.c
    src/display-text.c
)

target_include_directories(display PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(display PUBLIC mif)
