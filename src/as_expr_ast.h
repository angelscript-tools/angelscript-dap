// SPDX-License-Identifier: MIT
#pragma once

#include "as_debugger_host.h"
#include "as_helpers.h"
#include "as_safe_memory.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

BEGIN_AS_NAMESPACE

namespace as_expr
{

/** @brief Selects the active representation of a debugger expression result. */
enum class ValueKind
{
    /** @brief Represents a null expression result, including many failed lookups. */
    Null,
    Bool,
    Int,
    UInt,
    Float,
    String,
    /** @brief Represents an address in the inspected script or host state. */
    Address
};

/**
 * @brief Represents an expression result as a scalar, a string, or a typed address.
 * @note The scalar and string factories initialize the selected payload. Other payloads keep their default values.
 * @warning Address values borrow the script storage, engine, and adapter. Use them only while those remain valid.
 */
struct Value
{
    /** @brief Selects which payload corresponds to the result. */
    ValueKind kind = ValueKind::Null;
    /** @brief Stores the Boolean result when the kind is Bool. */
    bool bVal = false;
    /** @brief Stores the signed integer result when the kind is Int. */
    int64_t iVal = 0;
    /** @brief Stores the unsigned integer result when the kind is UInt. */
    uint64_t uVal = 0;
    /** @brief Stores the floating-point result when the kind is Float. */
    double fVal = 0.0;
    /** @brief Owns the string bytes when the kind is String. */
    std::string sVal;

    /** @brief Points to the value or handle slot when the kind is Address. */
    void* addr = nullptr;
    /** @brief Carries the AngelScript type ID for an address and can also record a cast's target type. */
    int typeId = 0;
    /** @brief Requests slot dereferencing even when the type ID has no handle flags. */
    bool isHandle = false;
    /** @brief Supplies borrowed engine metadata for an address. */
    asIScriptEngine* engine = nullptr;
    /** @brief Supplies borrowed host inspection operations for an address. */
    const asIDBHostAdapter* adapter = nullptr;

    /**
     * @brief Creates the sentinel value used for null literals and failed lookups.
     * @return A result with kind Null.
     */
    static Value MakeNull()
    {
        Value v;
        v.kind = ValueKind::Null;
        return v;
    }

    /**
     * @brief Stores the truth value in bVal for logical tests and Boolean equality.
     * @param[in] b Value returned by IsTruthy().
     */
    static Value MakeBool(bool b)
    {
        Value v;
        v.kind = ValueKind::Bool;
        v.bVal = b;
        return v;
    }

    /**
     * @brief Stores the operand in iVal for signed arithmetic and bitwise operations.
     * @param[in] i Value to store. Zero is false in truth tests.
     */
    static Value MakeInt(int64_t i)
    {
        Value v;
        v.kind = ValueKind::Int;
        v.iVal = i;
        return v;
    }

    /**
     * @brief Stores the operand in uVal, which relational comparisons convert to double.
     * @param[in] u Value to store. ToString() renders it as unsigned decimal text.
     */
    static Value MakeUInt(uint64_t u)
    {
        Value v;
        v.kind = ValueKind::UInt;
        v.uVal = u;
        return v;
    }

    /**
     * @brief Stores the operand in fVal for floating-point arithmetic and comparisons.
     * @param[in] f Value to store. Zero and NaN are false in truth tests.
     */
    static Value MakeFloat(double f)
    {
        Value v;
        v.kind = ValueKind::Float;
        v.fVal = f;
        return v;
    }

    /**
     * @brief Moves the text into sVal, which owns the bytes used for comparison and concatenation.
     * @param[in] s Text that ToString() returns verbatim.
     */
    static Value MakeString(std::string s)
    {
        Value v;
        v.kind = ValueKind::String;
        v.sVal = std::move(s);
        return v;
    }

    /**
     * @brief Creates a result that refers to existing AngelScript storage.
     * @param[in] ptr Address of the value or handle slot, which may be null.
     * @param[in] typeId AngelScript type ID of the inspected value.
     * @param[in] isHandle Whether ptr refers to a handle slot.
     * @param[in] engine Engine used for type and property lookup.
     * @param[in] adapter Host inspection implementation used for registered types.
     * @return An Address result borrowing the supplied dependencies.
     */
    static Value MakeAddress(void* ptr, int typeId, bool isHandle, asIScriptEngine* engine,
                             const asIDBHostAdapter& adapter)
    {
        Value v;
        v.kind = ValueKind::Address;
        v.addr = ptr;
        v.typeId = typeId;
        v.isHandle = isHandle;
        v.engine = engine;
        v.adapter = &adapter;
        return v;
    }

    /**
     * @brief Resolves the address of a value, loading the target from a handle slot when needed.
     * @return The borrowed value address, or null for a null result, missing address, or unresolved handle.
     */
    void* ResolvePointer() const
    {
        if (kind == ValueKind::Null || !addr)
            return nullptr;
        if (isHandle || (typeId & (asTYPEID_HANDLETOCONST | asTYPEID_OBJHANDLE)))
        {
            return SafeReadPointer(addr);
        }
        return addr;
    }

    /**
     * @brief Applies the debugger's truth rules to the current representation.
     * @return True for a true Boolean, nonzero number other than NaN, string other than empty, "false", or "0",
     *     or an address that resolves to a non-null pointer.
     */
    bool IsTruthy() const
    {
        switch (kind)
        {
        case ValueKind::Null:
            return false;
        case ValueKind::Bool:
            return bVal;
        case ValueKind::Int:
            return iVal != 0;
        case ValueKind::UInt:
            return uVal != 0;
        case ValueKind::Float:
            return fVal != 0.0 && !std::isnan(fVal);
        case ValueKind::String:
            return !sVal.empty() && sVal != "false" && sVal != "0";
        case ValueKind::Address:
            return ResolvePointer() != nullptr;
        }
        return false;
    }

    bool ToBool() const
    {
        return IsTruthy();
    }

    /**
     * @brief Formats the type label used to display the expression result.
     * @return A built-in kind label, a registered type name, or "object" for an address without type metadata.
     */
    std::string GetTypeName() const
    {
        switch (kind)
        {
        case ValueKind::Null:
            return "null";
        case ValueKind::Bool:
            return "bool";
        case ValueKind::Int:
            return "int64";
        case ValueKind::UInt:
            return "uint64";
        case ValueKind::Float:
            return "double";
        case ValueKind::String:
            return "string";
        case ValueKind::Address:
            if (engine && typeId != 0)
            {
                if (auto ti = engine->GetTypeInfoById(typeId))
                    return ti->GetName();
            }
            return "object";
        }
        return "unknown";
    }

    /**
     * @brief Looks up the registered AngelScript metadata associated with the type ID.
     * @return Borrowed type information, or null if the engine, type ID, or registered type is absent.
     */
    asITypeInfo* GetTypeInfo() const
    {
        return engine && typeId ? engine->GetTypeInfoById(typeId) : nullptr;
    }

    /**
     * @brief Checks whether the host adapter recognizes the stored type as a string.
     * @return True if an adapter is present and recognizes the type.
     */
    bool IsScriptString() const
    {
        return adapter && adapter->IsStringType(GetTypeInfo());
    }

    /**
     * @brief Asks the adapter to inspect a string for expression evaluation.
     * @param[in] object Address of the host string object.
     * @param[out] buffer Destination for bytes and a NUL terminator, or null for a length-only query.
     * @param[in] capacity Destination size in bytes. Zero queries only the length.
     * @param[out] length Full byte length reported by the adapter on success.
     * @return True if an adapter is present and the read succeeds.
     */
    bool ReadString(const void* object, char* buffer, size_t capacity, size_t& length) const
    {
        return adapter &&
               adapter->ReadString(GetTypeInfo(), object, buffer, capacity, length, asIDBInspection::Expression);
    }

