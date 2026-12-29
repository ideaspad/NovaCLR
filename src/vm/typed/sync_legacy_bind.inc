inline bool cookie_type(const Module& module, uint32_t rid) {
    return assembly_type_ref(module, rid, "LockCookie", "System.Threading", threading);
}

inline bool legacy_binding(const BindingRequest& request, uint32_t family, Call& result) {
    auto shape = request.shape;
    const auto name = request.name;
    constexpr Type cookie{Kind::LockCookie}, integer{Kind::I32};
    const Type owner = family ? Type{Kind::SyncPrimitive, family} : cookie;
    const auto match = [&](Op operation, Type output, std::initializer_list<Type> args = {}, bool instance = true) {
        result = {{output, args, instance}, owner, request.token, Builtin::SyncPrimitive,
                  static_cast<uint32_t>(operation)};
        return true;
    };
    const auto consume_cookie = [&] {
        uint32_t token = 0;
        return shape.take({0x11}) && shape.type_ref(token) && cookie_type(request.module, token & 0xffffffu);
    };
    if (!family) {
        if (name == "Equals" && shape.take({0x20, 1, 2}) && consume_cookie() && shape.end())
            return match(Op::CookieEquals, integer, {cookie});
        if ((name == "op_Equality" || name == "op_Inequality") && shape.take({0, 2, 2}) &&
            consume_cookie() && consume_cookie() && shape.end())
            return match(name == "op_Equality" ? Op::CookieEqual : Op::CookieUnequal, integer, {cookie, cookie}, false);
        return false;
    }
    if (name == ".ctor" && shape.end({0x20, 0, 1})) return match(Op::Construct, {});
    if (name == "get_IsReaderLockHeld" && shape.end({0x20, 0, 2})) return match(Op::LegacyReader, integer);
    if (name == "get_IsWriterLockHeld" && shape.end({0x20, 0, 2})) return match(Op::LegacyWriter, integer);
    if (name == "get_WriterSeqNum" && shape.end({0x20, 0, 8})) return match(Op::LegacySequence, integer);
    if (name == "AnyWritersSince" && shape.end({0x20, 1, 2, 8}))
        return match(Op::LegacyWritersSince, integer, {integer});
    if (name == "ReleaseReaderLock" && shape.end({0x20, 0, 1})) return match(Op::LegacyExitRead, {});
    if (name == "ReleaseWriterLock" && shape.end({0x20, 0, 1})) return match(Op::LegacyExitWrite, {});
    if (name == "ReleaseLock" && shape.take({0x20, 0}) && consume_cookie() && shape.end())
        return match(Op::LegacySave, cookie);
    if (name == "DowngradeFromWriterLock" || name == "RestoreLock") {
        if (!shape.take({0x20, 1, 1, 0x10}) || !consume_cookie() || !shape.end()) return false;
        return match(name == "RestoreLock" ? Op::LegacyRestore : Op::LegacyDowngrade, {},
                     {{Kind::LockCookieAddress}});
    }
    const bool upgrade = name == "UpgradeToWriterLock";
    if (!upgrade && name != "AcquireReaderLock" && name != "AcquireWriterLock") return false;
    if (!shape.take({0x20, 1}) || !(upgrade ? consume_cookie() : shape.take({1}))) return false;
    const bool ms = shape.end({8});
    if (!ms && !(shape.take({0x11}) && shape.runtime("TimeSpan") && shape.end())) return false;
    const auto operation = upgrade ? Op::LegacyUpgrade :
        name == "AcquireReaderLock" ? Op::LegacyRead : Op::LegacyWrite;
    return match(operation, upgrade ? cookie : Type{}, {ms ? integer : Type{Kind::TimeSpan}});
}
