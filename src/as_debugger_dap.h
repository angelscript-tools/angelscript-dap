// MIT Licensed
// see https://github.com/Paril/angelscript-debugger

#pragma once

#include <angelscript.h>
#include <atomic>
#include <dap/io.h>
#include <dap/network.h>
#include <dap/protocol.h>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

BEGIN_AS_NAMESPACE

class asIDBDebugger;
class asIDBDAPClient;

/**
 * @brief Runs a TCP DAP listener and forwards client requests to an AngelScript debugger.
 * @note The debugger is borrowed and must outlive the server.
 * @note Serialize listener startup and shutdown with calls that query or use the listener.
 */
class asIDBDAPServer
{
  public:
    /** @brief Stores the requested TCP port, which can differ from the listener port when fallback is enabled. */
    int port;
    /** @brief Records the selected TCP port while the listener is running, or zero when stopped. */
    int actual_port = 0;

    /**
     * @brief Reports the selected listener port when one has been set.
     * @return The selected port if positive, or the requested port otherwise.
     */
    int GetBoundPort() const
    {
        return actual_port > 0 ? actual_port : port;
    }

    /** @brief Points to the debugger used by clients accepted by this listener. */
    asIDBDebugger* dbg;

    /** @brief Defines the callback that receives listener startup diagnostics. */
    using Notice = std::function<void(const std::string&)>;
    /**
     * @brief Configures the listener and the debugger to use for incoming sessions.
     * @param[in] port Requested TCP port.
     * @param[in] debugger Borrowed debugger that handles DAP requests.
     * @param[in] host Bind address passed to the TCP listener.
     * @param[in] fallbackPorts Whether to probe the requested port and up to ten subsequent ports.
     * @param[in] notice Optional callback for startup failures and fallback port notices.
     * @param[in] acceptLaunch Whether to acknowledge a launch request for an already running host.
     */
    asIDBDAPServer(int port, asIDBDebugger* debugger, std::string host = "0.0.0.0", bool fallbackPorts = true,
                   Notice notice = {}, bool acceptLaunch = false);

    /** @brief Shuts down the active session and listener during destruction. */
    virtual ~asIDBDAPServer();

    // queries
    bool ServerActive()
    {
        return server.get() != nullptr;
    }
    bool IsRunning()
    {
        return ServerActive();
    }
    /**
     * @brief Checks for a client object while the listener is active.
     * @return True while the listener is active and a client object exists. This can include the time before
     *     configuration completes or after the transport closes.
     */
    bool ClientConnected()
    {
        std::lock_guard<std::mutex> lock(clientMutex);
        return ServerActive() && client != nullptr;
    }

    /**
     * @brief Starts accepting DAP connections on the configured address.
     * @return True if startup succeeds or the listener already exists, or false on startup failure.
     */
    bool StartServer();
    /** @brief Sends termination and exit events to the current session before stopping the listener. */
    void StopServer();
    /** @brief Releases the active client object if its session has requested termination. */
    void Tick();
    /**
     * @brief Checks whether the active client has completed DAP configuration.
     * @return True if a client object exists, configuration is complete, the transport is open, and the termination
     *     flag is clear.
     */
    bool ClientConfigured() const;

    /**
     * @brief Sends a typed DAP event when the listener has a client.
     * @tparam T DAP event type supported by the protocol serializer.
     * @param[in] event Payload to serialize for the current session.
     */
    template <typename T> void SendEventToClient(const T& event)
    {
        const dap::TypeInfo* typeinfo = dap::TypeOf<T>::type();
        SendEventToClient(typeinfo, &event);
    }

  protected:
    std::string host;
    bool fallbackPorts;
    Notice notice;
    bool acceptLaunch;

    // server ptr
    std::unique_ptr<dap::net::Server> server;

    // connected client (thread-safe)
    mutable std::mutex clientMutex;
    std::shared_ptr<asIDBDAPClient> client;

    void ClientConnected(const std::shared_ptr<dap::ReaderWriter>& socket);
    void ClientError(const char* msg);
    void SendEventToClient(const dap::TypeInfo* typeinfo, const void* event);
};

END_AS_NAMESPACE
