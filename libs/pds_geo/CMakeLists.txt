add_library(pds_geo SHARED
    src/geo_math.cpp
    src/pattern_model.cpp
    src/geo_seam.cpp
    src/geo_ops.cpp
    src/geo_spatial.cpp
    src/geo_constraints.cpp
    src/geo_workspace.cpp
    src/geo_measure.cpp
)

target_include_directories(pds_geo PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_compile_definitions(pds_geo PRIVATE PDS_GEO_EXPORTS)
set_target_properties(pds_geo PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
