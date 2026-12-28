add_executable(test_tools test_tools.cpp)
target_link_libraries(test_tools PRIVATE pds_tools pds_guide pds_history pds_geo Qt6::Core Qt6::Gui Qt6::Widgets)
set_target_properties(test_tools PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
add_test(NAME test_tools COMMAND test_tools)
