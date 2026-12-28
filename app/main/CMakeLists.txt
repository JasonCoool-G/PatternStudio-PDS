add_executable(PatternStudio WIN32 MACOSX_BUNDLE
    main.cpp
)

set_target_properties(PatternStudio PROPERTIES
    AUTOMOC ON
    AUTORCC OFF
    AUTOUIC OFF
)

if(APPLE)
    set_target_properties(PatternStudio PROPERTIES
        OUTPUT_NAME "PatternStudio"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "PatternStudio PDS"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.patternstudio.pds"
        MACOSX_BUNDLE_BUNDLE_VERSION "1.0.0"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0.0"
    )
endif()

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
