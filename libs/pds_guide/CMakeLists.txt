add_library(pds_guide SHARED
    include/pds_guide/tool_help_registry.hpp
    include/pds_guide/rich_tooltip.hpp
    include/pds_guide/novice_guide_dialog.hpp
    src/tool_help_registry.cpp
    src/rich_tooltip.cpp
    src/novice_guide_dialog.cpp
)

target_include_directories(pds_guide PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(pds_guide PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)

target_compile_definitions(pds_guide PRIVATE PDS_GUIDE_EXPORTS)
set_target_properties(pds_guide PROPERTIES AUTOMOC ON AUTORCC OFF AUTOUIC OFF)
