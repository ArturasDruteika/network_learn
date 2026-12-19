#pragma once

#include "server/i_chat_room.hpp"
#include "asio.hpp"

namespace server
{
    /// @brief Accepts TCP connections and creates chat sessions.
    class ChatServer final
    {
    public:
        ChatServer(asio::io_context& io_context,
                   unsigned short port,
                   IChatRoom& room);

    private:
        void accept_next();

        asio::ip::tcp::acceptor m_acceptor;
        asio::steady_timer m_retry_timer;
        IChatRoom& m_room;
    };
}
