add_library(pds_ui SHARED
    include/pds_ui/ui_export.hpp
    include/pds_ui/ui_animations.hpp
    include/pds_ui/pds_icons.hpp
    include/pds_ui/fluent_theme.hpp
    include/pds_ui/cad_canvas_widget.hpp
    include/pds_ui/fluent_ribbon.hpp
    include/pds_ui/catia_toolbars.hpp
    include/pds_ui/classic_chrome.hpp
    include/pds_ui/piece_bar_widget.hpp
    include/pds_ui/classic_docks.hpp
    include/pds_ui/preferences_dialog.hpp
    include/pds_ui/left_toolbox.hpp
    include/pds_ui/walk_options_dialog.hpp
    include/pds_ui/move_point_dialog.hpp
    include/pds_ui/notch_dialog.hpp
    include/pds_ui/line_style_dialog.hpp
    include/pds_ui/panels.hpp
    include/pds_ui/nesting_dialog.hpp
    include/pds_ui/main_window.hpp
    src/ui_animations.cpp
    src/pds_icons.cpp
    src/fluent_theme.cpp
    src/cad_canvas_widget.cpp
    src/fluent_ribbon.cpp
    src/catia_toolbars.cpp
    src/classic_chrome.cpp
    src/piece_bar_widget.cpp
    src/classic_docks.cpp
    src/preferences_dialog.cpp
    src/left_toolbox.cpp
    src/walk_options_dialog.cpp
    src/move_point_dialog.cpp
    src/notch_dialog.cpp
    src/line_style_dialog.cpp
    src/panels.cpp
    src/nesting_dialog.cpp
    src/main_window.cpp
)

target_include_directories(pds_ui PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_compile_definitions(pds_ui PRIVATE PDS_UI_EXPORTS)

set_target_properties(pds_ui PROPERTIES
    AUTOMOC ON
    AUTORCC OFF
    AUTOUIC OFF
)

target_link_libraries(pds_ui PUBLIC
    pds_geo
    pds_history
    pds_io
    pds_nesting
    pds_tools
    pds_batch
    pds_guide
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    Qt6::Concurrent
)

if(WIN32)
    target_link_libraries(pds_ui PRIVATE dwmapi user32)
elseif(APPLE)
    target_sources(pds_ui PRIVATE src/macos_liquid_glass.mm)
    set_source_files_properties(src/macos_liquid_glass.mm PROPERTIES
        COMPILE_OPTIONS "-fobjc-arc"
    )
    target_link_libraries(pds_ui PRIVATE "-framework AppKit" "-framework QuartzCore")
endif()
