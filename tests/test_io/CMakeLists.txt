add_executable(test_io test_io.cpp)
target_link_libraries(test_io PRIVATE pds_io pds_geo)
set_target_properties(test_io PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
add_test(NAME test_io COMMAND test_io)