    /**
     * @brief Formats the value as text for logging and expression comparisons.
     * @return Scalar text, string bytes (possibly truncated for host strings), "null", or a hexadecimal object address.
     *     An empty string can represent a string with no bytes.
     */
    std::string ToString() const
    {
        switch (kind)
        {
        case ValueKind::Null:
            return "null";
        case ValueKind::Bool:
            return bVal ? "true" : "false";
        case ValueKind::Int:
            return std::to_string(iVal);
        case ValueKind::UInt:
            return std::to_string(uVal);
        case ValueKind::Float:
        {
            std::ostringstream ss;
            ss << fVal;
            return ss.str();
        }
        case ValueKind::String:
            return sVal;
        case ValueKind::Address:
        {
            void* p = ResolvePointer();
            if (!p)
                return "null";

            if (IsScriptString())
            {
                char buf[512];
                size_t len = 0;
                if (ReadString(p, buf, sizeof(buf), len))
                    return std::string(buf, std::min(len, sizeof(buf) - 1));
            }

            std::ostringstream ss;
            ss << "0x" << std::hex << reinterpret_cast<uintptr_t>(p);
            return ss.str();
        }
        }
        return "null";
    }

    /**
     * @brief Materializes supported primitives, enums, and host strings from an address.
     * @return A copied value when supported, null when a present address fails to resolve, or the original value
     *     otherwise.
     */
    Value DereferenceIfAddress() const
    {
        if (kind != ValueKind::Address || !addr)
            return *this;

        void* p = ResolvePointer();
        if (!p)
            return MakeNull();

        // If it's a primitive type, read value directly:
        switch (typeId & asTYPEID_MASK_SEQNBR)
        {
        case asTYPEID_BOOL:
            return MakeBool(*reinterpret_cast<const bool*>(p));
        case asTYPEID_INT8:
            return MakeInt(*reinterpret_cast<const int8_t*>(p));
        case asTYPEID_INT16:
            return MakeInt(*reinterpret_cast<const int16_t*>(p));
        case asTYPEID_INT32:
            return MakeInt(*reinterpret_cast<const int32_t*>(p));
        case asTYPEID_INT64:
            return MakeInt(*reinterpret_cast<const int64_t*>(p));
        case asTYPEID_UINT8:
            return MakeUInt(*reinterpret_cast<const uint8_t*>(p));
        case asTYPEID_UINT16:
            return MakeUInt(*reinterpret_cast<const uint16_t*>(p));
        case asTYPEID_UINT32:
            return MakeUInt(*reinterpret_cast<const uint32_t*>(p));
        case asTYPEID_UINT64:
            return MakeUInt(*reinterpret_cast<const uint64_t*>(p));
        case asTYPEID_FLOAT:
            return MakeFloat(*reinterpret_cast<const float*>(p));
        case asTYPEID_DOUBLE:
            return MakeFloat(*reinterpret_cast<const double*>(p));
        }

        // Check if string type
        if (engine)
        {
            asITypeInfo* ti = engine->GetTypeInfoById(typeId);
            if (ti)
            {
                if (ti->GetFlags() & asOBJ_ENUM)
                {
                    return MakeInt(*reinterpret_cast<const int*>(p));
                }
                if (IsScriptString())
                {
                    char buf[512];
                    size_t len = 0;
                    if (ReadString(p, buf, sizeof(buf), len))
                        return MakeString(std::string(buf, std::min(len, sizeof(buf) - 1)));
                }
            }
        }

        return *this;
    }
};

/**
 * @brief Defines the evaluation interface for debugger expressions.
 * @warning Evaluate against stable script state. Results can borrow memory from the inspected context.
 */
class Node
{
  public:
    /** @brief Allows expression trees to release derived nodes through the base type. */
    virtual ~Node() = default;
    /**
     * @brief Evaluates the expression against a script frame.
     * @param[in] ctx Context whose variables may be inspected.
     * @param[in] stackLevel Zero-based AngelScript call stack level for lookups.
     * @param[in] adapter Host inspection implementation for registered types.
     * @return The expression result. A Null value may represent a null literal or an unresolved operation.
     */
    virtual Value Evaluate(asIScriptContext* ctx, asUINT stackLevel, const asIDBHostAdapter& adapter) const = 0;
};

/** @brief Shares ownership of an expression node between a parser result and its consumers. */
using NodePtr = std::shared_ptr<Node>;

/** @brief Stores a value to return independently of the inspected frame. */
class LiteralNode : public Node
{
    Value m_val;

  public:
    /**
     * @brief Stores the payload for a literal expression.
     * @param[in] v Value to move into the node.
     */
    explicit LiteralNode(Value v) : m_val(std::move(v))
    {
    }
    /**
     * @brief Returns the stored literal without consulting the script frame.
     * @param[in] ctx Context supplied by the caller and unused for a literal.
     * @param[in] stackLevel Frame supplied by the caller and unused for a literal.
     * @param[in] adapter Host inspection implementation supplied by the caller and unused for a literal.
     * @return A copy of the stored value, which can represent a null literal.
     */
    Value Evaluate([[maybe_unused]] asIScriptContext* ctx, [[maybe_unused]] asUINT stackLevel,
                   [[maybe_unused]] const asIDBHostAdapter& adapter) const override
    {
        return m_val;
    }
};

/** @brief Resolves a name from the script frame, module, or engine. */
class IdentifierNode : public Node
{
    std::string m_name;
    std::string m_ns;

  public:
    /**
     * @brief Records the identifier and its optional qualifier for later lookup.
     * @param[in] name Unqualified identifier to resolve.
     * @param[in] ns Namespace qualifier, or enum type qualifier when looking up an enum entry.
     */
    IdentifierNode(std::string name, std::string ns = "") : m_name(std::move(name)), m_ns(std::move(ns))
    {
    }

