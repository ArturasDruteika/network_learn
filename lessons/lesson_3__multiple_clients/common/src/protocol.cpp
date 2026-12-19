#include "common/protocol.hpp"

#include <algorithm>

namespace common
{
    bool valid_name(const std::string& name)
    {
        if (name.empty() || name.size() > max_name_length)
            return false;

        return std::all_of(name.begin(), name.end(),
                           [](unsigned char character)
                           {
                               return (character >= 'A' && character <= 'Z') ||
                                      (character >= 'a' && character <= 'z') ||
                                      (character >= '0' && character <= '9') ||
                                      character == '_' || character == '-';
                           });
    }

    std::string strip_cr(std::string line)
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        return line;
    }
}
