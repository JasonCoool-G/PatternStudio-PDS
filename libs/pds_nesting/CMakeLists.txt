add_library(pds_nesting SHARED
    src/nesting_engine.cpp
    src/nesting_exporter.cpp
)

target_include_directories(pds_nesting PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(pds_nesting PUBLIC
    pds_geo
    pds_io
)

target_compile_definitions(pds_nesting PRIVATE PDS_NESTING_EXPORTS)
set_target_properties(pds_nesting PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
