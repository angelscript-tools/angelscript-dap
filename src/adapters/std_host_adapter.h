// SPDX-License-Identifier: MIT
#pragma once

#include "as_debugger_host.h"

BEGIN_AS_NAMESPACE

/**
 * @brief Inspects objects from the standard scriptstdstring, scriptarray, and scriptdictionary add-ons.
 * @note Build and link those add-on sources in the host. Keep inspected objects stable while their addresses are used.
 * @pre Supply actual std::string, CScriptArray, or CScriptDictionary objects for the corresponding inspection calls.
 *     The type predicates check metadata only. They exclude script objects and cannot verify a native layout.
 */
class StdHostAdapter final : public asIDBHostAdapter
{
  public:
    /**
     * @brief Checks string registration metadata.
     * @param[in] type AngelScript metadata to inspect.
     * @return True for the name "string" with asOBJ_VALUE and without asOBJ_SCRIPT_OBJECT.
     */
    bool IsStringType(asITypeInfo* type) const override;
    /**
     * @brief Checks array registration metadata.
     * @param[in] type AngelScript metadata to inspect.
     * @return True for the name "array" with asOBJ_REF and asOBJ_TEMPLATE and without asOBJ_SCRIPT_OBJECT.
     */
    bool IsArrayType(asITypeInfo* type) const override;
    /**
     * @brief Checks dictionary registration metadata.
     * @param[in] type AngelScript metadata to inspect.
     * @return True for the name "dictionary" with asOBJ_REF and asOBJ_GC and without asOBJ_SCRIPT_OBJECT.
     */
    bool IsDictionaryType(asITypeInfo* type) const override;
    /**
     * @brief Reports the byte length of a standard string and optionally copies its contents.
     * @param[in] type Registration metadata used to check the string type.
     * @param[in] object Address of a std::string, or null.
     * @param[out] buffer Destination for the copied bytes and NUL terminator when capacity is nonzero.
     * @param[in] capacity Destination size in bytes including space for the terminator, or zero for a length query.
     * @param[out] length Full string length in bytes on success.
     * @param[in] usage Inspection category. All categories use the same read.
     * @return True on success, or false if the object is null or the type does not match.
     */
    bool ReadString(asITypeInfo* type, const void* object, char* buffer, std::size_t capacity, std::size_t& length,
                    asIDBInspection usage) const override;
    /**
     * @brief Reads the element count and type from a standard script array.
     * @param[in] type Registration metadata used to check the array type.
     * @param[in] object Address of a CScriptArray, or null.
     * @param[out] view Count and type, plus a borrowed pointer to the script array for element reads.
     * @param[in] usage Inspection category. All categories use the same view.
     * @return True on success, or false if the object is null or the type does not match.
     */
    bool InspectArray(asITypeInfo* type, const void* object, asIDBArrayView& view,
                      asIDBInspection usage) const override;
    /**
     * @brief Obtains the value address or handle slot returned by the script array.
     * @param[in] view Metadata and borrowed CScriptArray from InspectArray.
     * @param[in] index Zero-based element position.
     * @param[out] address Borrowed value address or handle slot on success.
     * @return True if the view has storage and the index is within the view's count.
     */
    bool ReadArrayElement(const asIDBArrayView& view, std::size_t index, void*& address) const override;
    /**
     * @brief Reads the entry count from a standard script dictionary.
     * @param[in] object Address of a CScriptDictionary, or null.
     * @param[out] count Number of entries, including zero for an empty dictionary.
     * @return True on success, or false if the object is null.
     */
    bool GetDictionarySize(const void* object, std::size_t& count) const override;
    /**
     * @brief Enumerates entries in the script dictionary's iteration order.
     * @param[in] object Address of a CScriptDictionary, or null.
     * @param[out] entries Destination for copied keys, type IDs, and borrowed value addresses.
     * @param[in] capacity Maximum number of entries to write.
     * @return Number written, or zero if the object is null, the dictionary is empty, or capacity is zero.
     */
    std::size_t ReadDictionary(const void* object, asIDBDictionaryEntry* entries, std::size_t capacity) const override;
};

END_AS_NAMESPACE
