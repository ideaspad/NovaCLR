// Reuse the same ABI/context fixture as the I4 checks. Only in-memory
// copies are altered, so the real runtime and application remain unchanged.

void wide_scopes(const Context& ctx) {
    ModuleIndex index, other;
    const auto plan = ctx.compile(index, "Before");
    const auto closed = ctx.compile(index, "Closed");
    const auto repeated = ctx.compile(index, "Repeated");
    const auto same = ctx.compile(index, "SameSlots");
    CHECK(plan.external.empty() && plan.linked_calls.size() == 1);
    CHECK(closed.linked_calls.size() == 6 && repeated.linked_calls.size() == 2);
    CHECK(same.linked_calls.size() == 1);
    const auto& entry = *plan.linked_calls.begin();
    const auto key = entry.first;
    const auto& root = entry.second->root();
    CHECK(root.function.origin && root.function.origin->assembly_name == "System.Private.CoreLib");
    CHECK(root.function.method->type == "System.Int64" && root.function.method->name == "Max");
    CHECK(!entry.second->conversion() && entry.second->conversion_constraint() >> 24 == 27);
    CHECK(root.slots.result == 10 && root.slots.parameters == Bytes({10, 10}));
    const auto caller = std::find_if(plan.methods.begin(), plan.methods.end(), [](const auto& kv) {
        return kv.second.method->name == "Higher";
    });
    CHECK(caller != plan.methods.end());
    const auto& fn = caller->second;
    const auto site = std::find_if(fn.code.begin(), fn.code.end(), [=](const Instruction& ins) {
        return ins.op == 0x28 && ins.operand == key;
    });
    CHECK(site != fn.code.end() && site->constraint == entry.second->conversion_constraint());
    const auto pos = static_cast<size_t>(site - fn.code.begin());
    const auto alias = std::find_if(closed.linked_calls.begin(), closed.linked_calls.end(), [&](const auto& edge) {
        return closed.calls.at(edge.first).method == plan.calls.at(key).method &&
               edge.second->root().function.method == root.function.method;
    });
    CHECK(alias != closed.linked_calls.end());
    Module module(*plan.image);
    verify(module, plan, fn);
    unsigned rejected = 0;
    const auto reject = [&](auto mutate) {
        auto copy = plan;
        auto& function = copy.methods.at(caller->first);
        mutate(copy, function);
        try {
            verify(module, copy, function);
        } catch (const ir::Error& err) {
            CHECK(err.status == 3 && err.token == fn.method->token);
            ++rejected;
            return;
        }
        CHECK(false);
    };
    reject([&](Plan& p, Function&) { p.linked_calls.at(key).reset(); });
    reject([&](Plan& p, Function&) { p.linked_calls.at(key) = alias->second; });
    reject([&](Plan& p, Function&) { p.dependencies = ctx.compile(other, "Before").dependencies; });
    reject([&](Plan& p, Function&) { p.calls.at(key).builtin = Builtin::GenericNumber; });
    reject([&](Plan& p, Function&) { ++p.calls.at(key).method; });
    reject([&](Plan& p, Function&) { p.calls.at(key).signature.result = Type{Kind::I32}; });
    reject([&](Plan& p, Function&) { p.calls.at(key).signature.parameters[1] = Type{Kind::I32}; });
    reject([&](Plan&, Function& f) { ++f.code.at(pos).constraint; });
    reject([&](Plan&, Function& f) { f.code.at(pos).constraint = 0; });
    reject([&](Plan&, Function& f) { ++f.code.at(pos).il; });
    reject([&](Plan&, Function& f) { f.method_arguments.at(0) = Type{Kind::I64, 11}; });
    reject([&](Plan&, Function& f) { f.method_arguments.at(0) = Type{Kind::F64}; });
    reject([&](Plan& p, Function&) { p.linked_calls.erase(key); });
    CHECK(rejected == 13);
    std::printf("PASS distinct callers and widths, repeated sites, rejected=%u\n", rejected);
}

void wide_limits(const Context& ctx) {
    const auto method = ctx.method("Before");
    const int32_t x = 1;
    const auto invoke = [&](uint32_t depth, uint64_t fuel) {
        int32_t value = guard;
        interp::Options options;
        options.budget = fuel;
        options.max_depth = depth;
        const auto status = host::invoke(ctx.id, method, &x, 1, &value, options);
        CHECK(status == 7 || !status);
        CHECK(value == (status ? guard : 37));
        return status;
    };
    CHECK(invoke(3, 128) == 7);
    CHECK(!invoke(4, 128));
    uint64_t budget = 1;
    while (budget < 128 && invoke(4, budget) == 7) ++budget;
    CHECK(budget > 1 && budget < 128 && invoke(4, budget - 1) == 7 && !invoke(4, budget));
    const auto fault = ctx.method("Fault");
    ctx.run(fault, 1, 6, 0);
    CHECK(diagnostic().find("System.OverflowException") != std::string::npos);
    const int32_t inputs[]{0, 1, -1};
    int32_t results[]{guard, guard, guard};
    CHECK(novaclr_invoke_i32_batch(ctx.id, fault, inputs, 1, 3, results) == 6);
    CHECK(results[0] == guard && results[1] == guard && results[2] == guard);
    CHECK(diagnostic().find("row=1") != std::string::npos);
    ctx.run(fault, -1, 0, INT32_MAX - 1);
    ctx.run(ctx.method("Caught"), 1, 0, 16);
    std::printf("PASS typed depth=4 steps=%llu callback, exception and rollback\n",
                static_cast<unsigned long long>(budget));
}