    /**
     * @brief Looks up an identifier, starting with locals and members for an unqualified name.
     * @param[in] ctx Context used for frame and engine lookups.
     * @param[in] stackLevel Zero-based AngelScript call stack level for lookups.
     * @param[in] adapter Host inspection implementation for registered types.
     * @return The resolved value or address, or Null for an invalid frame or no matching identifier.
     */
    Value Evaluate(asIScriptContext* ctx, asUINT stackLevel, const asIDBHostAdapter& adapter) const override
    {
        if (!ctx || stackLevel >= ctx->GetCallstackSize())
            return Value::MakeNull();

        asIScriptEngine* engine = ctx->GetEngine();

        // Step A: Local variables and parameters (in reverse order for scoping)
        if (m_ns.empty())
        {
            if (m_name == "this")
            {
                void* thisPtr = ctx->GetThisPointer(stackLevel);
                int thisId = ctx->GetThisTypeId(stackLevel);
                if (thisPtr && thisId)
                    return Value::MakeAddress(thisPtr, thisId, false, engine, adapter);
                return Value::MakeNull();
            }

            for (int i = ctx->GetVarCount(stackLevel) - 1; i >= 0; --i)
            {
                if (!ctx->IsVarInScope(i, stackLevel))
                    continue;
                const char* vName = nullptr;
                int typeId = 0;
                ctx->GetVar(i, stackLevel, &vName, &typeId);
                if (vName && m_name == vName)
                {
                    void* addr = ctx->GetAddressOfVar(i, stackLevel);
                    bool isH = (typeId & (asTYPEID_HANDLETOCONST | asTYPEID_OBJHANDLE)) != 0;
                    return Value::MakeAddress(addr, typeId, isH, engine, adapter).DereferenceIfAddress();
                }
            }

            // Step B: this properties fallback
            void* thisPtr = ctx->GetThisPointer(stackLevel);
            int thisId = ctx->GetThisTypeId(stackLevel);
            if (thisPtr && thisId && engine)
            {
                Value thisVal = Value::MakeAddress(thisPtr, thisId, false, engine, adapter);
                Value memberVal = ResolveMember(thisVal, m_name, engine, adapter);
                if (memberVal.kind != ValueKind::Null || memberVal.addr != nullptr)
                    return memberVal.DereferenceIfAddress();
            }
        }

        // Step C: Module Globals
        asIScriptFunction* func = ctx->GetFunction(stackLevel);
        asIScriptModule* mod = func ? func->GetModule() : nullptr;
        if (mod)
        {
            const asUINT gCount = mod->GetGlobalVarCount();
            for (asUINT i = 0; i < gCount; ++i)
            {
                const char* gName = nullptr;
                const char* gNs = nullptr;
                int gTypeId = 0;
                mod->GetGlobalVar(i, &gName, &gNs, &gTypeId);
                if (gName && m_name == gName)
                {
                    if (m_ns.empty() || (gNs && m_ns == gNs))
                    {
                        void* addr = mod->GetAddressOfGlobalVar(i);
                        bool isH = (gTypeId & (asTYPEID_HANDLETOCONST | asTYPEID_OBJHANDLE)) != 0;
                        return Value::MakeAddress(addr, gTypeId, isH, engine, adapter).DereferenceIfAddress();
                    }
                }
            }

            // Search Module Enums
            for (asUINT e = 0; e < mod->GetEnumCount(); ++e)
            {
                asITypeInfo* enumType = mod->GetEnumByIndex(e);
                if (!enumType)
                    continue;
                if (!m_ns.empty() && m_ns != enumType->GetName())
                    continue;
                for (asUINT v = 0; v < enumType->GetEnumValueCount(); ++v)
                {
                    asIDBEnumValue val = 0;
                    const char* vName = enumType->GetEnumValueByIndex(v, &val);
                    if (vName && m_name == vName)
                        return Value::MakeInt(val);
                }
            }
        }

        // Step D: Engine Globals & Enums
        if (engine)
        {
            for (asUINT g = 0; g < engine->GetGlobalPropertyCount(); ++g)
            {
                const char* propName = nullptr;
                const char* propNs = nullptr;
                int propType = 0;
                void* propAddr = nullptr;
                engine->GetGlobalPropertyByIndex(g, &propName, &propNs, &propType, nullptr, nullptr, &propAddr);
                if (propName && m_name == propName)
                {
                    if (m_ns.empty() || (propNs && m_ns == propNs))
                    {
                        bool isH = (propType & (asTYPEID_HANDLETOCONST | asTYPEID_OBJHANDLE)) != 0;
                        return Value::MakeAddress(propAddr, propType, isH, engine, adapter).DereferenceIfAddress();
                    }
                }
            }

            for (asUINT e = 0; e < engine->GetEnumCount(); ++e)
            {
                asITypeInfo* enumType = engine->GetEnumByIndex(e);
                if (!enumType)
                    continue;
                if (!m_ns.empty() && m_ns != enumType->GetName())
                    continue;
                for (asUINT v = 0; v < enumType->GetEnumValueCount(); ++v)
                {
                    asIDBEnumValue val = 0;
                    const char* vName = enumType->GetEnumValueByIndex(v, &val);
                    if (vName && m_name == vName)
                        return Value::MakeInt(val);
                }
            }
        }

        return Value::MakeNull();
    }

    /**
     * @brief Looks up an object property or a supported container inspection member.
     * @param[in] objVal Typed object address whose members are inspected.
     * @param[in] memberName Property name or supported container inspection name.
     * @param[in] engine Engine that supplies the object's registered type information.
     * @param[in] adapter Host inspection implementation used during lookup.
     * @return A property address or computed value, or Null if the object or member cannot be resolved.
     */
    static Value ResolveMember(const Value& objVal, const std::string& memberName, asIScriptEngine* engine,
                               const asIDBHostAdapter& adapter);
};

/** @brief Lists the prefix operations recognized by the expression parser. */
enum class UnaryOp
{
    /** @brief Negates the operand's truth value. */
    Not,
    /** @brief Negates the floating-point or signed integer payload, casting an unsigned operand to int64_t first. */
    Neg,
    /** @brief Passes through the dereferenced operand. */
    Pos,
    /** @brief Complements every bit in the signed integer payload. */
    BitNot,
    /** @brief Represents the handle-of token, which passes through the dereferenced operand. */
    HandleOf
};

/** @brief Applies a prefix operator to a single expression. */
class UnaryOpNode : public Node
{
    UnaryOp m_op;
    NodePtr m_child;

  public:
    /**
     * @brief Pairs a prefix operator with its operand.
     * @param[in] op Operation to apply to the operand.
     * @param[in] child Operand node to retain and evaluate.
     */
    UnaryOpNode(UnaryOp op, NodePtr child) : m_op(op), m_child(std::move(child))
    {
    }

    /**
     * @brief Evaluates the operand and applies the configured unary operation.
     * @param[in] ctx Context used for frame and engine lookups.
     * @param[in] stackLevel Zero-based AngelScript call stack level for lookups.
     * @param[in] adapter Host inspection implementation for registered types.
     * @return The computed value or passed-through operand, or Null for an unrecognized operation.
     */
    Value Evaluate(asIScriptContext* ctx, asUINT stackLevel, const asIDBHostAdapter& adapter) const override
    {
        Value v = m_child->Evaluate(ctx, stackLevel, adapter).DereferenceIfAddress();
        switch (m_op)
        {
        case UnaryOp::Not:
            return Value::MakeBool(!v.IsTruthy());
        case UnaryOp::Neg:
            if (v.kind == ValueKind::Float)
                return Value::MakeFloat(-v.fVal);
            if (v.kind == ValueKind::UInt)
                return Value::MakeInt(-static_cast<int64_t>(v.uVal));
            return Value::MakeInt(-v.iVal);
        case UnaryOp::Pos:
            return v;
        case UnaryOp::BitNot:
            return Value::MakeInt(~v.iVal);
        case UnaryOp::HandleOf:
            return v;
        }
        return Value::MakeNull();
    }
};

/** @brief Lists the infix operations recognized by the expression parser. */
enum class BinaryOp
{
    /** @brief Tests whether either operand is truthy. A truthy left operand skips the right. */
    Or,
    /** @brief Tests whether both operands are truthy. A falsy left operand skips the right. */
    And,
    /** @brief Sets each result bit that is set in either signed integer payload. */
    BitOr,
    /** @brief Sets each result bit that is set in exactly one signed integer payload. */
    BitXor,
    /** @brief Sets each result bit that is set in both signed integer payloads. */
    BitAnd,
    /** @brief Tests whether the values compare equal after dereferencing. */
    Equal,
    /** @brief Inverts the value equality test. */
    NotEqual,
    /** @brief Tests whether resolved addresses match, treating non-Address operands as null pointers. */
    Is,
    /** @brief Inverts the address identity test. */
    NotIs,
    /** @brief Tests whether the left value is below the right, using lexicographic order for two strings. */
    Less,
    /** @brief Tests whether the left value is at most the right, using lexicographic order for two strings. */
    LessEqual,
    /** @brief Tests whether the left value is above the right, using lexicographic order for two strings. */
    Greater,
    /** @brief Tests whether the left value is at least the right, using lexicographic order for two strings. */
    GreaterEqual,
    /** @brief Shifts the signed integer payload left by the low six bits of the right payload. */
    Shl,
    /** @brief Shifts the signed integer payload right by the low six bits of the right payload. */
    Shr,
    /**
     * @brief Adds fVal for Float operands and iVal for other operands.
     * @note If either operand is a string, concatenates the rendered operands.
     */
    Add,
    /** @brief Subtracts the right operand from the left, using fVal for Float operands and iVal otherwise. */
    Sub,
    /** @brief Multiplies the operands, using fVal for Float operands and iVal otherwise. */
    Mul,
    /**
     * @brief Divides the left operand by the right, returning zero for a zero divisor.
     * @note Reads fVal for Float operands and iVal for other operands.
     */
    Div,
    /** @brief Computes the signed integer remainder, with zero as the fallback for a zero divisor. */
    Mod
};

/** @brief Combines two expressions with a binary operator. */
class BinaryOpNode : public Node
{
    BinaryOp m_op;
    NodePtr m_left;
    NodePtr m_right;

