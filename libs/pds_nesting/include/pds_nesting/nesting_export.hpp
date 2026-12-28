#pragma once

#if defined(_WIN32)
    #if defined(PDS_NESTING_EXPORTS)
        #define PDS_NESTING_API __declspec(dllexport)
    #else
        #define PDS_NESTING_API __declspec(dllimport)
    #endif
#else
    #define PDS_NESTING_API
#endif
