// MIT Licensed
// see https://github.com/Paril/angelscript-debugger

#pragma once

#include "as_debugger_host.h"
#include "as_expr_ast.h"
#include "as_helpers.h"
#include "as_safe_memory.h"

#include <angelscript.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

BEGIN_AS_NAMESPACE

/** @brief Identifies a script type and its modifiers for type-name lookup. */
struct asIDBTypeId
{
    /** @brief Stores the AngelScript identifier before display modifiers are applied. */
    int typeId = 0;
    /** @brief Records reference and const modifiers needed for display. */
    asETypeModifiers modifiers = asTM_NONE;

    /**
     * @brief Checks whether two keys describe the same type and modifiers.
     * @param[in] other Type key to compare against.
     * @return True if both components compare equal.
     */
    constexpr bool operator==(const asIDBTypeId& other) const
    {
        return typeId == other.typeId && modifiers == other.modifiers;
    }
};

/**
 * @brief Mixes a value's hash into an accumulated hash for a compound key.
 * @tparam T Value type supported by std::hash.
 * @param[in,out] seed Accumulated hash to update.
 * @param[in] v Value whose hash contributes to the key.
 */
template <class T> inline void asIDBHashCombine(size_t& seed, const T& v)
{
    seed ^= std::hash<T>()(v) + 0x9e3779b9 + (seed << 6) + (seed >> 2);
}

/** @brief Hashes the type ID and modifiers for type-name cache lookup. */
struct asIDBTypeIdHash
{
    /**
     * @brief Hashes a type key including its modifiers.
     * @param[in] key Script type and modifiers to hash.
     * @return Hash for use in the type-name cache.
     */
    inline std::size_t operator()(const asIDBTypeId& key) const
    {
        size_t h = std::hash<int>()(key.typeId);
        asIDBHashCombine(h, std::hash<asETypeModifiers>()(key.modifiers));
        return h;
    }
};

/** @brief Owns formatted names indexed by type ID and modifiers. */
using asIDBTypeNameMap = std::unordered_map<asIDBTypeId, std::string, asIDBTypeIdHash>;

/**
 * @brief Describes the storage and type of a value being inspected.
 * @warning Keep the underlying storage valid while using this record. Its pointer does not extend the value's lifetime.
 */
struct asIDBVarAddr
{
    /** @brief Identifies the script type, or zero when no type is recorded. */
    int typeId = 0;
    /** @brief Records constness as metadata. */
    bool constant = false;
    /** @brief Points to the value or handle slot, or is null when there is no storage. */
    void* address = nullptr;

    /** @brief Creates an untyped record with no storage address. */
    asIDBVarAddr() = default;

    /**
     * @brief Records the type and address of a value without taking ownership.
     * @param[in] typeId AngelScript type ID, including handle flags if present.
     * @param[in] constant Constness metadata supplied by the caller.
     * @param[in] address Address of the value or handle slot.
     */
    constexpr asIDBVarAddr(int typeId, bool constant, void* address)
        : typeId(typeId), constant(constant), address(address)
    {
    }
    asIDBVarAddr(const asIDBVarAddr&) = default;

    /**
     * @brief Interprets the stored address as a value pointer or a handle slot.
     * @tparam T Type used to interpret the returned address.
     * @param[in] reference Whether to return the handle slot when the value is a handle.
     * @return A borrowed pointer, or null if the address or the requested handle target is null.
     */
    template <typename T> T* ResolveAs(bool reference = false) const
    {
        if (!address)
            return nullptr;
        else if (typeId & (asTYPEID_HANDLETOCONST | asTYPEID_OBJHANDLE))
        {
            if (reference)
                return reinterpret_cast<T*>(address);
            T** ptr = reinterpret_cast<T**>(address);
            if (!ptr)
                return nullptr;
            return *ptr;
        }
        return reinterpret_cast<T*>(address);
    }

    /**
     * @brief Looks up the size for this variable's recorded type.
     * @param[in] engine Engine used to look up registered and primitive type sizes.
     * @return Size in bytes, or zero when the type ID is zero.
     */
    size_t GetSize(asIScriptEngine* engine) const
    {
        if (typeId == 0)
            return 0;
        else if (auto type = engine->GetTypeInfoById(typeId))
            return type->GetSize();
        else
            return engine->GetSizeOfPrimitiveType(typeId);
    }
};

/** @brief Stores an unqualified variable name and an optional namespace. */
struct asIDBVarName
{
    /** @brief Owns the unqualified name used in lookups and display. */
    std::string name;
    /** @brief Owns the namespace qualifier for globals when one is available. */
    std::string ns;

    /** @brief Creates an unqualified name with no text. */
    asIDBVarName() = default;

    /**
     * @brief Stores a name without a namespace qualifier.
     * @tparam T Input type convertible to the stored string.
     * @param[in] name Unqualified variable name to store.
     */
    template <typename T> asIDBVarName(T name) : name(name)
    {
    }

    /**
     * @brief Stores the namespace and variable name for qualified display.
     * @tparam Ta Input type for the namespace text.
     * @tparam Tb Input type for the variable name.
     * @param[in] ns Namespace qualifier to store.
     * @param[in] name Unqualified variable name to store.
     */
    template <typename Ta, typename Tb> asIDBVarName(Ta ns, Tb name) : name(name), ns(ns)
    {
    }