  public:
    /**
     * @brief Pairs an infix operator with its left and right operands.
     * @param[in] op Operation to apply to the operands.
     * @param[in] left First operand, which can determine a logical result on its own.
     * @param[in] right Second operand, evaluated when required by the operation.
     */
    BinaryOpNode(BinaryOp op, NodePtr left, NodePtr right)
        : m_op(op), m_left(std::move(left)), m_right(std::move(right))
    {
    }

    /**
     * @brief Evaluates the binary operation, short-circuiting logical AND and OR.
     * @param[in] ctx Context used for frame and engine lookups.
     * @param[in] stackLevel Zero-based AngelScript call stack level for lookups.
     * @param[in] adapter Host inspection implementation for registered types.
     * @return The computed result, or Null for an unrecognized operation. A zero divisor produces numeric zero.
     */
    Value Evaluate(asIScriptContext* ctx, asUINT stackLevel, const asIDBHostAdapter& adapter) const override
    {
        // Short-circuiting logical operators:
        if (m_op == BinaryOp::Or)
        {
            Value l = m_left->Evaluate(ctx, stackLevel, adapter).DereferenceIfAddress();
            if (l.IsTruthy())
                return Value::MakeBool(true);
            Value r = m_right->Evaluate(ctx, stackLevel, adapter).DereferenceIfAddress();
            return Value::MakeBool(r.IsTruthy());
        }
        if (m_op == BinaryOp::And)
        {
            Value l = m_left->Evaluate(ctx, stackLevel, adapter).DereferenceIfAddress();
            if (!l.IsTruthy())
                return Value::MakeBool(false);
            Value r = m_right->Evaluate(ctx, stackLevel, adapter).DereferenceIfAddress();
            return Value::MakeBool(r.IsTruthy());
        }

        Value l = m_left->Evaluate(ctx, stackLevel, adapter);
        Value r = m_right->Evaluate(ctx, stackLevel, adapter);

        // Handle identity: 'is' and '!is'
        if (m_op == BinaryOp::Is || m_op == BinaryOp::NotIs)
        {
            void* pL = (l.kind == ValueKind::Address) ? l.ResolvePointer() : nullptr;
            void* pR = (r.kind == ValueKind::Address) ? r.ResolvePointer() : nullptr;
            bool same = (pL == pR);
            return Value::MakeBool(m_op == BinaryOp::Is ? same : !same);
        }

        l = l.DereferenceIfAddress();
        r = r.DereferenceIfAddress();

        // Equality '==' and '!='
        if (m_op == BinaryOp::Equal || m_op == BinaryOp::NotEqual)
        {
            bool eq = false;
            if (l.kind == ValueKind::Null || r.kind == ValueKind::Null)
            {
                eq = (l.kind == ValueKind::Null && r.kind == ValueKind::Null);
            }
            else if (l.kind == ValueKind::String || r.kind == ValueKind::String)
            {
                eq = (l.ToString() == r.ToString());
            }
            else if (l.kind == ValueKind::Float || r.kind == ValueKind::Float)
            {
                double dL = (l.kind == ValueKind::Float) ? l.fVal
                                                         : (l.kind == ValueKind::UInt ? static_cast<double>(l.uVal)
                                                                                      : static_cast<double>(l.iVal));
                double dR = (r.kind == ValueKind::Float) ? r.fVal
                                                         : (r.kind == ValueKind::UInt ? static_cast<double>(r.uVal)
                                                                                      : static_cast<double>(r.iVal));
                eq = (dL == dR);
            }
            else if (l.kind == ValueKind::Bool && r.kind == ValueKind::Bool)
            {
                eq = (l.bVal == r.bVal);
            }
            else
            {
                eq = (l.iVal == r.iVal);
            }
            return Value::MakeBool(m_op == BinaryOp::Equal ? eq : !eq);
        }

        // Relational '<', '<=', '>', '>='
        if (m_op == BinaryOp::Less || m_op == BinaryOp::LessEqual || m_op == BinaryOp::Greater ||
            m_op == BinaryOp::GreaterEqual)
        {
            if (l.kind == ValueKind::String && r.kind == ValueKind::String)
            {
                if (m_op == BinaryOp::Less)
                    return Value::MakeBool(l.sVal < r.sVal);
                if (m_op == BinaryOp::LessEqual)
                    return Value::MakeBool(l.sVal <= r.sVal);
                if (m_op == BinaryOp::Greater)
                    return Value::MakeBool(l.sVal > r.sVal);
                if (m_op == BinaryOp::GreaterEqual)
                    return Value::MakeBool(l.sVal >= r.sVal);
            }
            double dL = (l.kind == ValueKind::Float)
                            ? l.fVal
                            : (l.kind == ValueKind::UInt ? static_cast<double>(l.uVal) : static_cast<double>(l.iVal));
            double dR = (r.kind == ValueKind::Float)
                            ? r.fVal
                            : (r.kind == ValueKind::UInt ? static_cast<double>(r.uVal) : static_cast<double>(r.iVal));
            if (m_op == BinaryOp::Less)
                return Value::MakeBool(dL < dR);
            if (m_op == BinaryOp::LessEqual)
                return Value::MakeBool(dL <= dR);
            if (m_op == BinaryOp::Greater)
                return Value::MakeBool(dL > dR);
            if (m_op == BinaryOp::GreaterEqual)
                return Value::MakeBool(dL >= dR);
        }

        // Add '+' (supports string concatenation and numbers)
        if (m_op == BinaryOp::Add)
        {
            if (l.kind == ValueKind::String || r.kind == ValueKind::String)
            {
                return Value::MakeString(l.ToString() + r.ToString());
            }
            if (l.kind == ValueKind::Float || r.kind == ValueKind::Float)
            {
                double dL = (l.kind == ValueKind::Float) ? l.fVal : static_cast<double>(l.iVal);
                double dR = (r.kind == ValueKind::Float) ? r.fVal : static_cast<double>(r.iVal);
                return Value::MakeFloat(dL + dR);
            }
            return Value::MakeInt(l.iVal + r.iVal);
        }

        // Arithmetic '-', '*', '/', '%'
        if (m_op == BinaryOp::Sub)
        {
            if (l.kind == ValueKind::Float || r.kind == ValueKind::Float)
                return Value::MakeFloat((l.kind == ValueKind::Float ? l.fVal : l.iVal) -
                                        (r.kind == ValueKind::Float ? r.fVal : r.iVal));
            return Value::MakeInt(l.iVal - r.iVal);
        }
        if (m_op == BinaryOp::Mul)
        {
            if (l.kind == ValueKind::Float || r.kind == ValueKind::Float)
                return Value::MakeFloat((l.kind == ValueKind::Float ? l.fVal : l.iVal) *
                                        (r.kind == ValueKind::Float ? r.fVal : r.iVal));
            return Value::MakeInt(l.iVal * r.iVal);
        }
        if (m_op == BinaryOp::Div)
        {
            if (l.kind == ValueKind::Float || r.kind == ValueKind::Float)
            {
                double divisor = (r.kind == ValueKind::Float ? r.fVal : r.iVal);
                return Value::MakeFloat(divisor != 0.0 ? ((l.kind == ValueKind::Float ? l.fVal : l.iVal) / divisor)
                                                       : 0.0);
            }
            return Value::MakeInt(r.iVal != 0 ? (l.iVal / r.iVal) : 0);
        }
        if (m_op == BinaryOp::Mod)
        {
            return Value::MakeInt(r.iVal != 0 ? (l.iVal % r.iVal) : 0);
        }

        // Bitwise ops
        if (m_op == BinaryOp::BitAnd)
            return Value::MakeInt(l.iVal & r.iVal);
        if (m_op == BinaryOp::BitOr)
            return Value::MakeInt(l.iVal | r.iVal);
        if (m_op == BinaryOp::BitXor)
            return Value::MakeInt(l.iVal ^ r.iVal);
        if (m_op == BinaryOp::Shl)
            return Value::MakeInt(l.iVal << (r.iVal & 63));
        if (m_op == BinaryOp::Shr)
            return Value::MakeInt(l.iVal >> (r.iVal & 63));

        return Value::MakeNull();
    }
};

/** @brief Resolves a named member on the object produced by a subexpression. */
class MemberAccessNode : public Node
{
    NodePtr m_target;
    std::string m_member;

