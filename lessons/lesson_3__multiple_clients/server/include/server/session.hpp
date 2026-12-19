#pragma once

#include "server/i_chat_participant.hpp"
#include "server/i_chat_room.hpp"

#include "asio.hpp"

#include <deque>
#include <memory>
#include <string>

namespace server
{
    /// @brief An individual connection; all operations run on the I/O thread.
    class Session final : public IChatParticipant,
                          public std::enable_shared_from_this<Session>
    {
    public:
        Session(asio::ip::tcp::socket socket, IChatRoom& room);

        void start();
        const std::string& username() const override;
        void deliver(const std::string& text) override;

    private:
        void read_line();
        void write_next();
        void reject_registration(const std::string& response);
        void close();

        bool m_joined = false;
        bool m_closed = false;
        bool m_closing_after_write = false;
        bool m_close_scheduled = false;

        std::string m_username;
        std::string m_input;
        std::deque<std::string> m_outbox;

        asio::ip::tcp::socket m_socket;
        asio::steady_timer m_registration_timer;
        IChatRoom& m_room;
    };
}