    /**
     * @brief Compares namespaces using case-insensitive natural ordering.
     * @note Compares the unqualified names only when the namespaces match byte for byte. Different namespace
     *     spellings that compare equivalent leave the full names equivalent.
     * @param[in] b Variable name to compare against.
     * @return True if this name sorts before the other name.
     */
    inline bool operator<(const asIDBVarName& b) const
    {
        if (ns == b.ns)
            return asIDBNatILess()(name, b.name);

        return asIDBNatILess()(ns, b.ns);
    }

    /**
     * @brief Formats the variable name with its namespace prefix when present.
     * @return The qualified name, or the bare name when no namespace is stored.
     */
    inline std::string Combine() const
    {
        if (!ns.empty())
            return fmt::format("{}::{}", ns, name);
        return name;
    }
};

class asIDBDebugger;

/**
 * @brief Represents a variable, deferred property getter, or container in the debugger tree.
 * @warning A shared pointer keeps the node alive across resume or cache replacement. The debugger, frame, backing
 *     storage, containing variable, cached type name, and originating cache have independent lifetimes.
 */
struct asIDBVariable
{
    /** @brief Retains the variable node independently of its owning cache or parent. */
    using Ptr = std::shared_ptr<asIDBVariable>;
    /** @brief Refers to a variable without extending its lifetime. */
    using WeakPtr = std::weak_ptr<asIDBVariable>;
    /** @brief Groups variable links that do not retain their targets. */
    using WeakVector = std::vector<WeakPtr>;
    /** @brief Keeps child variables in insertion order. */
    using Vector = std::vector<Ptr>;
    /** @brief Looks up expandable variables by debugger reference ID. */
    using Map = std::unordered_map<int64_t, WeakPtr>;
    /** @brief Retains the variable objects owned by a cache. */
    using Set = std::unordered_set<Ptr>;

    /** @brief Orders variable pointers by the pointed-to variables' identifiers. */
    struct Less
    {
        /**
         * @brief Compares two live variable pointers for named-child ordering.
         * @param[in] a First non-null variable to compare.
         * @param[in] b Second non-null variable to compare.
         * @return True if the first variable sorts before the second.
         */
        inline bool operator()(const Ptr& a, const Ptr& b) const
        {
            return *a < *b;
        }
    };

    /**
     * @brief Orders variables by their debugger identifiers.
     * @param[in] b Variable to compare against.
     * @return True if this variable's identifier sorts before the other's.
     */
    inline bool operator<(const asIDBVariable& b) const
    {
        return identifier < b.identifier;
    }

    /** @brief Retains named children in display order. */
    using SortedSet = std::set<Ptr, Less>;

    /** @brief Refers to the debugger that supplies the active cache and host adapter. */
    asIDBDebugger& dbg;
    /** @brief Refers back to this variable for registration and evaluation without creating an ownership cycle. */
    WeakPtr ptr;

    /** @brief Provides the variable name and any qualifier for lookup and display. */
    asIDBVarName identifier;
    /** @brief Refers to the containing variable when this variable is a child. */
    WeakPtr owner;

    /** @brief Identifies the inspected storage, which may be absent for containers or deferred values. */
    asIDBVarAddr address{};

    /** @brief Records whether evaluation completed or a synthetic variable was populated. */
    bool evaluated = false;
    /** @brief Records whether the evaluator found children to expose. */
    bool expandable = false;
    /** @brief Owns the value text shown by the debugger after evaluation. */
    std::string value;
    /** @brief References the display type name, typically backed by the active cache. */
    std::string_view typeName;
    /** @brief Keeps a captured result alive when a child points into that result. */
    asIDBValue stackValue;

    /** @brief Points to the deferred getter to invoke when the variable is expanded. */
    asIScriptFunction* getter = nullptr;
    /** @brief Retains the diagnostic child created when getter execution fails. */
    Ptr get_evaluated;

    /** @brief Stores the cache reference for expansion, when one has been assigned. */
    std::optional<int64_t> expandRefId{};

    /** @brief Records whether expansion has already been attempted or the children were populated directly. */
    bool expanded = false;
    /** @brief Owns named children in natural display order. */
    SortedSet namedProps;
    /** @brief Owns children with bracket-prefixed names in insertion order. */
    Vector indexedProps;

    /**
     * @brief Creates an unpopulated variable tied to a debugger.
     * @param[in] dbg Debugger that will supply the cache and evaluator.
     * @note Use asIDBCache::CreateVariable to register the variable and initialize its self link.
     */
    asIDBVariable(asIDBDebugger& dbg) : dbg(dbg)
    {
    }

    /**
     * @brief Creates a cached child and attempts to insert it into the named or indexed collection.
     * @param[in] identifier Names beginning with '[' are appended to the indexed collection. All others, including
     *     empty names, use the named collection, which keeps any existing child with a comparator-equivalent name.
     * @param[in] address Value storage or an empty record for a synthetic child.
     * @param[in] typeName Borrowed display type name that must remain valid while the child uses it.
     * @return The newly created child, even when named insertion keeps an equivalent child.
     * @pre The original stop and its cache are still active.
     */
    Ptr CreateChildVariable(asIDBVarName identifier, asIDBVarAddr address, std::string_view typeName);

    /**
     * @brief Populates the variable's display state or registers a deferred getter for expansion.
     * @pre The original stop and its cache are still active, and the backing storage is live.
     */
    void Evaluate();
    /**
     * @brief Evaluates the variable and populates its children when it has an expansion reference.
     * @pre The original stop and its cache are still active, and the backing storage is live. Getter expansion also
     *     requires a live containing variable and receiver.
     * @warning Expanding a getter may execute script on the cached context.
     */
    void Expand();

