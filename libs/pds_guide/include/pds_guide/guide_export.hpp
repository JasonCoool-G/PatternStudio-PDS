#pragma once

#if defined(_WIN32)
    #if defined(PDS_GUIDE_EXPORTS)
        #define PDS_GUIDE_API __declspec(dllexport)
    #else
        #define PDS_GUIDE_API __declspec(dllimport)
    #endif
#else
    #define PDS_GUIDE_API
#endif