  public:
    /**
     * @brief Records a target expression and member lookup name.
     * @param[in] target Expression that supplies the object to inspect.
     * @param[in] member Property name or supported container inspection name.
     */
    MemberAccessNode(NodePtr target, std::string member) : m_target(std::move(target)), m_member(std::move(member))
    {
    }

    /**
     * @brief Evaluates the target, resolves the member, and materializes supported member values.
     * @param[in] ctx Context used for frame and engine lookups.
     * @param[in] stackLevel Zero-based AngelScript call stack level for lookups.
     * @param[in] adapter Host inspection implementation for registered types.
     * @return The member value or address, or Null if lookup fails or a non-null handle slot resolves to null.
     * @note A property lookup that succeeds with a null storage pointer returns an Address with that pointer.
     */
    Value Evaluate(asIScriptContext* ctx, asUINT stackLevel, const asIDBHostAdapter& adapter) const override
    {
        Value obj = m_target->Evaluate(ctx, stackLevel, adapter);
        return IdentifierNode::ResolveMember(obj, m_member, ctx ? ctx->GetEngine() : nullptr, adapter)
            .DereferenceIfAddress();
    }
};

/** @brief Resolves indexed values through host string, array, and numeric inspection. */
class IndexAccessNode : public Node
{
    NodePtr m_target;
    NodePtr m_index;

  public:
    /**
     * @brief Records the target expression and its index expression.
     * @param[in] target Expression that supplies the object to index.
     * @param[in] index Expression that supplies the requested position.
     */
    IndexAccessNode(NodePtr target, NodePtr index) : m_target(std::move(target)), m_index(std::move(index))
    {
    }

    /**
     * @brief Evaluates the target and index and attempts to read the indexed entry.
     * @param[in] ctx Context used for frame and engine lookups.
     * @param[in] stackLevel Zero-based AngelScript call stack level for lookups.
     * @param[in] adapter Host inspection implementation for registered types.
     * @return A string byte as an integer, an array element or address, a numeric component, or Null if the target
     *     has no resolved pointer or no value was read. A successful array read with a null storage pointer returns
     *     an Address with that pointer.
     * @note String literals have no resolved pointer and yield Null. Address-backed string indexing uses ToString().
     *     It can truncate to 511 bytes and falls back to hexadecimal address text when the adapter cannot read it.
     * @note The index is read from iVal after dereferencing. A UInt produced by MakeUInt has iVal set to zero.
     */
    Value Evaluate(asIScriptContext* ctx, asUINT stackLevel, const asIDBHostAdapter& adapter) const override
    {
        Value obj = m_target->Evaluate(ctx, stackLevel, adapter);
        Value idx = m_index->Evaluate(ctx, stackLevel, adapter).DereferenceIfAddress();

        void* p = obj.ResolvePointer();
        if (!p)
            return Value::MakeNull();

        // 1. String indexing str[i] -> returns char code
        if (obj.kind == ValueKind::String || obj.IsScriptString())
        {
            std::string s = (obj.kind == ValueKind::String) ? obj.sVal : obj.ToString();
            int64_t i = idx.iVal;
            if (i >= 0 && static_cast<size_t>(i) < s.size())
            {
                return Value::MakeInt(static_cast<uint8_t>(s[static_cast<size_t>(i)]));
            }
            return Value::MakeNull();
        }

        asIDBArrayView array;
        if (adapter.InspectArray(obj.GetTypeInfo(), p, array, asIDBInspection::Expression))
        {
            void* element = nullptr;
            if (idx.iVal < 0 || static_cast<uint64_t>(idx.iVal) >= array.count ||
                !adapter.ReadArrayElement(array, static_cast<size_t>(idx.iVal), element))
                return Value::MakeNull();

            const bool isHandle = (array.elementTypeId & (asTYPEID_HANDLETOCONST | asTYPEID_OBJHANDLE)) != 0;
            return Value::MakeAddress(element, array.elementTypeId, isHandle, obj.engine, adapter)
                .DereferenceIfAddress();
        }

        float value = 0.0f;
        if (adapter.ReadIndexedFloat(obj.GetTypeInfo(), p, idx.iVal, value))
            return Value::MakeFloat(value);

        return Value::MakeNull();
    }
};

/** @brief Updates an expression result with a registered AngelScript type ID. */
class CastNode : public Node
{
    std::string m_typeName;
    NodePtr m_child;

  public:
    /**
     * @brief Records a cast target name and the expression it applies to.
     * @param[in] typeName Registered type name to look up in the current engine.
     * @param[in] child Expression whose resulting type ID may be changed.
     */
    CastNode(std::string typeName, NodePtr child) : m_typeName(std::move(typeName)), m_child(std::move(child))
    {
    }