    /** @brief Registers the variable for expansion if it has no reference in the active cache. */
    void SetRefId();
};

/** @brief Marks a system frame that has no script-local variables to enumerate. */
constexpr uint32_t SCOPE_SYSTEM = (uint32_t)-1;

/**
 * @brief Groups the parameters, locals, and temporaries for one stack frame.
 * @note The variable containers use storage and type names from the active cache.
 */
struct asIDBScope
{
    /** @brief Identifies the engine stack level, or SCOPE_SYSTEM for a system frame. */
    uint32_t offset;
    /** @brief Owns the scope node for declared function parameters. */
    asIDBVariable::Ptr parameters;
    /** @brief Owns the scope node for named locals and the receiver when available. */
    asIDBVariable::Ptr locals;
    /** @brief Owns the scope node for unnamed or compiler-generated temporaries. */
    asIDBVariable::Ptr registers;

    /** @brief Maps engine variable indices to the corresponding visible variables. */
    std::unordered_map<uint32_t, asIDBVariable::WeakPtr> local_by_index;
    /** @brief Refers to the method receiver when the frame has one. */
    asIDBVariable::WeakPtr this_ptr;

    /**
     * @brief Creates scope nodes and fills them with variables visible at the given stack level.
     * @param[in] offset AngelScript stack level, or SCOPE_SYSTEM to skip variable enumeration.
     * @param[in,out] dbg Debugger whose active cache receives the scope nodes.
     * @param[in] function Function describing the frame, or null to skip variable enumeration.
     */
    asIDBScope(asUINT offset, asIDBDebugger& dbg, asIScriptFunction* function);

  private:
    void CalcLocals(asIDBDebugger& dbg, asIScriptFunction* function, asIDBVariable::Ptr& container);
};

/** @brief Stores the source position, function, and variable scope for a cached frame. */
struct asIDBCallStackEntry
{
    /** @brief Stores the frame ID assigned by the debugger. */
    int64_t id;
    /** @brief Owns the function declaration used to label the frame. */
    std::string declaration;
    /** @brief Borrows the engine's source section name, which can be empty. */
    std::string_view section;
    /** @brief Stores the engine's source coordinates, with zero used for missing coordinates. */
    int row, column;
    /** @brief Points to the borrowed function for this frame, or null when no function is available. */
    asIScriptFunction* func = nullptr;
    /** @brief Keeps the variable containers and engine stack offset for this frame. */
    asIDBScope scope;
};

/** @brief Stores cached frames in the order presented by the debugger. */
using asIDBCallStackVector = std::vector<asIDBCallStackEntry>;

/** @brief Provides extension points for formatting and expanding debugger variables. */
class asIDBTypeEvaluator
{
  public:
    /**
     * @brief Populates value text and expandability for a variable. The base implementation has no effect.
     * @param[in,out] var Variable whose inspected value and display state are available to the evaluator.
     */
    virtual void Evaluate(asIDBVariable::Ptr var) const
    {
    }

    /**
     * @brief Populates children when the debugger requests expansion. The base implementation has no effect.
     * @param[in,out] var Parent variable to populate with named or indexed children.
     */
    virtual void Expand(asIDBVariable::Ptr var) const
    {
    }
};

/**
 * @brief Formats a primitive from its stored representation.
 * @tparam T Primitive type to load and format.
 */
template <typename T> class asIDBPrimitiveTypeEvaluator : public asIDBTypeEvaluator
{
  public:
    /**
     * @brief Loads the primitive at the variable address and formats it as text.
     * @param[in,out] var Variable with a live primitive address, whose display value is updated.
     */
    virtual void Evaluate(asIDBVariable::Ptr var) const override;
};

/** @brief Inspects registered objects, their properties, and their iteration methods. */
class asIDBObjectTypeEvaluator : public asIDBTypeEvaluator
{
  public:
    /**
     * @brief Formats an object summary and determines whether inspection can expose children.
     * @param[in,out] var Object variable whose display state is updated.
     * @warning Counting enumerable elements may execute script on the cached context.
     */
    virtual void Evaluate(asIDBVariable::Ptr var) const override;

    /**
     * @brief Adds object properties, deferred getters, and iterable values as children.
     * @param[in,out] var Object variable whose child collections are populated.
     * @warning Enumerating iterable values may execute script on the cached context.
     */
    virtual void Expand(asIDBVariable::Ptr var) const override;

  protected:
    // convenience function that queries the properties of the given
    // address (and object, if set) of the given type.
    void QueryVariableProperties(asIDBVariable::Ptr var) const;

    // convenience function that queries for getter property functions.
    void QueryVariableGetters(asIDBVariable::Ptr var) const;

    // convenience function to check the above two
    // to see if we have anything to expand.
    bool CanExpand(asIDBVariable::Ptr var) const;

    // convenience function to check if a function is
    // a compatible getter method
    bool IsCompatibleGetter(asIScriptFunction* function) const;

    // convenience function that iterates the opFor* of the given
    // address (and object, if set) of the given type. If positive,
    // a specific index will be used.
    void QueryVariableForEach(asIDBVariable::Ptr var, int index = -1) const;
};

