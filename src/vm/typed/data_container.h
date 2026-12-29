#ifndef NOVACLR_VM_TYPED_DATA_CONTAINER_H
#define NOVACLR_VM_TYPED_DATA_CONTAINER_H

#include "vm/typed/bind_extension.h"

#include <iterator>

namespace novaclr::vm::typed::relational {

enum Tag : uint8_t {
    None, Void, Bool, I32 = 8, I64 = 10, Text = 14, Object = 28,
    Set, Table, Column, Row, Relation, Tables, Columns, Rows, Relations, Collection,
    View, RowView, Manager, State, Version, Mapping, DateMode, Format, Schema, ViewState,
    Reader, BaseReader, ReaderInterface, RecordInterface, ReaderExtensions, RowExtensions, RuntimeType, Objects
};

inline constexpr std::string_view names[] = {
    "DataSet", "DataTable", "DataColumn", "DataRow", "DataRelation",
    "DataTableCollection", "DataColumnCollection", "DataRowCollection", "DataRelationCollection",
    "InternalDataCollectionBase", "DataView", "DataRowView", "DataViewManager",
    "DataRowState", "DataRowVersion", "MappingType", "DataSetDateTime", "SerializationFormat",
    "SchemaSerializationMode", "DataViewRowState",
    "DataTableReader", "DbDataReader", "IDataReader", "IDataRecord", "DataReaderExtensions", "DataRowExtensions"
};

inline bool reader_type(uint32_t token) { return token >= Reader && token <= RecordInterface; }
inline bool valid(uint32_t token) { return (token >= Set && token <= Manager) || reader_type(token); }
inline bool assignable(uint32_t expected, uint32_t actual) {
    if (reader_type(expected) && reader_type(actual)) return expected >= actual;
    return valid(actual) && (expected == actual || (expected == Collection && actual >= Tables && actual <= Relations));
}

inline bool reference(const Module& module, uint32_t row, uint32_t tag) {
    return assembly_type_ref(module, row, names[tag - Set], tag == BaseReader ? "System.Data.Common" : "System.Data",
        "System.Data.Common, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline uint32_t identity(const Module& module, uint32_t row) {
    for (uint32_t tag = Reader; tag <= RecordInterface; ++tag)
        if (reference(module, row, tag)) return tag;
    for (uint32_t tag = Set; tag <= Manager; ++tag)
        if (reference(module, row, tag)) return tag;
    return 0;
}

inline bool match(Shape& shape, Tag tag) {
    if (tag == RuntimeType) return shape.take({0x12}) && shape.runtime("Type");
    if (tag == Objects) return shape.take({0x1d, 0x1c});
    if (tag <= Object) return shape.take({static_cast<uint8_t>(tag)});
    uint32_t token = 0;
    return shape.take({static_cast<uint8_t>(valid(tag) ? 0x12 : 0x11)}) &&
           shape.type_ref(token) && reference(shape.module(), token & 0xffffff, tag);
}

inline Type projected(Tag tag) {
    if (valid(tag)) return {Kind::DataContainer, tag};
    switch (tag) {
    case Void: return {};
    case I64: return {Kind::I64};
    case Text: return {Kind::String};
    case RuntimeType: return {Kind::RuntimeType};
    case Objects: return {Kind::ObjectArray};
    case Object: return {Kind::Object};
    default: return {Kind::I32};
    }
}

enum class Op : uint32_t {
    Create, Name, Namespace, Prefix, CaseSensitive, Enforce, Minimum, Display,
    Caption, AllowNull, ReadOnly, Length, Seed, Step, Increment, Unique, Expression,
    Mapping, DateMode, Format, Schema, Initialized, BeginInit, EndInit, Owner, Ordinal,
    SetOrdinal, Tables, Columns, Rows, Relations, Children, Parents, Parent, Child, Nested,
    Count, Synchronized, Item, Add, Contains, IndexOf, CanRemove, Remove, RemoveAt, Insert,
    Clear, Reset, Accept, Reject, Changes, NewRow, Errors, Error, ColumnError, ClearErrors,
    RowState, HasVersion, IsNull, SetAdded, SetModified, BeginEdit, EndEdit, Cancel, Delete,
    Cell, GetParent, DefaultView, DefaultManager, ViewTable, ViewManager, CreateView,
    AllowEdit, AllowNew, AllowDelete, DefaultSort, StateFilter, Sort, Filter, AddNew,
    RowView, RowVersion, IsEdit, IsNew, Clone, Copy, GetChanges, ToTable,
    DataType, DefaultValue, TypedColumn, AddValues, ItemArray, FieldInt, FieldBool, FieldText, FieldObject,
    OpenReader,
    Read, Close, NextResult, Closed, Affected, Depth, HasRows, FieldCount, GetOrdinal, FieldName,
    FieldType, FieldTypeName, ReadValue, ReadValues, ReadBool, ReadInt, ReadText, ReadNull
};

#include "vm/typed/data_reader_bind.inc"

struct Member {
    Tag owner;
    std::string_view name;
    Op op;
    Tag result;
    Tag params[4]{};
};

inline constexpr Member members[] = {
    {Set, ".ctor", Op::Create, Void}, {Set, ".ctor", Op::Create, Void, {Text}},
    {Table, ".ctor", Op::Create, Void}, {Table, ".ctor", Op::Create, Void, {Text}},
    {Table, ".ctor", Op::Create, Void, {Text, Text}},
    {Column, ".ctor", Op::Create, Void}, {Column, ".ctor", Op::Create, Void, {Text}},
    {Column, ".ctor", Op::Create, Void, {Text, RuntimeType}},
    {Column, ".ctor", Op::Create, Void, {Text, RuntimeType, Text}},
    {Column, ".ctor", Op::Create, Void, {Text, RuntimeType, Text, Mapping}},
    {Column, "get_DataType", Op::DataType, RuntimeType},
    {Column, "set_DataType", Op::DataType, Void, {RuntimeType}},
    {Column, "get_DefaultValue", Op::DefaultValue, Object},
    {Column, "set_DefaultValue", Op::DefaultValue, Void, {Object}},
    {Columns, "Add", Op::TypedColumn, Column, {Text, RuntimeType}},
    {Columns, "Add", Op::TypedColumn, Column, {Text, RuntimeType, Text}},
    {Rows, "Add", Op::AddValues, Row, {Objects}},
    {Row, "get_ItemArray", Op::ItemArray, Objects},
    {Row, "set_ItemArray", Op::ItemArray, Void, {Objects}},
    {Set, "CreateDataReader", Op::OpenReader, Reader},
    {Table, "CreateDataReader", Op::OpenReader, Reader},
    {Relation, ".ctor", Op::Create, Void, {Text, Column, Column, Bool}},
    {View, ".ctor", Op::Create, Void}, {View, ".ctor", Op::Create, Void, {Table}},
    {View, ".ctor", Op::Create, Void, {Table, Text, Text, ViewState}},
    {Manager, ".ctor", Op::Create, Void}, {Manager, ".ctor", Op::Create, Void, {Set}},
    {Manager, "CreateDataView", Op::CreateView, View, {Table}},
    {Manager, "get_DataSet", Op::Owner, Set},
    {Set, "get_DefaultViewManager", Op::DefaultManager, Manager},
    {Table, "get_DefaultView", Op::DefaultView, View},
    {Table, "Clone", Op::Clone, Table}, {Table, "Copy", Op::Copy, Table},
    {Table, "GetChanges", Op::GetChanges, Table},
    {Table, "GetChanges", Op::GetChanges, Table, {State}},
    {View, "get_DataViewManager", Op::ViewManager, Manager},
    {View, "get_Count", Op::Count, I32}, {View, "get_Item", Op::Item, RowView, {I32}},
    {View, "BeginInit", Op::BeginInit, Void}, {View, "EndInit", Op::EndInit, Void},
    {View, "Delete", Op::Delete, Void, {I32}}, {View, "AddNew", Op::AddNew, RowView},
    {View, "ToTable", Op::ToTable, Table}, {View, "ToTable", Op::ToTable, Table, {Text}},
    {RowView, "get_DataView", Op::Owner, View}, {RowView, "get_Row", Op::RowView, Row},
    {RowView, "get_RowVersion", Op::RowVersion, Version}, {RowView, "get_IsEdit", Op::IsEdit, Bool},
    {RowView, "get_IsNew", Op::IsNew, Bool},
    {RowView, "BeginEdit", Op::BeginEdit, Void}, {RowView, "EndEdit", Op::EndEdit, Void},
    {RowView, "CancelEdit", Op::Cancel, Void}, {RowView, "Delete", Op::Delete, Void},
    {RowView, "get_Item", Op::Cell, Object, {I32}}, {RowView, "get_Item", Op::Cell, Object, {Text}},
    {RowView, "set_Item", Op::Cell, Void, {I32, Object}}, {RowView, "set_Item", Op::Cell, Void, {Text, Object}},
    {Set, "get_Tables", Op::Tables, Tables}, {Set, "get_Relations", Op::Relations, Relations},
    {Table, "get_DataSet", Op::Owner, Set}, {Table, "get_Columns", Op::Columns, Columns},
    {Table, "get_Rows", Op::Rows, Rows}, {Table, "get_ChildRelations", Op::Children, Relations},
    {Table, "get_ParentRelations", Op::Parents, Relations},
    {Column, "get_Table", Op::Owner, Table}, {Column, "get_Ordinal", Op::Ordinal, I32},
    {Column, "SetOrdinal", Op::SetOrdinal, Void, {I32}},
    {Row, "get_Table", Op::Owner, Table},
    {Relation, "get_DataSet", Op::Owner, Set}, {Relation, "get_ParentTable", Op::Parent, Table},
    {Relation, "get_ChildTable", Op::Child, Table},
    {Set, "BeginInit", Op::BeginInit, Void}, {Set, "EndInit", Op::EndInit, Void},
    {Table, "BeginInit", Op::BeginInit, Void}, {Table, "EndInit", Op::EndInit, Void},
    {Set, "AcceptChanges", Op::Accept, Void}, {Set, "RejectChanges", Op::Reject, Void},
    {Table, "AcceptChanges", Op::Accept, Void}, {Table, "RejectChanges", Op::Reject, Void},
    {Set, "HasChanges", Op::Changes, Bool}, {Set, "HasChanges", Op::Changes, Bool, {State}},
    {Set, "Clear", Op::Clear, Void}, {Set, "Reset", Op::Reset, Void},
    {Table, "Clear", Op::Clear, Void}, {Table, "Reset", Op::Reset, Void},
    {Table, "NewRow", Op::NewRow, Row},
    {Collection, "get_Count", Op::Count, I32},
    {Collection, "get_IsReadOnly", Op::ReadOnly, Bool},
    {Collection, "get_IsSynchronized", Op::Synchronized, Bool},
    {Rows, "get_Count", Op::Count, I32}, {Rows, "get_Item", Op::Item, Row, {I32}},
    {Rows, "Add", Op::Add, Void, {Row}}, {Rows, "InsertAt", Op::Insert, Void, {Row, I32}},
    {Rows, "Clear", Op::Clear, Void}, {Rows, "IndexOf", Op::IndexOf, I32, {Row}},
    {Rows, "Remove", Op::Remove, Void, {Row}}, {Rows, "RemoveAt", Op::RemoveAt, Void, {I32}},
    {Tables, "Add", Op::Add, Table}, {Tables, "Add", Op::Add, Table, {Text}},
    {Tables, "Add", Op::Add, Table, {Text, Text}},
    {Tables, "get_Item", Op::Item, Table, {Text, Text}},
    {Tables, "IndexOf", Op::IndexOf, I32, {Text, Text}},
    {Tables, "Contains", Op::Contains, Bool, {Text, Text}},
    {Tables, "Remove", Op::Remove, Void, {Text, Text}},
    {Columns, "Add", Op::Add, Column}, {Columns, "Add", Op::Add, Column, {Text}},
    {Relations, "Add", Op::Add, Relation, {Text, Column, Column, Bool}},
    {Row, "AcceptChanges", Op::Accept, Void}, {Row, "RejectChanges", Op::Reject, Void},
    {Row, "BeginEdit", Op::BeginEdit, Void}, {Row, "EndEdit", Op::EndEdit, Void},
    {Row, "CancelEdit", Op::Cancel, Void}, {Row, "Delete", Op::Delete, Void},
    {Row, "ClearErrors", Op::ClearErrors, Void}, {Row, "SetAdded", Op::SetAdded, Void},
    {Row, "SetModified", Op::SetModified, Void}, {Row, "get_RowState", Op::RowState, State},
    {Row, "HasVersion", Op::HasVersion, Bool, {Version}},
    {Row, "IsNull", Op::IsNull, Bool, {Column, Version}},
    {Row, "GetParentRow", Op::GetParent, Row, {Text}},
    {Row, "GetParentRow", Op::GetParent, Row, {Relation}},
    {Row, "GetParentRow", Op::GetParent, Row, {Text, Version}},
    {Row, "GetParentRow", Op::GetParent, Row, {Relation, Version}}
};

struct Property {
    Tag owner;
    std::string_view name;
    Op op;
    Tag type;
    bool writable = true;
};
inline constexpr Property properties[] = {
    {View, "Table", Op::ViewTable, Table}, {View, "IsInitialized", Op::Initialized, Bool, false},
    {View, "AllowEdit", Op::AllowEdit, Bool}, {View, "AllowNew", Op::AllowNew, Bool},
    {View, "AllowDelete", Op::AllowDelete, Bool}, {View, "ApplyDefaultSort", Op::DefaultSort, Bool},
    {View, "RowStateFilter", Op::StateFilter, ViewState},
    {View, "RowFilter", Op::Filter, Text, false}, {View, "Sort", Op::Sort, Text, false},
    {Set, "DataSetName", Op::Name, Text}, {Table, "TableName", Op::Name, Text},
    {Column, "ColumnName", Op::Name, Text}, {Relation, "RelationName", Op::Name, Text},
    {Set, "Namespace", Op::Namespace, Text}, {Table, "Namespace", Op::Namespace, Text},
    {Column, "Namespace", Op::Namespace, Text},
    {Set, "Prefix", Op::Prefix, Text}, {Table, "Prefix", Op::Prefix, Text},
    {Column, "Prefix", Op::Prefix, Text},
    {Set, "CaseSensitive", Op::CaseSensitive, Bool}, {Table, "CaseSensitive", Op::CaseSensitive, Bool},
    {Set, "EnforceConstraints", Op::Enforce, Bool}, {Table, "MinimumCapacity", Op::Minimum, I32},
    {Set, "IsInitialized", Op::Initialized, Bool, false}, {Table, "IsInitialized", Op::Initialized, Bool, false},
    {Set, "HasErrors", Op::Errors, Bool, false}, {Table, "HasErrors", Op::Errors, Bool, false},
    {Set, "RemotingFormat", Op::Format, Format, false}, {Table, "RemotingFormat", Op::Format, Format, false},
    {Set, "SchemaSerializationMode", Op::Schema, Schema, false},
    {Table, "DisplayExpression", Op::Display, Text, false},
    {Column, "AllowDBNull", Op::AllowNull, Bool}, {Column, "ReadOnly", Op::ReadOnly, Bool},
    {Column, "AutoIncrement", Op::Increment, Bool, false}, {Column, "AutoIncrementSeed", Op::Seed, I64},
    {Column, "AutoIncrementStep", Op::Step, I64}, {Column, "Caption", Op::Caption, Text},
    {Column, "ColumnMapping", Op::Mapping, Mapping}, {Column, "DateTimeMode", Op::DateMode, DateMode, false},
    {Column, "Expression", Op::Expression, Text, false}, {Column, "MaxLength", Op::Length, I32},
    {Column, "Unique", Op::Unique, Bool},
    {Row, "RowError", Op::Error, Text}, {Row, "HasErrors", Op::Errors, Bool, false},
    {Relation, "Nested", Op::Nested, Bool, false}
};

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || request.int_comparer ||
        request.forwarding_exception || (request.parent & 7u) != 1) return false;
    const auto key = identity(request.module, request.parent >> 3);
    if (reader_type(key)) return bind_record(request, static_cast<Tag>(key), result);
    if (!key && reference(request.module, request.parent >> 3, ReaderExtensions))
        return bind_record(request, ReaderExtensions, result);
    if (!key) return false;
    const auto owner = static_cast<Tag>(key);
    const auto accept = [&](const Member& member) {
        if (member.owner != owner || member.name != request.name) return false;
        auto shape = request.shape;
        uint8_t count = 0;
        for (auto p : member.params) if (p) ++count;
        if (!shape.take({0x20, count}) || !match(shape, member.result)) return false;
        Signature sig{projected(member.result), {}, true};
        for (auto p : member.params) {
            if (!p) break;
            if (!match(shape, p)) return false;
            sig.parameters.push_back(projected(p));
        }
        if (!shape.end()) return false;
        result = {std::move(sig), projected(owner), request.token, Builtin::DataContainer,
                  static_cast<uint32_t>(member.op)};
        return true;
    };
    for (const auto& m : members) if (accept(m)) return true;
    if (request.name.substr(0, 4) == "get_" || request.name.substr(0, 4) == "set_") {
        const bool setter = request.name.substr(0, 4) == "set_";
        for (const auto& p : properties) {
            if (p.owner != owner || p.name != request.name.substr(4) || (setter && !p.writable)) continue;
            return setter ? accept({owner, request.name, p.op, Void, {p.type}}) :
                            accept({owner, request.name, p.op, p.type});
        }
    }
    if (owner == Columns || owner == Tables || owner == Relations) {
        Tag entry = owner == Columns ? Column : owner == Tables ? Table : Relation;
        return accept({owner, "get_Item", Op::Item, entry, {I32}}) ||
               accept({owner, "get_Item", Op::Item, entry, {Text}}) ||
               accept({owner, "Contains", Op::Contains, Bool, {Text}}) ||
               accept({owner, "Add", Op::Add, Void, {entry}}) ||
               accept({owner, "CanRemove", Op::CanRemove, Bool, {entry}}) ||
               accept({owner, "IndexOf", Op::IndexOf, I32, {Text}}) ||
               accept({owner, "IndexOf", Op::IndexOf, I32, {entry}}) ||
               accept({owner, "Remove", Op::Remove, Void, {Text}}) ||
               accept({owner, "Remove", Op::Remove, Void, {entry}}) ||
               accept({owner, "RemoveAt", Op::RemoveAt, Void, {I32}}) ||
               accept({owner, "Clear", Op::Clear, Void});
    }
    if (owner == Row) {
        for (auto column : {I32, Text, Column}) {
            if (accept({owner, "IsNull", Op::IsNull, Bool, {column}}) ||
                accept({owner, "GetColumnError", Op::ColumnError, Text, {column}}) ||
                accept({owner, "SetColumnError", Op::ColumnError, Void, {column, Text}}) ||
                accept({owner, "get_Item", Op::Cell, Object, {column}}) ||
                accept({owner, "get_Item", Op::Cell, Object, {column, Version}}) ||
                accept({owner, "set_Item", Op::Cell, Void, {column, Object}})) return true;
        }
    }
    return false;
}

}  // namespace novaclr::vm::typed::relational
#endif
