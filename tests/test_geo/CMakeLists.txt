add_executable(test_geo test_geo.cpp)
target_link_libraries(test_geo PRIVATE pds_geo)
set_target_properties(test_geo PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
add_test(NAME test_geo COMMAND test_geo)