/** @brief Uses the host adapter to summarize array values and expose indexed children. */
class asIDBArrayTypeEvaluator : public asIDBTypeEvaluator
{
  public:
    /**
     * @brief Formats the number of array elements or a null or invalid array message.
     * @param[in,out] var Array variable whose display state and expandability are updated.
     */
    virtual void Evaluate(asIDBVariable::Ptr var) const override;
    /**
     * @brief Adds readable indices from the first 256 array slots and a notice when further elements exist.
     * @param[in,out] var Array variable whose child collections are populated.
     */
    virtual void Expand(asIDBVariable::Ptr var) const override;
};

/** @brief Uses the host adapter to summarize dictionaries and expose their entries. */
class asIDBDictionaryTypeEvaluator : public asIDBTypeEvaluator
{
  public:
    /**
     * @brief Formats the dictionary entry count or a null or invalid dictionary message.
     * @param[in,out] var Dictionary variable whose display state and expandability are updated.
     */
    virtual void Evaluate(asIDBVariable::Ptr var) const override;
    /**
     * @brief Adds up to 1,000 dictionary entries returned by the host adapter.
     * @param[in,out] var Dictionary variable whose child collections are populated.
     */
    virtual void Expand(asIDBVariable::Ptr var) const override;
};

/**
 * @brief Caches stack frames, variables, and type names for a stopped context.
 * @note The cache retains a context reference but borrows its debugger.
 * @warning The cache methods rely on the caller to serialize access and keep the inspected script state stable.
 */
class asIDBCache
{
  private:
    asIDBCache() = delete;
    asIDBCache(const asIDBCache&) = delete;
    asIDBCache& operator=(const asIDBCache&) = delete;

  public:
    /** @brief Holds a retained reference to the context being inspected. */
    asIScriptContext* ctx;

    /** @brief Owns the display names returned by GetTypeNameFromType. */
    asIDBTypeNameMap type_names;

    /** @brief Stores frames and scopes populated on the first stack query. */
    asIDBCallStackVector call_stack;

    /** @brief Holds the combined globals container used for expression lookup. */
    asIDBVariable::Ptr globals;
    /** @brief Associates each inspected module with its cached globals. */
    std::unordered_map<asIScriptModule*, asIDBVariable::Ptr> module_globals;
    /** @brief Holds the separate container for registered engine properties. */
    asIDBVariable::Ptr engine_globals;
    asIDBVariable::Ptr other_modules_container;

    /** @brief Keeps cached variables alive, including those addressed only by weak links. */
    asIDBVariable::Set variables;

    /** @brief Maps expansion reference IDs to weak links to variables. */
    asIDBVariable::Map variable_refs;

    /** @brief Refers to the debugger that owns the cache and supplies evaluators and frame IDs. */
    asIDBDebugger& dbg;

    /**
     * @brief Creates an empty cache and retains the context for inspection.
     * @param[in] dbg Borrowed debugger that must outlive the cache.
     * @param[in] ctx Non-null context retained until cache destruction.
     */
    inline asIDBCache(asIDBDebugger& dbg, asIScriptContext* ctx) : dbg(dbg), ctx(ctx)
    {
        ctx->AddRef();
    }

    /** @brief Releases the reference to the inspected context. */
    virtual ~asIDBCache()
    {
        ctx->Release();
    }

    /**
     * @brief Allows a replacement cache to recover state from the previous cache.
     * @param[in,out] cache Previous cache supplied before replacement.
     * @note The base implementation is a no-op.
     */
    virtual void Restore(asIDBCache& cache);

    /** @brief Builds the combined globals lookup container once for the inspected context. */
    virtual void CacheGlobals();

    /**
     * @brief Builds a separate globals container for a module if needed.
     * @param[in] module Module to inspect, or null to skip the operation.
     */
    virtual void CacheGlobalsForModule(asIScriptModule* module);
    /** @brief Builds the separate registered-property container once for the inspected engine. */
    virtual void CacheEngineGlobals();
    /**
     * @brief Looks up a previously cached module's globals container.
     * @param[in] module Module whose globals were cached.
     * @return The cached container, or null for a null module or missing cache entry.
     */
    virtual asIDBVariable::Ptr GetModuleGlobals(asIScriptModule* module);
    /**
     * @brief Accesses the separate container for registered engine properties.
     * @return The container, or null before engine globals are cached.
     */
    virtual asIDBVariable::Ptr GetEngineGlobals();
    /**
     * @brief Collects the globals of modules other than the active module into one container.
     * @param[in] activeModule Module to exclude from the result.
     * @return The container, possibly with no children, or null if the context or engine is absent or has at most one
     *     module.
     */
    virtual asIDBVariable::Ptr GetOtherModules(asIScriptModule* activeModule);

    /** @brief Captures frames and their variable scopes on the first query with a context. */
    virtual void CacheCallstack();

    /** @brief Allows derived caches to refresh cached debugger state. The base implementation has no effect. */
    virtual void Refresh();

    /**
     * @brief Formats and caches a debugger type name with its qualifiers.
     * @param[in] id Script type ID and modifiers to format.
     * @return A view of the cached type name, using "???" for an unknown type name.
     * @note The view is valid while the corresponding cache entry remains alive.
     */
    virtual const std::string_view GetTypeNameFromType(asIDBTypeId id);

