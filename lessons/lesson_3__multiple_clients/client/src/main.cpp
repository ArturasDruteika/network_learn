#include "client/chat_client.hpp"
#include "common/protocol.hpp"

#include "asio.hpp"
#include "spdlog/spdlog.h"

#include <chrono>
#include <cstdlib>
#include <exception>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>

int main(int argc, char* argv[])
{
    if (argc != 3 && argc != 4)
    {
        spdlog::error("Usage: ChatClient <host> <username> [port]");
        return EXIT_FAILURE;
    }

    const std::string username = argv[2];

    if (!common::valid_name(username))
    {
        spdlog::error("Username must be 1-24 letters, digits, '_' or '-'.");
        return EXIT_FAILURE;
    }

    try
    {
        asio::io_context io_context;
        std::shared_ptr<client::ChatClient> chat_client = std::make_shared<client::ChatClient>(io_context);

        std::future<client::RegistrationResult> registration = chat_client->connect(argv[1],
                                                                                    argc == 4 ? argv[3] : std::to_string(common::default_port),
                                                                                    username);

        // Propagate exceptions from the network thread to main.
        std::promise<void> network_completion;
        std::future<void> network_result = network_completion.get_future();

        std::jthread network_thread([&io_context, &network_completion](std::stop_token token)
        {
            std::stop_callback callback(token, [&io_context]()
            {
                io_context.stop();
            });

            try
            {
                io_context.run();
                network_completion.set_value();
            }
            catch (...)
            {
                network_completion.set_exception(std::current_exception());
            }
        });

        // A handler exception could terminate run() before registration finishes.
        while (registration.wait_for(std::chrono::milliseconds(100)) !=
               std::future_status::ready)
        {
            if (network_result.wait_for(std::chrono::seconds(0)) ==
                std::future_status::ready)
            {
                network_result.get();
                throw std::runtime_error("Network thread exited before registration.");
            }
        }

        const client::RegistrationResult result = registration.get();
        const bool registered = result.status == client::RegistrationStatus::Accepted;

        if (!registered)
        {
            spdlog::error("Registration failed: {}", result.message);
        }
        else
        {
            spdlog::info("Connected as {}. Type messages, or /quit to exit.", username);

            std::string line;

            while (network_result.wait_for(std::chrono::seconds(0)) !=
                       std::future_status::ready && std::getline(std::cin, line))
            {
                line = common::strip_cr(line);

                if (line == "/quit")
                    break;

                if (network_result.wait_for(std::chrono::seconds(0)) ==
                    std::future_status::ready)
                    break;

                if (line.size() > common::max_message_length)
                {
                    spdlog::error("Message too long (maximum {} bytes).",
                                  common::max_message_length);
                    continue;
                }

                if (!line.empty())
                {
                    asio::post(io_context, [chat_client, line]()
                    {
                        chat_client->send(line);
                    });
                }
            }
        }

        asio::post(io_context, [chat_client]()
        {
            chat_client->stop();
        });

        // Explicit join permits graceful draining. On exception, jthread's
        // destructor requests stop and the stop callback releases run().
        network_thread.join();
        network_result.get();

        return registered ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    catch (const std::exception& error)
    {
        spdlog::error("Client error: {}", error.what());
        return EXIT_FAILURE;
    }
    catch (...)
    {
        spdlog::error("Client error: unknown exception.");
        return EXIT_FAILURE;
    }
}
