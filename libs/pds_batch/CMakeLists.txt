add_library(pds_batch SHARED
    src/batch_engine.cpp
)

target_include_directories(pds_batch PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(pds_batch PUBLIC
    pds_geo
    pds_history
    pds_io
    pds_nesting
    pds_tools
    Qt6::Core
)

target_compile_definitions(pds_batch PRIVATE PDS_BATCH_EXPORTS)
set_target_properties(pds_batch PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
