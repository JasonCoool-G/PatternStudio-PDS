#pragma once

#if defined(_WIN32)
    #if defined(PDS_GEO_EXPORTS)
        #define PDS_GEO_API __declspec(dllexport)
    #else
        #define PDS_GEO_API __declspec(dllimport)
    #endif
#else
    #define PDS_GEO_API
#endif
