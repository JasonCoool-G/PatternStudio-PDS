#pragma once

#if defined(_WIN32)
    #if defined(PDS_UI_EXPORTS)
        #define PDS_UI_API __declspec(dllexport)
    #else
        #define PDS_UI_API __declspec(dllimport)
    #endif
#else
    #define PDS_UI_API
#endif
