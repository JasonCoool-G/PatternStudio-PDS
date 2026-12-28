#pragma once

#if defined(_WIN32)
    #if defined(PDS_TOOLS_EXPORTS)
        #define PDS_TOOLS_API __declspec(dllexport)
    #else
        #define PDS_TOOLS_API __declspec(dllimport)
    #endif
#else
    #define PDS_TOOLS_API
#endif
