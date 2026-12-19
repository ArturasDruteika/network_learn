#pragma once

#include "asio.hpp"

#include <deque>
#include <future>
#include <memory>
#include <string>

namespace client
{
    enum class RegistrationStatus
    {
        Accepted,
        Rejected,
        Disconnected,
        TimedOut,
        ProtocolError
    };

    struct RegistrationResult
    {
        RegistrationStatus status;
        std::string message;
    };

    /// @brief One-shot asynchronous TCP chat client.
    /// Call connect() before running the I/O context; all subsequent
    /// operations must execute on its single I/O thread.
    class ChatClient final
        : public std::enable_shared_from_this<ChatClient>
    {
    public:
        explicit ChatClient(asio::io_context& io_context);

        /// @brief Starts DNS resolution, connection and username registration.
        /// The future becomes ready when registration succeeds or fails.
        std::future<RegistrationResult> connect(const std::string& host,
                                                const std::string& port,
                                                const std::string& username);

        /// @brief Queues a chat message after successful registration.
        void send(const std::string& line);

        /// @brief Drains queued writes and then closes the connection.
        /// A deadline bounds how long pending writes may delay shutdown.
        void stop();

    private:
        void enqueue(const std::string& line);
        void read_line();
        void write_next();
        void finish_registration(RegistrationResult result);
        void close(RegistrationResult result);

        bool m_started = false;
        bool m_registration_finished = false;
        bool m_registered = false;
        bool m_stopping = false;
        bool m_stopped = false;

        std::promise<RegistrationResult> m_registration_promise;

        std::string m_input;
        std::deque<std::string> m_outbox;

        asio::ip::tcp::resolver m_resolver;
        asio::ip::tcp::socket m_socket;
        asio::steady_timer m_registration_timer;
        asio::steady_timer m_shutdown_timer;
    };
}
