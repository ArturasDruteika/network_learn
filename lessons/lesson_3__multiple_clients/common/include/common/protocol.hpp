#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

namespace common
{
    inline constexpr std::uint16_t default_port = 5555;
    inline constexpr std::size_t max_name_length = 24;
    inline constexpr std::size_t max_message_length = 2048;
    inline constexpr std::size_t max_line_buffer = 4096;
    inline constexpr std::size_t max_pending_messages = 256;

    inline constexpr std::chrono::seconds registration_timeout = std::chrono::seconds(10);
    inline constexpr std::chrono::seconds shutdown_timeout = std::chrono::seconds(5);

    // The first server record must be one of these registration responses.
    inline constexpr char registration_accepted[] = "REGISTER OK";
    inline constexpr char registration_invalid[] = "REGISTER ERROR INVALID_NAME";
    inline constexpr char registration_taken[] = "REGISTER ERROR NAME_TAKEN";

    bool valid_name(const std::string& name);
    std::string strip_cr(std::string line);
}
