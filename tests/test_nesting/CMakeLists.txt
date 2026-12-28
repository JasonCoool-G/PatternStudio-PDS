add_executable(test_nesting test_nesting.cpp)
target_link_libraries(test_nesting PRIVATE pds_nesting pds_io pds_geo)
set_target_properties(test_nesting PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
add_test(NAME test_nesting COMMAND test_nesting)