    /**
     * @brief Evaluates the operand and replaces its type ID if the named type exists.
     * @param[in] ctx Context used for frame and engine lookups.
     * @param[in] stackLevel Zero-based AngelScript call stack level for lookups.
     * @param[in] adapter Host inspection implementation for registered types.
     * @return The operand result, including a Null result if the operand produced one.
     */
    Value Evaluate(asIScriptContext* ctx, asUINT stackLevel, const asIDBHostAdapter& adapter) const override
    {
        Value v = m_child->Evaluate(ctx, stackLevel, adapter);
        if (!ctx || !ctx->GetEngine())
            return v;

        asIScriptEngine* engine = ctx->GetEngine();
        asITypeInfo* targetType = engine->GetTypeInfoByName(m_typeName.c_str());
        if (targetType)
        {
            v.typeId = targetType->GetTypeId();
        }
        return v;
    }
};

inline Value IdentifierNode::ResolveMember(const Value& objVal, const std::string& memberName, asIScriptEngine* engine,
                                           const asIDBHostAdapter& adapter)
{
    void* objPtr = objVal.ResolvePointer();
    if (!objPtr || !engine || objVal.typeId == 0)
        return Value::MakeNull();

    // Zero-argument inspection whitelist on containers:
    if (memberName == "length" || memberName == "size" || memberName == "Length" || memberName == "Size" ||
        memberName == "getSize")
    {
        size_t len = 0;
        if (objVal.IsScriptString() && objVal.ReadString(objPtr, nullptr, 0, len))
            return Value::MakeInt(static_cast<int64_t>(len));

        auto type = objVal.GetTypeInfo();
        asIDBArrayView array;
        if (adapter.InspectArray(type, objPtr, array, asIDBInspection::Member))
            return Value::MakeInt(static_cast<int64_t>(array.count));
    }
    if (memberName == "isEmpty" || memberName == "IsEmpty")
    {
        size_t len = 0;
        if (objVal.IsScriptString() && objVal.ReadString(objPtr, nullptr, 0, len))
            return Value::MakeBool(len == 0);
    }

    asITypeInfo* type = engine->GetTypeInfoById(objVal.typeId);
    if (!type)
        return Value::MakeNull();

    // 1. Direct Script Object Properties
    if (objVal.typeId & asTYPEID_SCRIPTOBJECT)
    {
        asIScriptObject* sObj = reinterpret_cast<asIScriptObject*>(objPtr);
        for (asUINT p = 0; p < type->GetPropertyCount(); ++p)
        {
            const char* propName = nullptr;
            int propTypeId = 0;
            type->GetProperty(p, &propName, &propTypeId);
            if (propName && memberName == propName)
            {
                void* propAddr = sObj->GetAddressOfProperty(p);
                bool isH = (propTypeId & (asTYPEID_HANDLETOCONST | asTYPEID_OBJHANDLE)) != 0;
                return Value::MakeAddress(propAddr, propTypeId, isH, engine, adapter);
            }
        }

        // Backing field conventions: m_<name>, m_<CapitalName>, m_sz<Name>
        std::string capName = memberName;
        if (!capName.empty())
            capName[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(capName[0])));
        std::string candidate1 = "m_" + memberName;
        std::string candidate2 = "m_" + capName;
        std::string candidate3 = "m_sz" + capName;

        for (asUINT p = 0; p < type->GetPropertyCount(); ++p)
        {
            const char* propName = nullptr;
            int propTypeId = 0;
            type->GetProperty(p, &propName, &propTypeId);
            if (propName && (candidate1 == propName || candidate2 == propName || candidate3 == propName ||
                             PathEqualsCaseInsensitive(memberName, propName)))
            {
                void* propAddr = sObj->GetAddressOfProperty(p);
                bool isH = (propTypeId & (asTYPEID_HANDLETOCONST | asTYPEID_OBJHANDLE)) != 0;
                return Value::MakeAddress(propAddr, propTypeId, isH, engine, adapter);
            }
        }
    }
    else
    {
        // 2. C++ Registered native type properties
        for (asUINT p = 0; p < type->GetPropertyCount(); ++p)
        {
            const char* propName = nullptr;
            int propTypeId = 0;
            int offset = 0;
            int compositeOffset = 0;
            bool isCompositeIndirect = false;
            type->GetProperty(p, &propName, &propTypeId, nullptr, nullptr, &offset, nullptr, nullptr, &compositeOffset,
                              &isCompositeIndirect);
            if (propName && (memberName == propName || PathEqualsCaseInsensitive(memberName, propName)))
            {
                uint8_t* base = reinterpret_cast<uint8_t*>(objPtr);
                void* propAddr = nullptr;
                if (isCompositeIndirect)
                {
                    uint8_t** indPtr = reinterpret_cast<uint8_t**>(base + compositeOffset);
                    if (indPtr && *indPtr)
                        propAddr = *indPtr + offset;
                }
                else
                {
                    propAddr = base + offset + compositeOffset;
                }
                if (propAddr)
                {
                    bool isH = (propTypeId & (asTYPEID_HANDLETOCONST | asTYPEID_OBJHANDLE)) != 0;
                    return Value::MakeAddress(propAddr, propTypeId, isH, engine, adapter);
                }
            }
        }
    }

    return Value::MakeNull();
}

/**
 * @brief Builds debugger expression nodes using operator precedence.
 * @warning Keep the source bytes alive while parsing. A nonempty view must have a readable NUL immediately after
 *     its last byte because numeric conversions read from pointers into the backing buffer.
 * @note Parsing advances the mutable cursor.
 */
class Parser
{
    std::string_view m_src;
    size_t m_pos = 0;
    std::string m_error;

    char Peek() const
    {
        return m_pos < m_src.size() ? m_src[m_pos] : '\0';
    }

    char Get()
    {
        return m_pos < m_src.size() ? m_src[m_pos++] : '\0';
    }

    void SkipWhitespace()
    {
        while (m_pos < m_src.size() &&
               (m_src[m_pos] == ' ' || m_src[m_pos] == '\t' || m_src[m_pos] == '\r' || m_src[m_pos] == '\n'))
        {
            m_pos++;
        }
    }

    bool Match(std::string_view kw)
    {
        SkipWhitespace();
        if (m_src.substr(m_pos).starts_with(kw))
        {
            m_pos += kw.size();
            return true;
        }
        return false;
    }

  public:
    /**
     * @brief Initializes the parser at the beginning of an expression.
     * @param[in] src Borrowed expression text. For a nonempty view, the byte immediately after its contents is NUL.
     */
    explicit Parser(std::string_view src) : m_src(src)
    {
    }

    /**
     * @brief Exposes the parser's diagnostic storage.
     * @return A reference to the parser's diagnostic string, which the current parser leaves empty.
     * @note The string belongs to the parser.
     */
    const std::string& error() const
    {
        return m_error;
    }

    /**
     * @brief Parses an expression prefix from the current cursor. Trailing input is permitted.
     * @return The resulting node, if any. Empty and malformed prefixes can still produce a node.
     */
    NodePtr ParseExpression()
    {
        return ParseLogicalOr();
    }

    /**
     * @brief Parses an expression and checks for unconsumed input after skipping trailing whitespace.
     * @return The resulting node, or a diagnostic for a zero-length view, a missing node, or unconsumed input.
     * @note A successful result can contain an empty identifier for whitespace-only input or a node for an
     *     expression with a missing closing parenthesis, such as "(1".
     */
    asIDBExpected<NodePtr> Parse()
    {
        SkipWhitespace();
        if (m_src.empty())
        {
            return asIDBExpected<NodePtr>("Empty expression");
        }
        NodePtr node = ParseExpression();
        SkipWhitespace();
        if (!node)
        {
            return asIDBExpected<NodePtr>(!m_error.empty() ? std::string_view(m_error)
                                                           : std::string_view("Failed to parse expression"));
        }
        if (m_pos < m_src.size())
        {
            return asIDBExpected<NodePtr>("Unexpected trailing tokens in expression");
        }
        return node;
    }

  private:
    NodePtr ParseLogicalOr()
    {
        NodePtr node = ParseLogicalAnd();
        while (Match("||"))
        {
            NodePtr right = ParseLogicalAnd();
            node = std::make_shared<BinaryOpNode>(BinaryOp::Or, node, right);
        }
        return node;
    }

    NodePtr ParseLogicalAnd()
    {
        NodePtr node = ParseBitwiseOr();
        while (Match("&&"))
        {
            NodePtr right = ParseBitwiseOr();
            node = std::make_shared<BinaryOpNode>(BinaryOp::And, node, right);
        }
        return node;
    }

