add_executable(test_ui_audit
    test_ui_audit.cpp
)

set_target_properties(test_ui_audit PROPERTIES
    AUTOMOC ON
    AUTORCC OFF
    AUTOUIC OFF
)

target_link_libraries(test_ui_audit PRIVATE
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
    Qt6::Test
)

add_test(NAME test_ui_audit COMMAND test_ui_audit)
