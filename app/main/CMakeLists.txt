add_executable(PatternStudio WIN32
    main.cpp
)

set_target_properties(PatternStudio PROPERTIES
    AUTOMOC ON
    AUTORCC OFF
    AUTOUIC OFF
)

target_link_libraries(PatternStudio PRIVATE
    pds_ui
    pds_guide
    pds_tools
    pds_nesting
    pds_io
    pds_history
    pds_geo
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)
