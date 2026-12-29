#pragma once

#if defined(_WIN32)
    #if defined(PDS_BATCH_EXPORTS)
        #define PDS_BATCH_API __declspec(dllexport)
    #else
        #define PDS_BATCH_API __declspec(dllimport)
    #endif
#else
    #define PDS_BATCH_API
#endif