    /**
     * @brief Resolves a script or native property address from a typed object address.
     * @param[in] id Record describing the object or handle that owns the property.
     * @param[in] propertyIndex Engine property index used for script objects.
     * @param[in] offset Byte offset of a native property within its containing object.
     * @param[in] compositeOffset Byte offset of the native composite storage within the object.
     * @param[in] isCompositeIndirect Whether the composite storage contains a pointer to load first.
     * @return A borrowed property pointer, or null if the base, property, or indirect address cannot be resolved.
     */
    virtual void* ResolvePropertyAddress(const asIDBVarAddr& id, int propertyIndex, int offset, int compositeOffset,
                                         bool isCompositeIndirect);

    /**
     * @brief Selects a formatter and expander for a runtime value.
     * @param[in] id Type and storage used to distinguish null, uninitialized, and supported values.
     * @return A reference to the selected evaluator, including a fallback for unrecognized types.
     */
    virtual const asIDBTypeEvaluator& GetEvaluator(const asIDBVarAddr& id) const;

    /**
     * @brief Resolves a variable name with optional member or index selectors.
     * @param[in] expr Variable lookup text, optionally namespace-qualified or followed by selectors such as .name or
     *     [0].
     * @param[in] stack_index Valid cached frame index for local lookup, or std::nullopt for a global lookup.
     * @return A weak variable link on success, or a diagnostic for an empty, unresolved, or ambiguous expression.
     * @note This uses the variable tree and its child names. See as_expr::Parser for the breakpoint expression
     *     evaluator.
     */
    virtual asIDBExpected<asIDBVariable::WeakPtr> ResolveExpression(std::string_view expr,
                                                                    std::optional<int> stack_index);

    /**
     * @brief Traverses the variable tree using the remaining member or index selectors.
     * @param[in] var Starting variable, which must still be alive when selectors remain.
     * @param[in] rest Remaining selectors.
     * @return A weak variable link, or a diagnostic if a requested child cannot be resolved. An empty suffix
     *     returns the input link as a successful result even if the link has expired.
     */
    virtual asIDBExpected<asIDBVariable::WeakPtr> ResolveSubExpression(asIDBVariable::WeakPtr var,
                                                                       const std::string_view rest);

    /**
     * @brief Registers a blank variable with the cache and initializes its weak self link.
     * @return A shared pointer to the new variable.
     */
    asIDBVariable::Ptr CreateVariable()
    {
        asIDBVariable::Ptr ptr = std::make_shared<asIDBVariable>(dbg);
        ptr->ptr = ptr;
        return *variables.emplace(ptr).first;
    }
};

/** @brief Stores a source breakpoint and any parsed conditions or logpoint template. */
struct asIDBBreakpoint
{
    /** @brief Stores the source line tested by the debugger. */
    int line;
    /** @brief Restricts the breakpoint to this column when the value is present and positive. */
    std::optional<int> column;
    /** @brief Owns the requested conditional expression text. */
    std::string condition;
    /** @brief Owns the requested rule text for breakpoint hit counts. */
    std::string hitCondition;
    /** @brief Owns the requested logpoint text, which is emitted instead of a stop when present. */
    std::string logMessage;
    /** @brief Counts matching visits that passed the expression condition. */
    mutable int hitCount = 0;
    /** @brief Points to the parsed condition, or is null when absent or invalid. */
    as_expr::NodePtr conditionAst;
    /** @brief Owns the diagnostic for a condition that failed to parse. */
    std::string conditionError;
    /** @brief Stores the parsed comparison applied after incrementing the hit count. */
    as_expr::HitCondition hitRule;
    /** @brief Stores the parsed segments for rendering logpoint text. */
    as_expr::LogTemplate logTemplate;
    /** @brief Records whether the condition parse error has already been reported. */
    mutable bool warnedError = false;
};

/** @brief Groups line breakpoints for a single script section. */
using asIDBSectionBreakpoints = std::vector<asIDBBreakpoint>;

// TODO: class/namespace specifier
/** @brief Stores function breakpoint names for lookup by the current function's unqualified name. */
using asIDBSectionFunctionBreakpoints = std::unordered_set<std::string>;

/** @brief Controls how a line callback handles an explicit pause or stepping request. */
enum class asIDBAction : uint8_t
{
    /** @brief Leaves stopping decisions to configured breakpoints and callbacks. */
    None,
    /** @brief Stops at the next eligible line. */
    Pause,
    /** @brief Stops on the next eligible line, including inside a called function. */
    StepInto,
    /** @brief Stops on the next eligible line in the same function or a shallower frame. */
    StepOver,
    /** @brief Stops when execution reaches an eligible line in a shallower frame. */
    StepOut,
    /** @brief Resumes execution and clears pending stepping state. */
    Continue
};

/** @brief Stores a candidate breakpoint position for ordered lookup. */
struct asIDBLineCol
{
    /** @brief Stores the engine's source line and column, with zero column used when unavailable. */
    int line, col;

    /**
     * @brief Orders positions by line and breaks ties by column.
     * @param[in] o Position to compare against.
     * @return True if this position sorts before the other position.
     */
    constexpr bool operator<(const asIDBLineCol& o) const
    {
        return line == o.line ? col < o.col : line < o.line;
    }
};

/** @brief Associates a known script section name with its assigned source reference. */
struct asIDBSource
{
    /** @brief Owns the engine section name used for source lookups. */
    std::string section;
    /** @brief Stores the source reference assigned by the workspace. */
    uint64_t ref;

    /**
     * @brief Copies a section name and pairs it with the supplied source reference.
     * @param[in] v Section name to store.
     * @param[in] ref Workspace-assigned reference for the section.
     */
    asIDBSource(std::string_view v, uint64_t ref) : section(v), ref(ref)
    {
    }

