add_library(pds_io SHARED
    src/dxf_importer.cpp
    src/dxf_exporter.cpp
    src/plt_exporter.cpp
    src/sample_patterns.cpp
    src/svg_exporter.cpp
    src/pdf_exporter.cpp
    src/csv_report_exporter.cpp
    src/dxf_layer_table.cpp
)

target_include_directories(pds_io PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(pds_io PUBLIC
    pds_geo
)

target_compile_definitions(pds_io PRIVATE PDS_IO_EXPORTS)
set_target_properties(pds_io PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
