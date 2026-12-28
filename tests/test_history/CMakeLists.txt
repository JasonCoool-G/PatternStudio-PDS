add_executable(test_history test_history.cpp)
target_link_libraries(test_history PRIVATE pds_history pds_geo Qt6::Core)
set_target_properties(test_history PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
add_test(NAME test_history COMMAND test_history)