void wide_self(const Bytes& client, const Bytes& facade, const Bytes& core) {
    // All the type arguments close to Int64 in SameSlots and SameOwner.
    // A forged !!0 must not replace !!1 or !0 despite that coincidence.
    const auto image = metadata::parse_image(client.data(), client.size());
    const auto constraint = [&](const char* name) -> size_t {
        for (const auto& method : image.methods) {
            if (method.name != name) continue;
            const auto base = method.il_offset;
            CHECK(method.il_size >= 13 && client.at(base + 2) == 0xfe && client.at(base + 3) == 0x16 &&
                  client.at(base + 7) == 0x1b && client.at(base + 8) == 0x28);
            return base + 4;
        }
        CHECK(false);
        return 0u;
    };
    const size_t source = constraint("Higher");
    for (bool owner : {false, true}) {
        auto copy = client;
        const size_t target = constraint(owner ? "Choose" : "Second");
        std::copy_n(client.data() + source, 4, copy.data() + target);
        CHECK(copy != client);
        Context ctx(copy);
        ctx.load(facade);
        ctx.load(core);
        ctx.run(ctx.method(owner ? "SameOwner" : "SameSlots"), 1, 5, 0);
        ctx.run(ctx.method("Before"), 1, 0, 37);
    }
    std::puts("PASS same-type substituted method slot and owner variable refused");
}

void wide_physical(const Bytes& client, const Bytes& facade, const Bytes& original) {
    const auto image = metadata::parse_image(original.data(), original.size());
    const auto method = [&](const char* type, const char* name) -> const metadata::Method& {
        const metadata::Method* found = nullptr;
        for (const auto& candidate : image.methods) {
            if (candidate.type != type || candidate.name != name) continue;
            CHECK(!found);
            found = &candidate;
        }
        CHECK(found);
        return *found;
    };
    const auto& max = method("System.Int64", "Max");
    const auto& min = method("System.Int64", "Min");
    const auto& sign = method("System.Int64", "Sign");
    const auto& leaf = method("System.UInt32", "Sign");
    const metadata::PeView pe(original);
    const metadata::Tables table(pe);
    const auto mapping = [&](const metadata::Method& target) {
        uint32_t found = 0;
        for (uint32_t row = 1; row <= table.count(25); ++row) {
            if (table.get(25, row, 1) != ((target.token & 0xffffffu) << 1)) continue;
            CHECK(!found && (table.get(25, row, 2) & 1u));
            found = row;
        }
        CHECK(found);
        return found;
    };
    const auto max_row = mapping(max), min_row = mapping(min), sign_row = mapping(sign);
    const auto width = table.offset(25, max_row, 2) - table.offset(25, max_row, 1);
    CHECK(width == 2 || width == 4);
    CHECK(max.il_size == min.il_size && original[max.il_offset + 2] == 0x28 &&
          original[min.il_offset + 2] == 0x28 && original[leaf.il_offset] == 0x02);
    for (int change = 0; change < 2; ++change) {
        auto copy = original;
        if (change) {
            const auto a = table.offset(25, max_row, 1), b = table.offset(25, min_row, 1);
            for (size_t i = 0; i < width; ++i) std::swap(copy[a + i], copy[b + i]);
        } else {
            for (size_t i = 3; i < 7; ++i) std::swap(copy[max.il_offset + i], copy[min.il_offset + i]);
        }
        Context ctx(client);
        ctx.load(facade);
        ctx.load(copy);
        ctx.run(ctx.method("Before"), 1, 0, 2);
        ctx.run(ctx.method("Unsigned"), 0, 0, -2147483625);
    }
    {
        auto copy = original;
        copy[leaf.il_offset] = 0x17; // ldc.i4.1 replaces ldarg.0 only in UInt32.Sign.
        Context ctx(client);
        ctx.load(copy);
        ctx.load(facade);
        ctx.run(ctx.method("Caught"), 0, 0, 5);
        ctx.run(ctx.method("Unsigned"), 0, 0, -2147483608);
        ctx.run(ctx.method("Signed"), 0, 0, 0);
    }
    for (uint32_t column : {1u, 2u}) {
        auto copy = original;
        const auto target = table.offset(25, column == 1 ? max_row : min_row, column);
        const auto source = table.offset(25, column == 1 ? sign_row : max_row, column);
        std::copy_n(original.data() + source, width, copy.data() + target);
        Context ctx(client);
        ctx.load(copy);
        ctx.load(facade);
        ctx.run(ctx.method("Before"), 1, 3, 0);
        ctx.run(ctx.method("Unsigned"), 0, 0, -2147483625);
    }
    std::puts("PASS alternate MethodImpl and IL consumed, callback affected, wrong and duplicate slots refused");
}

void wide_order(const Bytes& client, const Bytes& facade, const Bytes& core) {
    for (int order = 0; order < 2; ++order) {
        Context ctx(client);
        const auto handle = ctx.method("Before");
        ctx.run(handle, 1, 5, 0);
        const auto& first = order ? facade : core;
        ctx.load(first);
        ctx.run(handle, 1, 5, 0);
        ctx.load(order ? core : facade);
        ctx.run(handle, 1, 0, 37);
        CHECK(handle == ctx.method("Before"));
        if (!order) {
            wide_scopes(ctx);
            wide_limits(ctx);
        }
        ctx.load(first);
        ctx.run(handle, 1, 5, 0);
        CHECK(handle == ctx.method("Before"));
    }
    std::puts("PASS load order, partial, duplicate and cached identity");
    wide_self(client, facade, core);
    wide_physical(client, facade, core);
}