    /** @brief Orders sources by section name and supports lookup by a borrowed name. */
    struct LessComparator
    {
        /** @brief Enables lookup by section name without constructing a source record. */
        using is_transparent = std::true_type;

        /**
         * @brief Compares section names lexicographically for ordered source lookup.
         * @param[in] a Section name to look up.
         * @param[in] b Source record to compare against.
         * @return True if the first section name sorts before the second.
         */
        bool operator()(const std::string_view& a, const asIDBSource& b) const
        {
            return a < b.section;
        }

        /**
         * @brief Compares section names lexicographically for ordered source lookup.
         * @param[in] a Source record to compare.
         * @param[in] b Section name to look up.
         * @return True if the first section name sorts before the second.
         */
        bool operator()(const asIDBSource& a, const std::string_view& b) const
        {
            return a.section < b;
        }

        /**
         * @brief Compares section names lexicographically for ordered source lookup.
         * @param[in] a First source record.
         * @param[in] b Second source record.
         * @return True if the first section name sorts before the second.
         */
        bool operator()(const asIDBSource& a, const asIDBSource& b) const
        {
            return a.section < b.section;
        }
    };

    /**
     * @brief Compares this source's section name with a lookup name.
     * @param[in] a Section name to compare against.
     * @return True if this section name sorts before the lookup name.
     */
    inline bool operator<(const std::string_view& a) const
    {
        return section < a;
    }
};

/** @brief Stores source records in section-name order for name lookup. */
using asIDBSectionSet = std::set<asIDBSource, asIDBSource::LessComparator>;
/** @brief Tracks the distinct engines available to a workspace. */
using asIDBEngineSet = std::unordered_set<asIScriptEngine*>;
/** @brief Indexes executable positions by borrowed script section name. */
using asIDBPotentialBreakpointMap = std::unordered_map<std::string_view, std::set<asIDBLineCol, std::less<>>>;

/**
 * @brief Tracks the script sources and executable positions visible to the debugger.
 * @warning The workspace borrows its engines and can borrow section names from their compiled modules.
 */
/*abstract*/ class asIDBWorkspace
{
  public:
    /** @brief Owns the known section names and the source references assigned to them. */
    asIDBSectionSet sections;

    /** @brief Stores borrowed engines used to discover sources and executable positions. */
    asIDBEngineSet engines;

    /** @brief Lists candidate line and column positions by section. */
    asIDBPotentialBreakpointMap potential_breakpoints;

    /** @brief Holds the next reference to assign to a newly discovered section. */
    uint64_t ref_id = 1;

    /**
     * @brief Registers the initial set of engines for source discovery.
     * @param[in] engines Borrowed engines to register. Null pointers are ignored.
     */
    asIDBWorkspace(std::initializer_list<asIScriptEngine*> engines)
    {
        for (auto& engine : engines)
            if (engine)
                this->engines.insert(engine);
    }

    /** @brief Allows destruction of an owned workspace through the base type. */
    virtual ~asIDBWorkspace()
    {
    }

    /**
     * @brief Registers a previously unknown section and assigns it the next source reference.
     * @param[in] section Script section name to copy if absent.
     */
    virtual void AddSection(std::string_view section)
    {
        if (auto it = sections.find(section); it == sections.end())
            sections.emplace(section, ref_id++);
    }

    /**
     * @brief Maps a client source path to the workspace's script section naming scheme.
     * @param[in] v Source path to translate.
     * @return The mapped section name, or an empty string if the workspace has no mapping.
     */
    virtual std::string PathToSection(const std::string_view v) const = 0;
    /**
     * @brief Maps an engine section name to a source path for the client.
     * @param[in] v Script section name to translate.
     * @return The mapped path, or an empty string to use a source reference instead.
     */
    virtual std::string SectionToPath(const std::string_view v) const = 0;

    /**
     * @brief Tests whether a source path and engine section name refer to the same section.
     * @param[in] path Client source path.
     * @param[in] section Engine section name.
     * @return True if the names match by the workspace's rules. The base implementation uses PathMatchesSection.
     */
    virtual bool MatchesSection(std::string_view path, std::string_view section) const
    {
        return PathMatchesSection(path, section);
    }

    /**
     * @brief Identifies sections that the debugger should skip while stepping.
     * @param[in] v Script section name being tested.
     * @return True if the workspace classifies the section as virtual.
     */
    virtual bool SectionIsVirtual(const std::string_view v) const = 0;

    /**
     * @brief Identifies sources that cannot map to executable sections.
     * @param[in] section Script section name being tested.
     * @return True for declaration-only sources. The base implementation always returns false.
     */
    virtual bool IsDeclarationOnlySource([[maybe_unused]] std::string_view section) const
    {
        return false;
    }

    /**
     * @brief Retrieves the source text for a script section.
     * @param[in] v Engine section name whose contents are requested.
     * @return Source text. Empty text can represent an empty or unavailable source.
     */
    virtual std::string SectionSource(const std::string_view v) const = 0;

    /**
     * @brief Allows a workspace to discover source sections from its registered engines.
     * @note The base implementation performs no discovery.
     */
    virtual void CompileScriptSources()
    {
    }
    /**
     * @brief Allows a workspace to build the index of executable source positions.
     * @note The base implementation performs no indexing.
     */
    virtual void CompileBreakpointPositions()
    {
    }
};

