#ifndef NOVACLR_VM_TYPED_DB_COMMON_H
#define NOVACLR_VM_TYPED_DB_COMMON_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/data_container.h"

namespace novaclr::vm::typed::db_common {

enum Tag : uint32_t {
    None, Void, Bool, I32 = 8, String = 14, Object = 28,
    Connection, Keys, Values, ColumnMap, TableMap, ColumnMaps, TableMaps,
    Builder, OutObject, MappingAction, SchemaAction, ColumnObject, TableObject,
    DataTable, DataSet, DataColumn, RuntimeType, Providers
};

inline bool valid(uint32_t tag) { return tag >= Connection && tag <= TableMaps; }
inline bool view(Type type) {
    return type.kind == Kind::DbCommon && (type.token == Keys || type.token == Values);
}

inline bool reference(const Module& module, uint32_t row, Tag tag) {
    const auto name = tag == Connection ? "DbConnectionStringBuilder" :
        tag == Providers ? "DbProviderFactories" :
        tag == ColumnMap ? "DataColumnMapping" : tag == TableMap ? "DataTableMapping" :
        tag == ColumnMaps ? "DataColumnMappingCollection" : tag == TableMaps ? "DataTableMappingCollection" :
        tag == MappingAction ? "MissingMappingAction" : "MissingSchemaAction";
    return assembly_type_ref(module, row, name,
        tag == MappingAction || tag == SchemaAction ? "System.Data" : "System.Data.Common",
        "System.Data.Common, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
}

inline Tag identity(const Module& module, uint32_t row) {
    for (auto tag : {Connection, ColumnMap, TableMap, ColumnMaps, TableMaps})
        if (reference(module, row, tag)) return tag;
    return None;
}

inline Type project(Tag tag) {
    if (valid(tag)) return {Kind::DbCommon, tag};
    if (tag == ColumnObject || tag == TableObject)
        return {Kind::DbCommon, tag == ColumnObject ? ColumnMap : TableMap};
    if (tag == DataSet) return relational::projected(relational::Set);
    if (tag == DataTable) return relational::projected(relational::Table);
    if (tag == DataColumn) return relational::projected(relational::Column);
    if (tag == RuntimeType) return {Kind::RuntimeType};
    if (tag == String) return {Kind::String};
    if (tag == Object) return {Kind::Object};
    if (tag == Builder) return {Kind::Builder};
    if (tag == OutObject) return {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
    return {tag == Void ? Kind::Void : Kind::I32};
}

inline bool match(Shape& shape, Tag tag) {
    if (tag <= Object) return shape.take({static_cast<uint8_t>(tag)});
    if (tag == ColumnObject || tag == TableObject) return shape.take({0x1c});
    if (tag == DataSet) return relational::match(shape, relational::Set);
    if (tag == DataTable) return relational::match(shape, relational::Table);
    if (tag == DataColumn) return relational::match(shape, relational::Column);
    if (tag == RuntimeType) return shape.take({0x12}) && shape.runtime("Type");
    if (tag == Builder) return shape.take({0x12}) && shape.runtime("StringBuilder", "System.Text");
    if (tag == OutObject) return shape.take({0x10, 0x1c});
    if (tag == Keys || tag == Values)
        return shape.take({0x12}) && shape.runtime("ICollection", "System.Collections");
    uint32_t token = 0;
    return shape.take({static_cast<uint8_t>(valid(tag) ? 0x12 : 0x11)}) &&
           shape.type_ref(token) && reference(shape.module(), token & 0xffffffu, tag);
}

enum class Op : uint32_t {
    Create, GetText, SetText, GetBrowsable, SetBrowsable, Fixed, ReadOnly, Count, Item, Put,
    Contains, Should, Clear, Equivalent, Remove, TryGet, Append, GetKeys, GetValues,
    Source, Destination, ChildMappings, ChildMapping, SchemaMapping, SchemaTable, SchemaColumn, MappedColumn,
    Index, DestIndex, ByDestination, SetMapping, AddMapping, Insert, RemoveAt,
    Register, Unregister, Factories
};

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || request.int_comparer ||
        request.forwarding_exception || (request.parent & 7u) != 1) return false;
    const auto tag = reference(request.module, request.parent >> 3, Providers) ? Providers :
        identity(request.module, request.parent >> 3);
    if (!tag) return false;
    const auto accept = [&](Op op, Tag out, std::initializer_list<Tag> parameters, bool instance = true) {
        auto shape = request.shape;
        if (!shape.take({static_cast<uint8_t>(instance ? 0x20 : 0),
                         static_cast<uint8_t>(parameters.size())}) || !match(shape, out)) return false;
        Signature sig{project(out), {}, instance};
        for (auto p : parameters) {
            if (!match(shape, p)) return false;
            sig.parameters.push_back(project(p));
        }
        if (!shape.end()) return false;
        result = {std::move(sig), instance ? project(tag) : Type{}, request.token,
                  Builtin::DbCommon, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    if (tag == Providers) {
        if (name == "RegisterFactory") return accept(Op::Register, Void, {String, String}, false);
        if (name == "UnregisterFactory") return accept(Op::Unregister, Bool, {String}, false);
        return name == "GetFactoryClasses" && accept(Op::Factories, DataTable, {}, false);
    }
    const auto source = tag == ColumnMap ? "SourceColumn" : "SourceTable";
    const auto dest = tag == ColumnMap ? "DataSetColumn" : "DataSetTable";
    if (tag == ColumnMap || tag == TableMap) {
        if (name == ".ctor")
            return accept(Op::Create, Void, {}) || accept(Op::Create, Void, {String, String});
        if (name.size() >= 4 && (name.substr(0, 4) == "get_" || name.substr(0, 4) == "set_")) {
            const auto property = name.substr(4);
            if (property == source || property == dest) {
                const auto op = property == source ? Op::Source : Op::Destination;
                return name.front() == 'g' ? accept(op, String, {}) : accept(op, Void, {String});
            }
        }
        if (tag == TableMap) {
            if (name == "get_ColumnMappings") return accept(Op::ChildMappings, ColumnMaps, {});
            if (name == "GetColumnMappingBySchemaAction")
                return accept(Op::ChildMapping, ColumnMap, {String, MappingAction});
            if (name == "GetDataTableBySchemaAction")
                return accept(Op::SchemaTable, DataTable, {DataSet, SchemaAction});
            if (name == "GetDataColumn")
                return accept(Op::MappedColumn, DataColumn, {String, RuntimeType, DataTable, MappingAction, SchemaAction});
        } else if (name == "GetDataColumnBySchemaAction") {
            return accept(Op::SchemaColumn, DataColumn, {DataTable, RuntimeType, SchemaAction}) ||
                   accept(Op::SchemaColumn, DataColumn, {String, String, DataTable, RuntimeType, SchemaAction}, false);
        }
        return false;
    }
    if (tag == ColumnMaps || tag == TableMaps) {
        const bool tables = tag == TableMaps;
        const auto item = tables ? TableMap : ColumnMap;
        const auto boxed = tables ? TableObject : ColumnObject;
        if (name == ".ctor") return accept(Op::Create, Void, {});
        if (name == "get_Count") return accept(Op::Count, I32, {});
        if (name == "Clear") return accept(Op::Clear, Void, {});
        if (name == "get_Item")
            return accept(Op::Item, item, {I32}) || accept(Op::Item, item, {String});
        if (name == "set_Item")
            return accept(Op::SetMapping, Void, {I32, item}) || accept(Op::SetMapping, Void, {String, item});
        if (name == "Add")
            return accept(Op::AddMapping, item, {String, String}) || accept(Op::AddMapping, I32, {boxed});
        if (name == "Contains")
            return accept(Op::Contains, Bool, {String}) || accept(Op::Contains, Bool, {boxed});
        if (name == "IndexOf")
            return accept(Op::Index, I32, {String}) || accept(Op::Index, I32, {boxed});
        if (name == (tables ? "IndexOfDataSetTable" : "IndexOfDataSetColumn"))
            return accept(Op::DestIndex, I32, {String});
        if (name == (tables ? "GetByDataSetTable" : "GetByDataSetColumn"))
            return accept(Op::ByDestination, item, {String});
        if (name == "Insert")
            return accept(Op::Insert, Void, {I32, item}) || accept(Op::Insert, Void, {I32, boxed});
        if (name == "Remove")
            return accept(Op::Remove, Void, {item}) || accept(Op::Remove, Void, {boxed});
        if (name == "RemoveAt")
            return accept(Op::RemoveAt, Void, {I32}) || accept(Op::RemoveAt, Void, {String});
        if (tables && name == "GetTableMappingBySchemaAction")
            return accept(Op::SchemaMapping, item, {tag, String, String, MappingAction}, false);
        if (!tables && name == "GetColumnMappingBySchemaAction")
            return accept(Op::SchemaMapping, item, {tag, String, MappingAction}, false);
        if (!tables && name == "GetDataColumn")
            return accept(Op::MappedColumn, DataColumn,
                          {tag, String, RuntimeType, DataTable, MappingAction, SchemaAction}, false);
        return false;
    }
    if (name == ".ctor") return accept(Op::Create, Void, {}) || accept(Op::Create, Void, {Bool});
    if (name == "get_ConnectionString") return accept(Op::GetText, String, {});
    if (name == "set_ConnectionString") return accept(Op::SetText, Void, {String});
    if (name == "get_BrowsableConnectionString") return accept(Op::GetBrowsable, Bool, {});
    if (name == "set_BrowsableConnectionString") return accept(Op::SetBrowsable, Void, {Bool});
    if (name == "get_IsFixedSize") return accept(Op::Fixed, Bool, {});
    if (name == "get_IsReadOnly") return accept(Op::ReadOnly, Bool, {});
    if (name == "get_Count") return accept(Op::Count, I32, {});
    if (name == "get_Keys") return accept(Op::GetKeys, Keys, {});
    if (name == "get_Values") return accept(Op::GetValues, Values, {});
    if (name == "get_Item") return accept(Op::Item, Object, {String});
    if (name == "set_Item" || name == "Add") return accept(Op::Put, Void, {String, Object});
    if (name == "ContainsKey") return accept(Op::Contains, Bool, {String});
    if (name == "ShouldSerialize") return accept(Op::Should, Bool, {String});
    if (name == "Clear") return accept(Op::Clear, Void, {});
    if (name == "EquivalentTo") return accept(Op::Equivalent, Bool, {Connection});
    if (name == "Remove") return accept(Op::Remove, Bool, {String});
    if (name == "TryGetValue") return accept(Op::TryGet, Bool, {String, OutObject});
    if (name == "AppendKeyValuePair")
        return accept(Op::Append, Void, {Builder, String, String}, false) ||
               accept(Op::Append, Void, {Builder, String, String, Bool}, false);
    return false;
}

}  // namespace novaclr::vm::typed::db_common
#endif
