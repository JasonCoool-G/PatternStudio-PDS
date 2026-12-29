add_library(pds_tools SHARED
    src/selection_filter.cpp
    src/shortcut_profile.cpp
    src/tool_ids.cpp
    src/tool_manager.cpp
)

target_include_directories(pds_tools PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(pds_tools PUBLIC
    pds_geo
    pds_history
    Qt6::Core
)

target_compile_definitions(pds_tools PRIVATE PDS_TOOLS_EXPORTS)
set_target_properties(pds_tools PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
