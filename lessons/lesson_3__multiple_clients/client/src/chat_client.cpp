#include "client/chat_client.hpp"
#include "common/protocol.hpp"

#include "spdlog/spdlog.h"

#include <stdexcept>
#include <system_error>
#include <utility>

namespace client
{
    ChatClient::ChatClient(asio::io_context& io_context)
        : m_resolver(io_context)
        , m_socket(io_context)
        , m_registration_timer(io_context)
        , m_shutdown_timer(io_context)
    {
    }

    std::future<RegistrationResult> ChatClient::connect(const std::string& host,
                                                        const std::string& port,
                                                        const std::string& username)
    {
        if (m_started || m_stopped)
            throw std::logic_error("ChatClient supports only one connection.");

        m_started = true;
        std::future<client::RegistrationResult> future = m_registration_promise.get_future();

        std::shared_ptr<client::ChatClient> self = shared_from_this();

        m_registration_timer.expires_after(common::registration_timeout);
        m_registration_timer.async_wait([self](std::error_code error)
        {
            if (!error && !self->m_registration_finished)
            {
                self->close({RegistrationStatus::TimedOut,
                             "Connection or registration timed out."});
            }
        });

        m_resolver.async_resolve(host, port,
            [self, username](std::error_code error,
                             asio::ip::tcp::resolver::results_type endpoints)
            {
                if (self->m_stopped)
                    return;

                if (error)
                {
                    self->close({RegistrationStatus::Disconnected,
                                 "DNS resolution failed: " + error.message()});
                    return;
                }

                asio::async_connect(self->m_socket, endpoints,
                    [self, username](std::error_code error,
                                     const asio::ip::tcp::endpoint&)
                    {
                        if (self->m_stopped)
                            return;

                        if (error)
                        {
                            self->close({RegistrationStatus::Disconnected,
                                         "TCP connection failed: " + error.message()});
                            return;
                        }

                        self->enqueue(username);
                        self->read_line();
                    });
            });

        return future;
    }

    void ChatClient::finish_registration(RegistrationResult result)
    {
        if (m_registration_finished)
            return;

        m_registration_finished = true;
        m_registered = result.status == RegistrationStatus::Accepted;

        m_registration_timer.cancel();
        m_registration_promise.set_value(std::move(result));
    }

    void ChatClient::send(const std::string& line)
    {
        if (!m_registered || m_stopping || m_stopped)
            return;

        if (line.empty() || line.size() > common::max_message_length ||
            line.find_first_of("\r\n") != std::string::npos)
        {
            spdlog::warn("Invalid chat message; not sent.");
            return;
        }

        if (m_outbox.size() >= common::max_pending_messages)
        {
            spdlog::warn("Outgoing queue is full; message not sent.");
            return;
        }

        enqueue(line);
    }

    void ChatClient::enqueue(const std::string& line)
    {
        const bool busy = !m_outbox.empty();
        m_outbox.push_back(line + "\n");

        if (!busy)
            write_next();
    }

    void ChatClient::stop()
    {
        if (m_stopped || m_stopping)
            return;

        m_stopping = true;

        if (!m_registered || m_outbox.empty())
        {
            close({RegistrationStatus::Disconnected, "Client stopped."});
            return;
        }

        std::shared_ptr<client::ChatClient> self = shared_from_this();
        m_shutdown_timer.expires_after(common::shutdown_timeout);
        m_shutdown_timer.async_wait([self](std::error_code error)
        {
            if (!error && !self->m_stopped)
            {
                spdlog::warn("Shutdown timed out; unsent messages may be lost.");
                self->close({RegistrationStatus::Disconnected, "Client stopped."});
            }
        });
    }

    void ChatClient::close(RegistrationResult result)
    {
        if (m_stopped)
            return;

        m_stopped = true;
        m_stopping = true;

        // A failure before registration must also release the future.
        finish_registration(std::move(result));

        m_resolver.cancel();
        std::error_code ignored;
        m_registration_timer.cancel();
        m_shutdown_timer.cancel();
        m_socket.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
        m_socket.close(ignored);

        // Do not clear m_outbox: an outstanding write may still reference it.
    }

    void ChatClient::read_line()
    {
        if (m_stopped)
            return;

        std::shared_ptr<client::ChatClient> self = shared_from_this();

        asio::async_read_until(m_socket,
                               asio::dynamic_buffer(m_input, common::max_line_buffer),
                               '\n',
            [self](std::error_code error, std::size_t bytes)
            {
                if (self->m_stopped)
                    return;

                if (error)
                {
                    if (self->m_registered && !self->m_stopping)
                        spdlog::warn("[client] Disconnected: {}", error.message());

                    self->close({RegistrationStatus::Disconnected,
                                 "Read failed: " + error.message()});
                    return;
                }

                std::string line = common::strip_cr(self->m_input.substr(0, bytes - 1));
                self->m_input.erase(0, bytes);

                if (!self->m_registration_finished)
                {
                    if (line == common::registration_accepted)
                    {
                        self->finish_registration({RegistrationStatus::Accepted,
                                                    "Username accepted."});
                    }
                    else if (line == common::registration_invalid)
                    {
                        self->close({RegistrationStatus::Rejected, "Invalid username."});
                        return;
                    }
                    else if (line == common::registration_taken)
                    {
                        self->close({RegistrationStatus::Rejected, "Username already in use."});
                        return;
                    }
                    else
                    {
                        self->close({RegistrationStatus::ProtocolError,
                                     "Unexpected registration response."});
                        return;
                    }
                }
                else
                {
                    spdlog::info("{}", line);
                }

                self->read_line();
            });
    }

    void ChatClient::write_next()
    {
        std::shared_ptr<client::ChatClient> self = shared_from_this();

        asio::async_write(m_socket, asio::buffer(m_outbox.front()),
            [self](std::error_code error, std::size_t)
            {
                if (self->m_stopped)
                    return;

                if (error)
                {
                    if (self->m_registered)
                        spdlog::warn("[client] Write failed: {}", error.message());

                    self->close({RegistrationStatus::Disconnected,
                                 "Write failed: " + error.message()});
                    return;
                }

                self->m_outbox.pop_front();

                if (!self->m_outbox.empty())
                    self->write_next();
                else if (self->m_stopping)
                    self->close({RegistrationStatus::Disconnected, "Client stopped."});
            });
    }
}