/**
 * @brief Reads source text from files and indexes positions from the compiled engines.
 * @warning Keep the compiled modules alive while the workspace uses their section names as position-index keys.
 */
class asIDBFileWorkspace : public asIDBWorkspace
{
    // base path for the workspace
    std::string base_path;

  public:
    /**
     * @brief Indexes script sources and breakpoint positions using a filesystem base directory.
     * @param[in] base_path Directory used to translate between section names and file paths.
     * @param[in] engines Borrowed engines containing the compiled modules to index.
     */
    asIDBFileWorkspace(std::string_view base_path, std::initializer_list<asIScriptEngine*> engines)
        : asIDBWorkspace(engines), base_path(base_path)
    {
        for (auto& engine : engines)
            if (engine)
                this->engines.insert(engine);

        CompileScriptSources();
        CompileBreakpointPositions();
    }

    /**
     * @brief Preserves known section names and tries to make other paths relative to the base directory.
     * @param[in] v Client path or known engine section name.
     * @return A known section name, relative path, or the input in generic path form if relative conversion fails.
     */
    virtual std::string PathToSection(const std::string_view v) const override;
    /**
     * @brief Resolves a section name against the workspace's base directory.
     * @param[in] v Script section name or path to resolve.
     * @return The normalized path, made absolute when possible.
     */
    virtual std::string SectionToPath(const std::string_view v) const override;

    /**
     * @brief Treats every section as nonvirtual when deciding where to step.
     * @param[in] v Section name supplied by the caller.
     * @return False for every section.
     */
    virtual bool SectionIsVirtual(const std::string_view v) const override
    {
        return false;
    }
    /**
     * @brief Recognizes generated declaration-only script sources by suffix.
     * @param[in] section Script section name being tested.
     * @return True if the section ends with ".as.predefined".
     */
    bool IsDeclarationOnlySource(std::string_view section) const override
    {
        return section.ends_with(".as.predefined");
    }

    /**
     * @brief Reads the resolved source file as binary data.
     * @param[in] v Script section name whose file is read.
     * @return File contents, or an empty string when the file cannot be opened or has no contents.
     */
    virtual std::string SectionSource(const std::string_view v) const override;

  private:
    void CompileScriptSources() override;
    void CompileBreakpointPositions() override;
};

/** @brief Associates borrowed source section names with their line breakpoints. */
using asIDBBreakpointMap = std::unordered_map<std::string_view, asIDBSectionBreakpoints>;

/**
 * @brief Manages context callbacks, breakpoint decisions, and the current inspection cache.
 * @warning Keep the debugger alive while a context has callbacks that target it.
 * @warning The workspace and adapter are borrowed and must remain valid while the debugger uses them.
 */
