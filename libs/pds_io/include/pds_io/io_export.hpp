#pragma once

#if defined(_WIN32)
    #if defined(PDS_IO_EXPORTS)
        #define PDS_IO_API __declspec(dllexport)
    #else
        #define PDS_IO_API __declspec(dllimport)
    #endif
#else
    #define PDS_IO_API
#endif
