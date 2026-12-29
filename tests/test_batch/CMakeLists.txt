add_executable(test_batch test_batch.cpp)
target_link_libraries(test_batch PRIVATE pds_batch pds_history pds_io pds_geo Qt6::Core)
set_target_properties(test_batch PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
add_test(NAME test_batch COMMAND test_batch)
