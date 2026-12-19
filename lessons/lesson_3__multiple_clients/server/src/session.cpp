#include "server/session.hpp"
#include "common/protocol.hpp"

#include <system_error>
#include <utility>

namespace server
{
    Session::Session(asio::ip::tcp::socket socket, IChatRoom& room)
        : m_socket(std::move(socket))
        , m_registration_timer(m_socket.get_executor())
        , m_room(room)
    {
    }

    void Session::start()
    {
        std::shared_ptr<server::Session> self = shared_from_this();

        m_registration_timer.expires_after(common::registration_timeout);
        m_registration_timer.async_wait([self](std::error_code error)
        {
            if (!error && !self->m_joined)
                self->close();
        });

        read_line();
    }

    const std::string& Session::username() const
    {
        return m_username;
    }

    void Session::deliver(const std::string& text)
    {
        if (m_closed || m_closing_after_write || m_close_scheduled)
            return;

        if (m_outbox.size() >= common::max_pending_messages)
        {
            // Defer removal: deliver() can execute inside ChatRoom::broadcast().
            // Erasing a member synchronously could invalidate its iterator.
            m_close_scheduled = true;
            std::shared_ptr<server::Session> self = shared_from_this();
            asio::post(m_socket.get_executor(), [self]()
            {
                self->close();
            });
            return;
        }

        const bool busy = !m_outbox.empty();
        m_outbox.push_back(text + "\n");

        if (!busy)
            write_next();
    }

    void Session::reject_registration(const std::string& response)
    {
        deliver(response);
        m_closing_after_write = true;
        // The registration timer remains active to bound this final write.
    }

    void Session::read_line()
    {
        if (m_closed || m_closing_after_write || m_close_scheduled)
            return;

        std::shared_ptr<server::Session> self = shared_from_this();

        asio::async_read_until(m_socket,
                               asio::dynamic_buffer(m_input, common::max_line_buffer),
                               '\n',
            [self](std::error_code error, std::size_t bytes)
            {
                if (self->m_closed || self->m_close_scheduled)
                    return;

                if (error)
                {
                    self->close();
                    return;
                }

                std::string line = common::strip_cr(self->m_input.substr(0, bytes - 1));
                self->m_input.erase(0, bytes);

                if (!self->m_joined)
                {
                    if (!common::valid_name(line))
                    {
                        self->reject_registration(common::registration_invalid);
                        return;
                    }

                    if (self->m_room.username_taken(line))
                    {
                        self->reject_registration(common::registration_taken);
                        return;
                    }

                    self->m_username = std::move(line);
                    self->m_room.join(self);
                    self->m_joined = true;

                    self->m_registration_timer.cancel();

                    // Registration status must precede every other server record.
                    self->deliver(common::registration_accepted);
                    self->deliver("[server] Welcome, " + self->m_username + "!");
                    self->m_room.broadcast("[server] " + self->m_username + " joined the room.",
                                           self);
                }
                else if (line.size() > common::max_message_length)
                {
                    self->deliver("[server] Message too long (maximum 2048 bytes).");
                }
                else if (!line.empty())
                {
                    self->m_room.broadcast("[" + self->m_username + "] " + line,
                                           self);
                }

                self->read_line();
            });
    }

    void Session::write_next()
    {
        std::shared_ptr<server::Session> self = shared_from_this();

        asio::async_write(m_socket, asio::buffer(m_outbox.front()),
            [self](std::error_code error, std::size_t)
            {
                if (self->m_closed || self->m_close_scheduled)
                    return;

                if (error)
                {
                    self->close();
                    return;
                }

                self->m_outbox.pop_front();

                if (!self->m_outbox.empty())
                    self->write_next();
                else if (self->m_closing_after_write)
                    self->close();
            });
    }

    void Session::close()
    {
        if (m_closed)
            return;

        m_closed = true;

        std::error_code ignored;
        m_registration_timer.cancel();
        m_socket.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
        m_socket.close(ignored);

        // Pending asynchronous writes may still reference m_outbox.front().
        if (m_joined)
        {
            m_joined = false;
            m_room.leave(shared_from_this());
            m_room.broadcast("[server] " + m_username + " left the room.");
        }
    }
}
