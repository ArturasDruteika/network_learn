#include "server/chat_server.hpp"
#include "server/session.hpp"

#include "spdlog/spdlog.h"

#include <chrono>
#include <memory>
#include <system_error>
#include <utility>

namespace server
{
    ChatServer::ChatServer(asio::io_context& io_context,
                           unsigned short port,
                           IChatRoom& room)
        : m_acceptor(io_context, asio::ip::tcp::endpoint(asio::ip::tcp::v4(), port))
        , m_retry_timer(io_context)
        , m_room(room)
    {
        accept_next();
    }

    void ChatServer::accept_next()
    {
        m_acceptor.async_accept([this](std::error_code error, asio::ip::tcp::socket socket)
        {
            if (!error)
            {
                std::make_shared<Session>(std::move(socket), m_room)->start();

                if (m_acceptor.is_open())
                    accept_next();

                return;
            }

            if (!m_acceptor.is_open() || error == asio::error::operation_aborted)
                return;

            // Avoid a tight retry loop if the acceptor runs out of resources.
            spdlog::warn("Accept failed: {}", error.message());
            m_retry_timer.expires_after(std::chrono::seconds(1));
            m_retry_timer.async_wait([this](std::error_code timer_error)
            {
                if (!timer_error && m_acceptor.is_open())
                    accept_next();
            });
        });
    }
}
