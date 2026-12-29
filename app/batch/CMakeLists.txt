add_executable(PatternStudioBatch
    main.cpp
)

set_target_properties(PatternStudioBatch PROPERTIES
    AUTOMOC OFF
    AUTORCC OFF
    AUTOUIC OFF
)

target_link_libraries(PatternStudioBatch PRIVATE
    pds_batch
    Qt6::Core
)
