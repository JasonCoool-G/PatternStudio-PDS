#pragma once

#include "pds_io/io_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>
#include <vector>

namespace pds::io {

struct SampleInfo {
    int index = 0;
    std::string title;
    std::string description;
};

class PDS_IO_API SamplePatterns {
public:
    static std::vector<SampleInfo> listSamples();
    static pds::geo::PatternDocument loadSample(int index);
};

} // namespace pds::io
