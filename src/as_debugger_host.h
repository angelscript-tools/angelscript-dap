// SPDX-License-Identifier: MIT
#pragma once

#include <angelscript.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

BEGIN_AS_NAMESPACE

/** @brief Identifies why the debugger is inspecting a host object. */
enum class asIDBInspection
{
    /** @brief Indicates rendering for the variables view. */
    Variables,
    /** @brief Indicates evaluation of a debugger expression. */
    Expression,
    /** @brief Indicates lookup of an expression member such as an array's length. */
    Member
};

/**
 * @brief Carries array metadata and borrowed adapter state for element reads.
 * @note The adapter's backing storage must remain valid while the view is used.
 */
struct asIDBArrayView
{
    /** @brief Gives the exclusive upper bound for element indices. */
    std::size_t count = 0;
    /** @brief Identifies the AngelScript type shared by the array elements. */
    int elementTypeId = 0;
    /** @brief Holds opaque state for the adapter's element reads. */
    const void* storage = nullptr;
    std::size_t stride = 0;
};

/**
 * @brief Describes a named dictionary value returned by a host adapter.
 * @note The key is copied. The address borrows the dictionary's storage.
 */
struct asIDBDictionaryEntry
{
    /** @brief Names the entry when it appears as a debugger child. */
    std::string key;
    /** @brief Identifies the AngelScript type of the value stored under the key. */
    int typeId;
    /** @brief Points to the value storage or to the slot for an object handle. */
    void* address;
};

/**
 * @brief Adapts host-registered strings, arrays, dictionaries, and indexable objects for debugger inspection.
 * @note The debugger borrows the adapter and the storage the adapter exposes.
 */
class asIDBHostAdapter
{
  public:
    /** @brief Allows destruction of an owned adapter through the base type. */
    virtual ~asIDBHostAdapter() = default;

    /**
     * @brief Tests whether a type is supported for string byte reads.
     * @param[in] type AngelScript metadata for the type being inspected, which can be null.
     * @return True if the adapter recognizes the type for this operation.
     */
    virtual bool IsStringType(asITypeInfo* type) const = 0;
    /**
     * @brief Tests whether a type is supported for array inspection and element reads.
     * @param[in] type AngelScript metadata for the type being inspected, which can be null.
     * @return True if the adapter recognizes the type for this operation.
     */
    virtual bool IsArrayType(asITypeInfo* type) const = 0;
    /**
     * @brief Tests whether a type is supported for dictionary size and entry reads.
     * @param[in] type AngelScript metadata for the type being inspected, which can be null.
     * @return True if the adapter recognizes the type for this operation.
     */
    virtual bool IsDictionaryType(asITypeInfo* type) const = 0;

    /**
     * @brief Reads bytes from a host string or queries its full length.
     * @param[in] type AngelScript metadata used to recognize the string representation.
     * @param[in] object Address of the host string object.
     * @param[out] buffer Destination for up to capacity minus one bytes followed by a NUL when capacity is nonzero.
     * @param[in] capacity Size of the destination in bytes. Zero requests only the length and permits a null buffer.
     * @param[out] length Full byte length of the string on success, including any bytes omitted from the buffer.
     * @param[in] usage Inspection operation requesting the string.
     * @return True if the adapter could inspect the string.
     */
    virtual bool ReadString(asITypeInfo* type, const void* object, char* buffer, std::size_t capacity,
                            std::size_t& length, asIDBInspection usage) const = 0;

