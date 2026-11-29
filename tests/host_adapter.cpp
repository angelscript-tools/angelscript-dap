// SPDX-License-Identifier: MIT
#include "as_debugger.h"

#include <iostream>

#ifdef AS_USE_NAMESPACE
using namespace AngelScript;
#endif

namespace
{
class FakeAdapter final : public asIDBHostAdapter
{
  public:
    bool stringType = true;
    bool IsStringType([[maybe_unused]] asITypeInfo* type) const override
    {
        return stringType;
    }
    bool IsArrayType([[maybe_unused]] asITypeInfo* type) const override
    {
        return true;
    }
    bool IsDictionaryType([[maybe_unused]] asITypeInfo* type) const override
    {
        return true;
    }

    bool ReadString([[maybe_unused]] asITypeInfo* type, [[maybe_unused]] const void* object, char* buffer,
                    std::size_t capacity, std::size_t& length, [[maybe_unused]] asIDBInspection usage) const override
    {
        constexpr std::string_view text = "from adapter";
        length = text.size();
        if (capacity)
            buffer[text.copy(buffer, capacity - 1)] = '\0';
        return true;
    }

    bool InspectArray([[maybe_unused]] asITypeInfo* type, const void* object, asIDBArrayView& view,
                      [[maybe_unused]] asIDBInspection usage) const override
    {
        view = {2, asTYPEID_INT32, object};
        return true;
    }

    bool ReadArrayElement(const asIDBArrayView& view, std::size_t index, void*& address) const override
    {
        address = const_cast<int*>(static_cast<const int*>(view.storage)) + index;
        return true;
    }

    bool GetDictionarySize([[maybe_unused]] const void* object, std::size_t& count) const override
    {
        count = 7;
        return true;
    }

    std::size_t ReadDictionary([[maybe_unused]] const void* object, [[maybe_unused]] asIDBDictionaryEntry* entries,
                               [[maybe_unused]] std::size_t capacity) const override
    {
        return 0;
    }
};

class TestDebugger final : public asIDBDebugger
{
  public:
    explicit TestDebugger(const asIDBHostAdapter& adapter) : asIDBDebugger(nullptr, adapter)
    {
    }
    std::string FetchSource([[maybe_unused]] const char* section) override
    {
        return {};
    }

  protected:
    void Suspend() override
    {
    }
    void Resume() override
    {
    }
    std::unique_ptr<asIDBCache> CreateCache([[maybe_unused]] asIScriptContext* ctx) override
    {
        return {};
    }
};
} // namespace

int main()
{
    FakeAdapter adapter;
    TestDebugger debugger(adapter);
    int values[]{10, 27};
    auto variable = std::make_shared<asIDBVariable>(debugger);
    variable->address = {0, false, values};

    asIDBArrayTypeEvaluator array;
    array.Evaluate(variable);
    if (variable->value != "2 elements" || !variable->expandable)
    {
        std::cerr << "Array evaluation did not use the host adapter\n";
        return 1;
    }

    asIDBDictionaryTypeEvaluator dictionary;
    dictionary.Evaluate(variable);
    if (variable->value != "7 entries" || !variable->expandable)
    {
        std::cerr << "Dictionary evaluation did not use the host adapter\n";
        return 1;
    }

    auto text = as_expr::Value::MakeAddress(values, 0, false, nullptr, adapter);
    if (text.ToString() != "from adapter")
    {
        std::cerr << "Expression string evaluation did not use the host adapter\n";
        return 1;
    }

    adapter.stringType = false;
    as_expr::IndexAccessNode index(
        std::make_shared<as_expr::LiteralNode>(as_expr::Value::MakeAddress(values, 0, false, nullptr, adapter)),
        std::make_shared<as_expr::LiteralNode>(as_expr::Value::MakeInt(1)));
    auto element = index.Evaluate(nullptr, 0, adapter);
    if (element.kind != as_expr::ValueKind::Int || element.iVal != 27)
    {
        std::cerr << "Expression indexing did not use the host adapter\n";
        return 1;
    }
}
