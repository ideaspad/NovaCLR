// Shared managed graph for string construction. The allocator is the
// InternalCall behind the IntPtr wrapper. The copy runs both managed
// Memmove bodies before reaching the existing byte-level primitives.
add(Id::Allocate, {text, "FastAllocateString", 0x93, 0, {0, 1, 14, 0x18}, K::Text, {K::Native},
                   bind.typed({7, 1, 0x11}, type_handle), {K::TypeHandle}});
add(Id::TypeHandleOf, {type_handle, "TypeHandleOf", 0x96, 0x100, bind.typed({0x10, 1, 0, 0x11}, type_handle),
                       K::TypeHandle, {}});
add(Id::FromHandle, {type, "GetTypeFromHandle", 0x96, 0,
                     bind.typed(bind.typed({0, 1, 0x12}, type, {0x11}), runtime_handle),
                     K::StringType, {K::RuntimeHandle}});
const auto type_getter = bind.typed({0x20, 0, 0x11}, runtime_handle);
add(Id::VirtualHandle, {type, "get_TypeHandle", 0x9c6, 0, type_getter, K::RuntimeHandle, {K::StringType}});
add(Id::GetHandle, {runtime_class, "get_TypeHandle", 0x8c6, 0, type_getter, K::RuntimeHandle, {K::StringType}});
add(Id::RuntimeCtor, {runtime_handle, ".ctor", 0x1883, 0, bind.typed({0x20, 1, 1, 0x12}, runtime_class),
                      K::Void, {K::Self, K::StringType}});
add(Id::ToPointer, {runtime_handle, "ToIntPtr", 0x96, 0, bind.typed({0, 1, 0x18, 0x11}, runtime_handle),
                    K::TypeAddress, {K::RuntimeHandle}});
add(Id::HandleValue, {runtime_handle, "get_Value", 0x886, 0, {0x20, 0, 0x18},
                      K::TypeAddress, {K::RuntimeHandleRef}});
add(Id::TypeCtor, {type_handle, ".ctor", 0x1886, 0x100, {0x20, 1, 1, 0xf, 1},
                   K::Void, {K::Self, K::TypeAddress}});
add(Id::AsMethodTable, {type_handle, "AsMethodTable", 0x86, 0x100, bind.typed({0x20, 0, 0xf, 0x11}, method_table),
                        K::TypeAddress, {K::TypeHandleRef}});
add(Id::NewText, {text, "FastAllocateString", 0x93, 0x1000, bind.typed({0, 2, 14, 0xf, 0x11}, method_table, {0x18}),
                  K::Text, {K::TypeAddress, K::Native}});
require(!at(Id::NewText).function.method->rva, "invalid string allocator service");

add(Id::BufferMove, {"System.Buffer", "Memmove", 0x93, 0x100,
                     {0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19},
                     K::Void, {K::CharRef, K::CharRef, K::Native}});
const Bytes move_sig{0, 3, 1, 0x10, 5, 0x10, 5, 0x19};
const Shape move_args{K::ByteRef, K::ByteRef, K::Native};
add(Id::ByteMove, {"System.SpanHelpers", "Memmove", 0x93, 0, move_sig, K::Void, move_args});
move = std::make_unique<LinkedByteMove>(core, *at(Id::ByteMove).function.method);
bytes += move->bytes();
add(Id::AddNative, {unsafe_type, "Add", 0x96, 0x100, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18},
                    K::CharRef, {K::CharRef, K::Native}});
add(Id::AddInt, {unsafe_type, "Add", 0x96, 0x100, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8},
                 K::CharRef, {K::CharRef, K::Int}});
add(Id::Contains, {"System.Runtime.CompilerServices.RuntimeHelpers", "IsReferenceOrContainsReferences",
                   0x96, 0, {0x10, 1, 0, 2}, K::Int, {}});
add(Id::AsByte, {unsafe_type, "As", 0x96, 0x100, {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0},
                 K::ByteRef, {K::CharRef}});

add(Id::Barrier, {"System.Buffer", "BulkMoveWithWriteBarrier", 0x93, 0, move_sig, K::Void, move_args});