    /**
     * @brief Collects the metadata and adapter state needed to inspect an array.
     * @param[in] type AngelScript metadata used to recognize the array representation.
     * @param[in] object Address of the host array object.
     * @param[out] view Element count, type ID, and any adapter state used by subsequent reads.
     * @param[in] usage Inspection operation requesting the array.
     * @return True if the adapter produced a view, including for an empty array.
     */
    virtual bool InspectArray(asITypeInfo* type, const void* object, asIDBArrayView& view,
                              asIDBInspection usage) const = 0;
    /**
     * @brief Obtains the address of an array element for debugger inspection.
     * @param[in] view Metadata and adapter state from InspectArray.
     * @param[in] index Zero-based position within the array.
     * @param[out] address Address of the value or the handle slot, borrowing the array's storage.
     * @return True if the adapter obtained the element address.
     */
    virtual bool ReadArrayElement(const asIDBArrayView& view, std::size_t index, void*& address) const = 0;
    /**
     * @brief Supports optional numeric indexing of host objects such as native vectors.
     * @param[in] type AngelScript metadata used to recognize the host object.
     * @param[in] object Address of the host object to index.
     * @param[in] index Signed position requested by the expression evaluator.
     * @param[out] value Numeric component read on success.
     * @return True on a successful read. The default implementation returns false.
     */
    virtual bool ReadIndexedFloat([[maybe_unused]] asITypeInfo* type, [[maybe_unused]] const void* object,
                                  [[maybe_unused]] std::int64_t index, [[maybe_unused]] float& value) const
    {
        return false;
    }

    /**
     * @brief Queries the number of entries available for dictionary inspection.
     * @param[in] object Address of a host object recognized as a dictionary.
     * @param[out] count Number of entries on success.
     * @return True if the adapter obtained a count, including zero for an empty dictionary.
     */
    virtual bool GetDictionarySize(const void* object, std::size_t& count) const = 0;
    /**
     * @brief Copies dictionary keys and type IDs and exposes the corresponding entry addresses.
     * @param[in] object Address of a host object recognized as a dictionary.
     * @param[out] entries Destination for entries whose addresses follow the array element convention.
     * @param[in] capacity Maximum number of entries that fit in the destination.
     * @return Number of entries written. Zero means the adapter produced no entries.
     */
    virtual std::size_t ReadDictionary(const void* object, asIDBDictionaryEntry* entries,
                                       std::size_t capacity) const = 0;
};

/**
 * @brief Runs a DAP listener for a host's AngelScript engine and contexts.
 * @note Build the script modules before construction and keep them stable while the debugger is active.
 * @note Call Poll between context executions to service the listener.
 * @warning Drive the API and script execution from one host thread. The engine and adapter must outlive this debugger.
 * @warning Detach each context before releasing it or destroying the debugger.
 */
class asIDBHostDebugger
{
  public:
    /**
     * @brief Creates a debugger and indexes sources from the engine's compiled modules.
     * @param[in] engine Host engine whose modules and contexts will be debugged.
     * @param[in] adapter Host-specific object inspection implementation.
     * @param[in] sourceDirectory Base directory for resolving script section names to files.
     */
    asIDBHostDebugger(asIScriptEngine* engine, const asIDBHostAdapter& adapter, std::string_view sourceDirectory = ".");
    /**
     * @brief Destroys the debugger and shuts down its listener if one was started.
     * @warning Detach all contexts before destruction.
     */
    ~asIDBHostDebugger();

    /**
     * @brief Starts the listener on the requested address and port.
     * @param[in] host Bind address for incoming DAP connections.
     * @param[in] port TCP port in the range 1 through 65535.
     * @return True if the listener starts. False for invalid input, an existing listener, or startup failure.
     */
    bool Start(std::string_view host = "127.0.0.1", int port = 9002);
    /**
     * @brief Polls until a connected client completes DAP configuration.
     * @return True when the client is configured, or false if no listener was started.
     * @warning This blocks the host thread until configuration completes when a listener exists.
     */
    bool WaitForClient();
    /** @brief Services listener cleanup and clears pending stepping for an inactive context. */
    void Poll();

    /**
     * @brief Installs line and exception callbacks on a context before script execution.
     * @param[in,out] context Context from the configured engine whose line and exception callback slots are taken over.
     * @return True if both callbacks were installed. False for an invalid context or failed registration.
     * @warning A registration failure clears both slots, including any callbacks previously installed by the host.
     */
    bool AttachContext(asIScriptContext* context);
    /**
     * @brief Clears the line and exception callbacks and cancels stepping for the context.
     * @param[in,out] context Context to detach. Null or a context from a different engine is ignored.
     */
    void DetachContext(asIScriptContext* context);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

END_AS_NAMESPACE
