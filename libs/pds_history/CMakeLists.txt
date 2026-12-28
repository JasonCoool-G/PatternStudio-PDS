add_library(pds_history SHARED
    src/history_manager.cpp
    src/project_serializer.cpp
    src/autosave_guard.cpp
)

target_include_directories(pds_history PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(pds_history PUBLIC
    pds_geo
    Qt6::Core
)

target_compile_definitions(pds_history PRIVATE PDS_HISTORY_EXPORTS)
set_target_properties(pds_history PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