    NodePtr ParseBitwiseOr()
    {
        NodePtr node = ParseBitwiseXor();
        while (Peek() == '|' && m_src.substr(m_pos, 2) != "||")
        {
            Get();
            NodePtr right = ParseBitwiseXor();
            node = std::make_shared<BinaryOpNode>(BinaryOp::BitOr, node, right);
        }
        return node;
    }

    NodePtr ParseBitwiseXor()
    {
        NodePtr node = ParseBitwiseAnd();
        while (Match("^"))
        {
            NodePtr right = ParseBitwiseAnd();
            node = std::make_shared<BinaryOpNode>(BinaryOp::BitXor, node, right);
        }
        return node;
    }

    NodePtr ParseBitwiseAnd()
    {
        NodePtr node = ParseEquality();
        while (Peek() == '&' && m_src.substr(m_pos, 2) != "&&")
        {
            Get();
            NodePtr right = ParseEquality();
            node = std::make_shared<BinaryOpNode>(BinaryOp::BitAnd, node, right);
        }
        return node;
    }

    NodePtr ParseEquality()
    {
        NodePtr node = ParseRelational();
        while (true)
        {
            if (Match("=="))
            {
                NodePtr right = ParseRelational();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Equal, node, right);
            }
            else if (Match("!="))
            {
                NodePtr right = ParseRelational();
                node = std::make_shared<BinaryOpNode>(BinaryOp::NotEqual, node, right);
            }
            else if (Match("!is"))
            {
                NodePtr right = ParseRelational();
                node = std::make_shared<BinaryOpNode>(BinaryOp::NotIs, node, right);
            }
            else if (Match("is"))
            {
                NodePtr right = ParseRelational();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Is, node, right);
            }
            else
            {
                break;
            }
        }
        return node;
    }

    NodePtr ParseRelational()
    {
        NodePtr node = ParseShift();
        while (true)
        {
            if (Match("<="))
            {
                NodePtr right = ParseShift();
                node = std::make_shared<BinaryOpNode>(BinaryOp::LessEqual, node, right);
            }
            else if (Match(">="))
            {
                NodePtr right = ParseShift();
                node = std::make_shared<BinaryOpNode>(BinaryOp::GreaterEqual, node, right);
            }
            else if (Peek() == '<' && m_src.substr(m_pos, 2) != "<<")
            {
                Get();
                NodePtr right = ParseShift();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Less, node, right);
            }
            else if (Peek() == '>' && m_src.substr(m_pos, 2) != ">>")
            {
                Get();
                NodePtr right = ParseShift();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Greater, node, right);
            }
            else
            {
                break;
            }
        }
        return node;
    }

    NodePtr ParseShift()
    {
        NodePtr node = ParseAdditive();
        while (true)
        {
            if (Match("<<"))
            {
                NodePtr right = ParseAdditive();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Shl, node, right);
            }
            else if (Match(">>"))
            {
                NodePtr right = ParseAdditive();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Shr, node, right);
            }
            else
            {
                break;
            }
        }
        return node;
    }

    NodePtr ParseAdditive()
    {
        NodePtr node = ParseMultiplicative();
        while (true)
        {
            if (Match("+"))
            {
                NodePtr right = ParseMultiplicative();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Add, node, right);
            }
            else if (Match("-"))
            {
                NodePtr right = ParseMultiplicative();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Sub, node, right);
            }
            else
            {
                break;
            }
        }
        return node;
    }

    NodePtr ParseMultiplicative()
    {
        NodePtr node = ParseUnary();
        while (true)
        {
            if (Match("*"))
            {
                NodePtr right = ParseUnary();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Mul, node, right);
            }
            else if (Match("/"))
            {
                NodePtr right = ParseUnary();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Div, node, right);
            }
            else if (Match("%"))
            {
                NodePtr right = ParseUnary();
                node = std::make_shared<BinaryOpNode>(BinaryOp::Mod, node, right);
            }
            else
            {
                break;
            }
        }
        return node;
    }

    NodePtr ParseUnary()
    {
        SkipWhitespace();
        if (Match("!"))
            return std::make_shared<UnaryOpNode>(UnaryOp::Not, ParseUnary());
        if (Match("~"))
            return std::make_shared<UnaryOpNode>(UnaryOp::BitNot, ParseUnary());
        if (Match("-"))
            return std::make_shared<UnaryOpNode>(UnaryOp::Neg, ParseUnary());
        if (Match("+"))
            return std::make_shared<UnaryOpNode>(UnaryOp::Pos, ParseUnary());
        if (Match("@"))
            return std::make_shared<UnaryOpNode>(UnaryOp::HandleOf, ParseUnary());

        if (Match("cast<"))
        {
            size_t close = m_src.find('>', m_pos);
            if (close != std::string_view::npos)
            {
                std::string typeName(m_src.substr(m_pos, close - m_pos));
                m_pos = close + 1;
                SkipWhitespace();
                if (Match("("))
                {
                    NodePtr inner = ParseExpression();
                    Match(")");
                    return std::make_shared<CastNode>(typeName, inner);
                }
            }
        }

        return ParsePostfix();
    }

    NodePtr ParsePostfix()
    {
        NodePtr node = ParsePrimary();
        while (true)
        {
            SkipWhitespace();
            if (Match("."))
            {
                std::string member = ParseIdentifierName();
                // Check if followed by () method call
                SkipWhitespace();
                if (Match("("))
                {
                    Match(")"); // Whitelist methods like .length()
                }
                node = std::make_shared<MemberAccessNode>(node, member);
            }
            else if (Match("["))
            {
                NodePtr index = ParseExpression();
                Match("]");
                node = std::make_shared<IndexAccessNode>(node, index);
            }
            else
            {
                break;
            }
        }
        return node;
    }

    NodePtr ParsePrimary()
    {
        SkipWhitespace();
        if (Match("("))
        {
            NodePtr node = ParseExpression();
            Match(")");
            return node;
        }

        if (Match("true"))
            return std::make_shared<LiteralNode>(Value::MakeBool(true));
        if (Match("false"))
            return std::make_shared<LiteralNode>(Value::MakeBool(false));
        if (Match("null"))
            return std::make_shared<LiteralNode>(Value::MakeNull());

        // String Literal "..."
        if (Peek() == '"')
        {
            Get();
            std::string s;
            while (Peek() && Peek() != '"')
            {
                char c = Get();
                if (c == '\\' && Peek())
                {
                    char esc = Get();
                    if (esc == 'n')
                        s += '\n';
                    else if (esc == 'r')
                        s += '\r';
                    else if (esc == 't')
                        s += '\t';
                    else
                        s += esc;
                }
                else
                {
                    s += c;
                }
            }
            Match("\"");
            return std::make_shared<LiteralNode>(Value::MakeString(std::move(s)));
        }

        // Hex number: 0x...
        if (m_pos + 1 < m_src.size() && m_src[m_pos] == '0' && (m_src[m_pos + 1] == 'x' || m_src[m_pos + 1] == 'X'))
        {
            m_pos += 2;
            size_t start = m_pos;
            while (std::isxdigit(static_cast<unsigned char>(Peek())))
                Get();
            uint64_t val = std::strtoull(m_src.data() + start, nullptr, 16);
            return std::make_shared<LiteralNode>(Value::MakeInt(static_cast<int64_t>(val)));
        }

        // Decimal number (int or float)
        if (std::isdigit(static_cast<unsigned char>(Peek())))
        {
            size_t start = m_pos;
            bool isFloat = false;
            while (std::isdigit(static_cast<unsigned char>(Peek())) || Peek() == '.')
            {
                if (Peek() == '.')
                    isFloat = true;
                Get();
            }
            if (Peek() == 'f' || Peek() == 'F')
            {
                isFloat = true;
                Get();
            }
            if (isFloat)
            {
                double d = std::strtod(m_src.data() + start, nullptr);
                return std::make_shared<LiteralNode>(Value::MakeFloat(d));
            }
            int64_t val = std::strtoll(m_src.data() + start, nullptr, 10);
            return std::make_shared<LiteralNode>(Value::MakeInt(val));
        }

        // Identifier (supports Scoped Identifiers like DynamicEquipmentType::Undefined)
        std::string ident = ParseIdentifierName();
        std::string ns;
        SkipWhitespace();
        if (Match("::"))
        {
            ns = std::move(ident);
            ident = ParseIdentifierName();
        }

        return std::make_shared<IdentifierNode>(ident, ns);
    }

    std::string ParseIdentifierName()
    {
        SkipWhitespace();
        size_t start = m_pos;
        while (std::isalnum(static_cast<unsigned char>(Peek())) || Peek() == '_')
        {
            Get();
        }
        return std::string(m_src.substr(start, m_pos - start));
    }
};

