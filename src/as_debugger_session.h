// SPDX-License-Identifier: MIT
#pragma once

#include "as_debugger.h"
#include "as_debugger_dap.h"

#include <atomic>
#include <condition_variable>
#include <mutex>

BEGIN_AS_NAMESPACE

/**
 * @brief Bridges debugger stops, source requests, and log output to a DAP session.
 * @note When suspended, the execution thread periodically services listener cleanup while waiting for Resume.
 */
class asIDBDAPDebugger : public asIDBDebugger
{
  public:
    /**
     * @brief Points to the borrowed server used to notify and service the current client.
     * @warning Before changing the pointer or destroying the server, ensure all debugger access to it has stopped,
     *     including log calls and the suspension loop. The pointer is read without synchronization.
     * @note A null pointer disables event delivery.
     */
    asIDBDAPServer* dap_server = nullptr;

    /**
     * @brief Creates a debugger whose suspend loop can depend on an active DAP client.
     * @param[in] workspace Borrowed workspace for source lookup and tracking script engines.
     * @param[in] adapter Borrowed adapter for registered host types.
     * @param[in] requireClient When true, skip suspension at entry if the server is null or has no configured
     *     client. During suspension, the wait loop checks for client loss only while the server pointer is set.
     */
    asIDBDAPDebugger(asIDBWorkspace* workspace, const asIDBHostAdapter& adapter, bool requireClient = false);
    /**
     * @brief Clears suspension and notifies the wait condition during destruction.
     * @pre Resume suspended execution and wait for any active Suspend() call to return before destroying the debugger.
     */
    virtual ~asIDBDAPDebugger() override;

    /**
     * @brief Looks up the contents of a script section through the workspace.
     * @param[in] section NUL-terminated section name used by the script engine.
     * @return Source contents, or an empty string if there is no section, no workspace, or no source text.
     */
    virtual std::string FetchSource(const char* section) override;
    /**
     * @brief Attempts to send a DAP console output event when the listener is active and a client object exists.
     * @param[in] msg Text to offer to the current client, including before DAP configuration completes.
     */
    virtual void SendLogOutput(const std::string& msg) override;

  protected:
    virtual void Suspend() override;
    virtual void Resume() override;
    virtual std::unique_ptr<asIDBCache> CreateCache(asIScriptContext* ctx) override;

  private:
    const bool m_requireClient;
    std::recursive_mutex m_suspendMutex;
    std::condition_variable_any m_cv;
    std::atomic_bool m_suspended = false;
};

END_AS_NAMESPACE