/*abstract*/ class asIDBDebugger
{
  public:
    /** @brief Guards coordinated debugger state updates such as breakpoint and cache changes. */
    std::recursive_mutex mutex;

    /** @brief Records the pending pause or step action considered by the line callback. */
    asIDBAction action = asIDBAction::None;
    /** @brief Records the starting stack depth for step-over and step-out decisions. */
    asUINT stack_size = 0;

    /** @brief Restricts a pending step to its originating context when available. */
    asIScriptContext* stepping_context = nullptr;
    /** @brief Records the starting function ID, or -1 when it is unknown. */
    int stepping_function_id = -1;
    /** @brief Records the action in effect at the latest stop for reporting its reason. */
    asIDBAction last_break_action = asIDBAction::None;

    /** @brief Enables stops from the script exception callback when requested. */
    bool break_on_exceptions = false;

    /** @brief Suppresses debugger line and exception callbacks during debugger-initiated execution. */
    std::atomic_bool internal_execution = false;

    /** @brief Points to the borrowed source workspace, which may be null. */
    asIDBWorkspace* workspace;
    /** @brief Refers to the borrowed adapter for inspection of host-registered types. */
    const asIDBHostAdapter& hostAdapter;
    /** @brief Stores source breakpoints keyed by section names whose storage must remain valid. */
    asIDBBreakpointMap breakpoints;
    /** @brief Stores names matched by the line callback for function breakpoints. */
    asIDBSectionFunctionBreakpoints function_breakpoints;

    /** @brief Records sections with known breakpoint entries. */
    std::unordered_set<std::string> bp_section_cache;
    /** @brief Records sections that missed breakpoint lookup since the last rebuild. */
    std::unordered_set<std::string> bp_negative_cache;
    /** @brief Summarizes positive breakpoint lines modulo 4096 for fast rejection. */
    std::array<std::atomic<uint64_t>, 64> line_bitmap{};
    /**
     * @brief Rebuilds the positive section cache and line bitmap and clears cached lookup misses.
     * @warning Hold mutex when calling this alongside debugger state updates.
     */
    void ClearBreakpointCaches();
    /**
     * @brief Rebuilds the fast-rejection bitmap from all configured positive breakpoint lines.
     * @warning Hold mutex while rebuilding from shared breakpoint state.
     */
    void RebuildLineBitmapLocked();

    /** @brief Owns the exception text used to describe the latest exception stop. */
    std::string last_exception_description;
    /** @brief Owns the formatted stack collected for a native binding error. */
    std::string last_exception_callstack;
    /** @brief Marks the current stop as exception-related for session reporting. */
    bool is_exception_break = false;
    /**
     * @brief Records a native binding error and stops in the supplied context.
     * @param[in,out] ctx Context to inspect and suspend. A null context is ignored.
     * @param[in] msg Error text to copy, or null to use the default diagnostic.
     * @warning Call on the execution thread without holding mutex, as required by DebugBreak().
     * @pre Serialize workspace access as for DebugBreak().
     * @note Errors during debugger-initiated execution are ignored.
     */
    void HandleNativeBindingError(asIScriptContext* ctx, const char* msg);

    /** @brief Owns the latest stop's inspection cache, which is replaced when the debugger stops again. */
    std::unique_ptr<asIDBCache> cache;

    /** @brief Supplies increasing IDs for cached DAP stack frames. */
    std::atomic_int64_t frame_offset = 0;

    /**
     * @brief Creates a debugger bound to its source and object inspection providers.
     * @param[in] workspace Borrowed workspace for source lookup and engine tracking, or null if unused.
     * @param[in] adapter Borrowed adapter for host-registered values.
     */
    asIDBDebugger(asIDBWorkspace* workspace, const asIDBHostAdapter& adapter)
        : workspace(workspace), hostAdapter(adapter)
    {
    }

    /**
     * @brief Destroys the debugger and its current inspection cache.
     * @warning Clear callbacks on attached contexts before destruction.
     */
    virtual ~asIDBDebugger()
    {
    }

    /** @brief Tracks borrowed context addresses recorded by HookContextOnce before registration is attempted. */
    std::unordered_set<asIScriptContext*> hooked_contexts;
    /**
     * @brief Attempts to register line and exception callbacks once per recorded context address.
     * @param[in,out] ctx Context to register. Null and exception-state contexts are ignored.
     * @note The address is recorded before calling either setter. Setter results are ignored, so a failure
     *     suppresses retries for that address until the bookkeeping is cleared.
     * @warning Keep the debugger alive while the context uses its callbacks.
     */
    void HookContextOnce(asIScriptContext* ctx);
    /**
     * @brief Clears the registration bookkeeping used by HookContextOnce.
     * @warning Contexts retain any installed callbacks until the host clears them.
     */
    void ClearHookedContexts();

    /**
     * @brief Offers log and logpoint text to the debugger's output sink.
     * @param[in] msg Text generated by debugger operations.
     * @note The base implementation discards the text.
     */
    virtual void SendLogOutput(const std::string& msg)
    {
    }

    /**
     * @brief Installs a context's exception callback and optionally its line callback.
     * @param[in,out] ctx Non-null context whose callbacks will be set.
     * @param[in] has_work Whether to install the line callback as well.
     * @return True if all requested registrations succeed, or false for a failure or exception-state context.
     * @warning Serialize this call with other workspace access. It can insert the context engine without locking.
     * @warning A failed registration can leave a callback installed. Clear callbacks before destroying the debugger.
     */
    bool HookContext(asIScriptContext* ctx, bool has_work);

    /**
     * @brief Records a stop, replaces the inspection cache, and delegates suspension to the derived debugger.
     * @param[in,out] ctx Non-null context to inspect and suspend.
     * @warning Call on the execution thread without holding mutex. An outer lock held across suspension
     *     can block the Continue request from acquiring mutex and resuming execution.
     * @pre Serialize workspace access as for HookContext.
     */
    void DebugBreak(asIScriptContext* ctx);

    /**
     * @brief Checks for a pending action or any configured source or function breakpoints.
     * @return True if an action or breakpoint is present.
     * @note The result describes pending debug work. Callback registration is tracked separately.
     */
    virtual bool HasWork();

    /** @brief Publishes whether there is a pending action or configured breakpoint. */
    std::atomic<bool> has_work_atomic{false};
    /** @brief Rebuilds breakpoint lookup caches under mutex and publishes the current work flag. */
    void UpdateHasWorkAtomic();

    /**
     * @brief Updates the pending step or continue state and then resumes execution.
     * @param[in] new_action Requested operation. None has no effect.
     */
    virtual void SetAction(asIDBAction new_action);

    /**
     * @brief Adds a line breakpoint or removes the matching existing breakpoint.
     * @param[in] section Section key whose backing text must remain alive while registered.
     * @param[in] line Source line to toggle.
     * @return True if the breakpoint was added, or false if it was removed.
     */
    bool ToggleBreakpoint(std::string_view section, int line);

    /**
     * @brief Retrieves source text for an engine section through the derived debugger.
     * @param[in] section NUL-terminated name of the source section to look up.
     * @return Source text. An empty string can represent unavailable or empty source.
     * @todo Consider moving source lookup to the cache.
     */
    virtual std::string FetchSource(const char* section) = 0;

  protected:
    virtual void OnDebugBreak([[maybe_unused]] asIScriptContext* ctx)
    {
    }

    // called when the debugger is being asked to pause.
    // don't call directly, use DebugBreak.
    virtual void Suspend() = 0;

    // called when the debugger is being asked to resume.
    // don't call directly, use Continue.
    virtual void Resume() = 0;

    // create a cache for the given context.
    virtual std::unique_ptr<asIDBCache> CreateCache(asIScriptContext* ctx) = 0;

    static void LineCallback(asIScriptContext* ctx, asIDBDebugger* debugger);
    static void ExceptionCallback(asIScriptContext* ctx, asIDBDebugger* debugger);
};

template <typename T>
/*virtual*/ void asIDBPrimitiveTypeEvaluator<T>::Evaluate(asIDBVariable::Ptr var) const /*override*/
{
    var->value = fmt::format("{}", *var->address.ResolveAs<const T>());
}

END_AS_NAMESPACE