/** @brief Specifies how a breakpoint's hit count is compared with the configured target. */
enum class HitOp
{
    /** @brief Allows a breakpoint hit at any count. */
    AlwaysTrue,
    /** @brief Requires an exact count specified as a bare number. */
    Exact,
    /** @brief Tests for equality. The parser selects this for the == prefix. */
    Equal,
    /** @brief Requires the count to differ from the target. */
    NotEqual,
    /** @brief Requires a count strictly above the target. */
    Greater,
    /** @brief Allows a count at or above the target. */
    GreaterEqual,
    /** @brief Requires a count strictly below the target. */
    Less,
    /** @brief Allows a count at or below the target. */
    LessEqual,
    /** @brief Requires the count to be a multiple of a positive target. */
    Modulo
};

/** @brief Stores the operation and threshold used by a breakpoint hit condition. */
struct HitCondition
{
    /** @brief Selects the comparison applied to the running hit count. */
    HitOp op = HitOp::AlwaysTrue;
    /** @brief Stores the comparison threshold or modulo divisor. */
    int target = 0;

    /**
     * @brief Builds a hit-count rule from a decimal number with an optional comparison or modulo prefix.
     * @param[in] cond Condition text with a NUL-terminated numeric suffix for decimal conversion.
     * @return The parsed rule. Empty input or input containing only spaces and tabs passes every hit.
     */
    static HitCondition Parse(std::string_view cond)
    {
        HitCondition hc;
        while (!cond.empty() && (cond.front() == ' ' || cond.front() == '\t'))
            cond.remove_prefix(1);
        if (cond.empty())
            return hc;

        if (cond.starts_with("%"))
        {
            hc.op = HitOp::Modulo;
            hc.target = std::atoi(cond.data() + 1);
            return hc;
        }
        if (cond.starts_with("=="))
        {
            hc.op = HitOp::Equal;
            hc.target = std::atoi(cond.data() + 2);
            return hc;
        }
        if (cond.starts_with("!="))
        {
            hc.op = HitOp::NotEqual;
            hc.target = std::atoi(cond.data() + 2);
            return hc;
        }
        if (cond.starts_with(">="))
        {
            hc.op = HitOp::GreaterEqual;
            hc.target = std::atoi(cond.data() + 2);
            return hc;
        }
        if (cond.starts_with(">"))
        {
            hc.op = HitOp::Greater;
            hc.target = std::atoi(cond.data() + 1);
            return hc;
        }
        if (cond.starts_with("<="))
        {
            hc.op = HitOp::LessEqual;
            hc.target = std::atoi(cond.data() + 2);
            return hc;
        }
        if (cond.starts_with("<"))
        {
            hc.op = HitOp::Less;
            hc.target = std::atoi(cond.data() + 1);
            return hc;
        }

        // Bare number N: hitCount == N (exact)
        hc.op = HitOp::Exact;
        hc.target = std::atoi(cond.data());
        return hc;
    }

    /**
     * @brief Tests whether the current hit count satisfies the rule.
     * @param[in] hitCount Running count of breakpoint hits.
     * @return True if the comparison passes. Modulo rules with a nonpositive divisor always fail.
     */
    bool Evaluate(int hitCount) const
    {
        switch (op)
        {
        case HitOp::AlwaysTrue:
            return true;
        case HitOp::Exact:
            return hitCount == target;
        case HitOp::Equal:
            return hitCount == target;
        case HitOp::NotEqual:
            return hitCount != target;
        case HitOp::Greater:
            return hitCount > target;
        case HitOp::GreaterEqual:
            return hitCount >= target;
        case HitOp::Less:
            return hitCount < target;
        case HitOp::LessEqual:
            return hitCount <= target;
        case HitOp::Modulo:
            return target > 0 && (hitCount % target == 0);
        }
        return true;
    }
};

/** @brief Stores the literal and expression segments of a logpoint message. */
struct LogTemplate
{
    /** @brief Holds one part of a message in its original order. */
    struct Segment
    {
        /** @brief Marks a segment originating from braces in the message. */
        bool isExpr = false;
        /** @brief Stores the literal bytes appended when there is no expression to evaluate. */
        std::string text;
        /**
         * @brief Points to the node parsed from the interpolation, or is null when there is no node.
         * @note Interpolations parse only an expression prefix. Malformed text can still produce a node.
         */
        NodePtr ast;
    };

    /** @brief Stores message segments in the order they are appended. */
    std::vector<Segment> segments;

    bool empty() const
    {
        return segments.empty();
    }

    /**
     * @brief Builds a template from literal text and expressions delimited by braces.
     * @param[in] msg Logpoint message with a closing brace for each opening brace.
     * @return The stored segments, or an empty template if the message is empty.
     * @warning An opening brace without a later closing brace prevents the parser from advancing.
     */
    static LogTemplate Parse(std::string_view msg)
    {
        LogTemplate lt;
        size_t i = 0;
        while (i < msg.size())
        {
            if (msg[i] == '{')
            {
                size_t close = msg.find('}', i + 1);
                if (close != std::string_view::npos)
                {
                    std::string token(msg.substr(i + 1, close - i - 1));
                    Parser p(token);
                    Segment seg;
                    seg.isExpr = true;
                    seg.ast = p.ParseExpression();
                    lt.segments.push_back(std::move(seg));
                    i = close + 1;
                    continue;
                }
            }

            size_t nextOpen = msg.find('{', i);
            if (nextOpen == std::string_view::npos)
                nextOpen = msg.size();

            Segment seg;
            seg.isExpr = false;
            seg.text = std::string(msg.substr(i, nextOpen - i));
            lt.segments.push_back(std::move(seg));
            i = nextOpen;
        }
        return lt;
    }

    /**
     * @brief Appends the literal segments and rendered expression results to form the log message.
     * @param[in] ctx Context used for frame and engine lookups.
     * @param[in] stackLevel Zero-based AngelScript call stack level for lookups.
     * @param[in] adapter Host inspection implementation for registered types.
     * @return Rendered message, which can be empty when no segment contributes text.
     */
    std::string Evaluate(asIScriptContext* ctx, asUINT stackLevel, const asIDBHostAdapter& adapter) const
    {
        std::string res;
        for (const auto& seg : segments)
        {
            if (seg.isExpr && seg.ast)
            {
                Value v = seg.ast->Evaluate(ctx, stackLevel, adapter).DereferenceIfAddress();
                res += v.ToString();
            }
            else
            {
                res += seg.text;
            }
        }
        return res;
    }
};

} // namespace as_expr

END_AS_NAMESPACE
