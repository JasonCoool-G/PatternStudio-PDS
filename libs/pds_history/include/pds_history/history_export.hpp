#pragma once

#if defined(_WIN32)
    #if defined(PDS_HISTORY_EXPORTS)
        #define PDS_HISTORY_API __declspec(dllexport)
    #else
        #define PDS_HISTORY_API __declspec(dllimport)
    #endif
#else
    #define PDS_HISTORY_API
#endif
