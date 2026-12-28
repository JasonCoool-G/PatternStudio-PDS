add_executable(test_business_workflow
    test_business_workflow.cpp
    business_workflow_suite.cpp
)

target_link_libraries(test_business_workflow PRIVATE
    pds_geo
    pds_history
    pds_io
    pds_nesting
    pds_tools
    pds_guide
    pds_ui
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)

set_target_properties(test_business_workflow PROPERTIES AUTOMOC ON)

add_test(NAME test_business_workflow COMMAND test_business_workflow)

add_executable(benchmark_score
    benchmark_score.cpp
    business_workflow_suite.cpp
)

target_link_libraries(benchmark_score PRIVATE
    pds_geo
    pds_history
    pds_io
    pds_nesting
    pds_tools
    pds_guide
    pds_ui
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)

if(WIN32)
    target_link_libraries(benchmark_score PRIVATE psapi)
endif()

set_target_properties(benchmark_score PROPERTIES AUTOMOC ON)
