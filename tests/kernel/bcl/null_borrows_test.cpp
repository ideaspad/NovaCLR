#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "runtime/host_values.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace novaclr;
using Id = std::uint32_t;
using bcl::net10::Service;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

std::vector<std::uint8_t> read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "Unreadable image");
    return {std::istreambuf_iterator<char>(file), {}};
}

Bytes view(const std::vector<std::uint8_t>& bytes) {
    check(!bytes.empty() && bytes.size() <= UINT32_MAX, "Invalid image");
    return {bytes.data(), static_cast<Id>(bytes.size())};
}

Id review(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    Id remaining = 1u << 24;
    prepare::validate_null_borrows(table, plan, remaining);
    const auto cost = (1u << 24) - remaining;
    check(cost != 0, "Missing validation cost");
    remaining = cost;
    prepare::validate_null_borrows(table, plan, remaining);
    check(!remaining, "Unstable validation cost");
    remaining = cost - 1;
    try {
        prepare::validate_null_borrows(table, plan, remaining);
    } catch (const Failure& failure) {
        check(failure.code == Error::LimitExceeded && !failure.steps, "Wrong limit failure");
        return cost;
    }
    throw std::runtime_error("Borrow validation ignored budget");
}

template<class Change>
void reject(const types::InstantiationTable& table, prepare::CallPlan plan, Change change) {
    change(plan);
    const auto expect = [](auto action) {
        try {
            action();
        } catch (const Failure& failure) {
            check(failure.code == Error::Unsupported && !failure.steps &&
                  std::string_view(failure.reason) == "Unproven null borrow consumer",
                  "Unexpected refusal");
            return;
        }
        throw std::runtime_error("Unverified consumer reached compilation");
    };
    Id remaining = 1u << 24;
    expect([&] { prepare::validate_null_borrows(table, plan, remaining); });
    vm::StaticState state;
    const auto initial = state.retained_bytes();
    expect([&] { (void)runtime::compile_calls(plan, state); });
    check(initial == state.retained_bytes(), "Publication changed storage");
}

void check_guards(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    // A legitimate dereference on the null edge must not make a plan with
    // a different branch than the input assembly acceptable.
    reject(table, plan, [](auto& changed) {
        for (auto& method : changed.methods) {
            const auto& sites = method.checked.sites;
            bool tested = false;
            for (auto& ins : method.checked.instructions) {
                if (ins.op == ir::Op::Managed) {
                    tested = sites.at(ins.y).binding.service == static_cast<Id>(Service::IsNullLocation);
                }
                if (tested && (ins.op == ir::Op::Brtrue || ins.op == ir::Op::Brfalse)) {
                    ins.op = ins.op == ir::Op::Brtrue ? ir::Op::Brfalse : ir::Op::Brtrue;
                    return;
                }
            }
        }
        throw std::runtime_error("Missing null test branch");
    });
    reject(table, plan, [](auto& changed) {
        for (auto& method : changed.methods) {
            auto& code = method.checked.instructions;
            for (Id i = 0; i + 1 < code.size(); ++i) {
                auto& ins = code[i];
                if (ins.op == ir::Op::Brtrue || ins.op == ir::Op::Brfalse) {
                    ins.z = ins.z == i + 1 ? 0 : i + 1;
                    return;
                }
            }
        }
        throw std::runtime_error("Missing conditional target");
    });
    reject(table, plan, [](auto& changed) {
        for (auto& method : changed.methods) {
            for (const auto& site : method.checked.sites) {
                if (site.binding.service == static_cast<Id>(Service::NullLocation)) {
                    changed.entry = method.id;
                    return;
                }
            }
        }
        throw std::runtime_error("Missing null source");
    });
}

void check_access(const types::InstantiationTable& table, const prepare::CallPlan& plan, bool store) {
    const auto access = [store](auto& changed) -> ir::ManagedSite& {
        for (auto& method : changed.methods) {
            if (method.id != changed.entry) continue;
            for (auto& site : method.checked.sites) {
                if (site.op == (store ? ir::ManagedOp::StoreIndirect : ir::ManagedOp::LoadIndirect)) {
                    return site;
                }
            }
        }
        throw std::runtime_error("Missing indirect access");
    };
    reject(table, plan, [&](auto& changed) { access(changed).binding.value.type = 0; });
    reject(table, plan, [&](auto& changed) { access(changed).binding.owner.type = 0; });
    reject(table, plan, [&](auto& changed) { access(changed).binding.unaligned = 1; });
    reject(table, plan, [&](auto& changed) { access(changed).roots.clear(); });
    reject(table, plan, [&](auto& changed) { access(changed).op = ir::ManagedOp::InitObject; });
    reject(table, plan, [&](auto& changed) {
        auto& site = access(changed);
        for (auto& method : changed.methods) {
            if (method.id != changed.entry) continue;
            for (auto& ins : method.checked.instructions) {
                if (ins.il_offset == site.il_offset) {
                    ins.x = site.source = 0;
                    return;
                }
            }
        }
        throw std::runtime_error("Missing consumer instruction");
    });
    if (store) {
        reject(table, plan, [&](auto& changed) {
            auto& site = access(changed);
            site.binding.owner.readonly_byref = true;
            for (auto& root : site.roots) {
                if (root.slot == site.source) root.value.readonly_byref = true;
            }
        });
    }
}

void check_field(const types::InstantiationTable& table, const prepare::CallPlan& plan,
                 std::string_view method) {
    const auto field = [](auto& changed, ir::ManagedOp op) -> ir::ManagedSite& {
        for (auto& candidate : changed.methods) {
            if (candidate.id != changed.entry) continue;
            for (auto& site : candidate.checked.sites) {
                if (site.op == op) return site;
            }
        }
        throw std::runtime_error("Missing field access");
    };
    if (method == "FieldRead") {
        reject(table, plan, [&](auto& changed) {
            // The first store and the final load have identical storage types.
            auto& read = field(changed, ir::ManagedOp::LoadField);
            const auto other = field(changed, ir::ManagedOp::StoreField).binding.symbol;
            check(other != read.binding.symbol, "Expected distinct fields");
            read.binding.symbol = other;
        });
        return;
    }
    reject(table, plan, [&](auto& changed) {
        auto& site = field(changed, ir::ManagedOp::StoreField);
        for (auto& root : site.roots) {
            if (root.slot == site.source) root.value.readonly_byref = true;
        }
    });
    if (method == "FieldObject" || method == "ExternalWrite") {
        reject(table, plan, [&](auto& changed) {
            auto& site = field(changed, ir::ManagedOp::StoreField);
            check(!site.roots.empty() && site.roots.back().slot == site.source + 1, "Missing object root");
            site.roots.pop_back();
        });
    }
}

void check_forward(const types::InstantiationTable& table, const prepare::CallPlan& plan) {
    const auto forwarded = [](auto& changed) -> ir::ManagedSite& {
        for (auto& method : changed.methods) {
            if (method.id != changed.entry) continue;
            for (auto& site : method.checked.sites) {
                const auto& args = site.binding.parameters;
                if (site.op == ir::ManagedOp::Call && !site.binding.service && args.size() == 1 &&
                    args.front().kind == ir::Kind::ByRef) return site;
            }
        }
        throw std::runtime_error("Missing forwarding call");
    };
    reject(table, plan, [&](auto& changed) {
        const auto target = forwarded(changed).binding.symbol;
        auto& methods = changed.methods;
        methods.erase(std::remove_if(methods.begin(), methods.end(),
            [&](const auto& method) { return method.id == target; }), methods.end());
    });
    reject(table, plan, [&](auto& changed) {
        forwarded(changed).binding.parameters.front().type = 0;
    });
    reject(table, plan, [&](auto& changed) {
        forwarded(changed).source = 0;
    });
}

using FieldSite = std::pair<Id, Id>;

FieldSite access_site(const prepare::CallPlan& plan, ir::ManagedOp op) {
    for (const auto& method : plan.methods) {
        for (const auto& site : method.checked.sites) {
            if (site.op == op) return {method.id, site.il_offset};
        }
    }
    throw std::runtime_error("Missing twin field access");
}

void check_address(const types::InstantiationTable& table, const prepare::CallPlan& plan,
                   FieldSite at, bool controlled) {
    const auto site_at = [&](auto& candidate) -> auto& {
        for (auto& method : candidate.methods) {
            if (method.id != at.first) continue;
            for (auto& site : method.checked.sites) {
                if (site.il_offset == at.second) return site;
            }
        }
        throw std::runtime_error("Missing address site");
    };
    const auto& site = site_at(plan);
    const auto& field = table.field(plan.field_references.at(at).id());
    check(site.count == 1 && site.source == site.destination && !site.roots.empty() &&
          site.roots.back().slot == site.source &&
          site.roots.back().value == ir::ValueType{ir::Kind::ByRef, field.owner, controlled} &&
          site.result == ir::ValueType{ir::Kind::ByRef, field.value, controlled},
          "Field address changed receiver or access permission");
    reject(table, plan, [&](auto& p) { p.field_references.erase(at); });
    reject(table, plan, [&](auto& p) { site_at(p).op = ir::ManagedOp::LoadField; });
    reject(table, plan, [&](auto& p) { site_at(p).binding.unaligned = 1; });
    reject(table, plan, [&](auto& p) { site_at(p).binding.value.kind = ir::Kind::Void; });
    reject(table, plan, [&](auto& p) { site_at(p).result.type = field.owner; });
    reject(table, plan, [&](auto& p) { site_at(p).destination = 0; });
    reject(table, plan, [&](auto& p) { site_at(p).roots.pop_back(); });
    reject(table, plan, [&](auto& p) { site_at(p).roots.back().value.type = field.value; });
    reject(table, plan, [&](auto& p) { site_at(p).result.readonly_byref = !controlled; });
    reject(table, plan, [&](auto& p) {
        auto& changed = site_at(p);
        changed.result.readonly_byref = !controlled;
        changed.roots.back().value.readonly_byref = !controlled;
    });
}

void check_transfers(const types::InstantiationTable& table, const prepare::CallPlan& plan, Id count) {
    Id seen = 0;
    for (const auto& [caller, calls] : plan.borrow_calls) {
        for (const auto& [offset, proof] : calls) {
            const auto call = [&](auto& p) -> auto& {
                for (auto& method : p.methods) {
                    if (method.id != caller) continue;
                    for (auto& site : method.checked.sites) {
                        if (site.il_offset == offset) return site;
                    }
                }
                throw std::runtime_error("Missing return call");
            };
            check(call(plan).binding == proof.binding() && !call(plan).roots.empty() &&
                  !proof.binding().parameters.empty(), "Return no longer targets the reviewed body");
            reject(table, plan, [&](auto& p) { p.borrow_calls.erase(caller); });
            reject(table, plan, [&](auto& p) { p.borrow_calls.at(caller).erase(offset); });
            reject(table, plan, [&](auto& p) { call(p).binding.symbol = caller; });
            reject(table, plan, [&](auto& p) { call(p).binding.parameters.front().type = 0; });
            reject(table, plan, [&](auto& p) { call(p).result.readonly_byref ^= true; });
            reject(table, plan, [&](auto& p) { call(p).roots.pop_back(); });
            reject(table, plan, [&](auto& p) {
                auto& methods = p.methods;
                methods.erase(std::remove_if(methods.begin(), methods.end(),
                    [&](const auto& method) { return method.id == proof.binding().symbol; }), methods.end());
            });
            ++seen;
        }
    }
    check(seen == count, "Unexpected number of direct borrow dependencies");
}

void check_relay_identity(const types::InstantiationTable& table, const prepare::CallPlan& left,
                          const prepare::CallPlan& other, const prepare::CallPlan& right,
                          const prepare::CallPlan& foreign) {
    const auto relay = [&](const auto& plan) -> FieldSite {
        for (const auto& [caller, calls] : plan.borrow_calls) {
            if (table.method(caller).definition.image && calls.size() == 1) {
                return {caller, calls.begin()->first};
            }
        }
        throw std::runtime_error("Missing external relay");
    };
    const auto evidence = [](auto& plan, FieldSite at) -> auto& {
        return plan.borrow_calls.at(at.first).at(at.second);
    };
    const auto at = relay(left);
    const auto& original = evidence(left, at);
    const auto& other_type = evidence(other, relay(other));
    const auto& other_image = evidence(right, relay(right));
    const auto& other_table = evidence(foreign, at);
    const auto& target = table.method(original.binding().symbol);
    const auto& alternate = table.method(other_type.binding().symbol);
    const auto& twin = table.method(other_image.binding().symbol);
    check(target.definition == alternate.definition && target.arguments != alternate.arguments &&
          target.definition.token == twin.definition.token && target.definition.image != twin.definition.image &&
          original.binding() == other_table.binding(), "Missing distinct relay identities");
    for (const auto* replacement : {&other_type, &other_image, &other_table}) {
        // Include both genuine methods so membership alone cannot reject
        // a substituted call in an otherwise complete execution graph.
        reject(table, left, [&](auto& changed) {
            evidence(changed, at) = *replacement;
            for (auto& method : changed.methods) {
                if (method.id != at.first) continue;
                for (auto& site : method.checked.sites) {
                    if (site.il_offset == at.second) site.binding = replacement->binding();
                }
            }
            const auto& source = replacement == &other_type ? other : right;
            if (replacement != &other_table) {
                for (const auto& method : source.methods) {
                    if (method.id == replacement->binding().symbol) changed.methods.push_back(method);
                }
            }
        });
    }
}

void check_twins(const types::InstantiationTable& table, const prepare::CallPlan& left,
                 const prepare::CallPlan& other, const prepare::CallPlan& right,
                 const prepare::CallPlan& foreign, ir::ManagedOp read) {
    const auto key = access_site(left, read);
    const auto& original = left.field_references.at(key);
    const auto& field = table.field(original.id());
    const auto& alternate = other.field_references.at(access_site(other, read));
    const auto& sibling = right.field_references.at(access_site(right, read));
    const auto& instance = table.field(alternate.id());
    const auto& twin = table.field(sibling.id());
    const auto& signed_args = table.type(field.owner).arguments;
    const auto& unsigned_args = table.type(instance.owner).arguments;
    check(field.definition == instance.definition && field.owner != instance.owner &&
          field.value == instance.value && signed_args.size() == 1 && unsigned_args.size() == 1 &&
          table.type(signed_args.front()).element == 8 && table.type(unsigned_args.front()).element == 9,
          "Expected distinct closed owners of one field");
    check(field.definition.image != twin.definition.image && field.definition.token == twin.definition.token &&
          field.value == twin.value, "Expected matching field rows in distinct images");
    const auto token = [&](FieldSite at) {
        const auto def = table.method(at.first).definition;
        const auto code = read == ir::ManagedOp::LoadField ? il::Code::Ldfld : il::Code::Ldflda;
        for (const auto& ins : il::decode(table.scope().image(def.image).body(def.token).il)) {
            if (ins.il_offset == at.second && ins.code == code) return ins.operand;
        }
        throw std::runtime_error("Missing raw field token");
    };
    const auto raw = token(key);
    check((raw >> 24) == 0x0a && (table.scope().image(0).tables().column(raw, 0) & 7) == 4 &&
          raw == token(access_site(other, read)) &&
          original.matches(table, key.first, raw, original.id()), "Expected shared generic MemberRef");
    check(!original.matches(table, key.first, raw, alternate.id()) &&
          !original.matches(table, key.first, raw, sibling.id()), "Field identity was weakened");
    reject(table, left, [&](auto& changed) { changed.field_references.erase(key); });
    const auto replace = [&](const prepare::FieldReference& replacement) {
        reject(table, left, [&](auto& changed) {
            changed.field_references.at(key) = replacement;
            for (auto& method : changed.methods) {
                if (method.id != key.first) continue;
                for (auto& site : method.checked.sites) {
                    if (site.il_offset == key.second) site.binding.symbol = replacement.id();
                }
            }
        });
    };
    // Replace both the operand and its evidence. A sibling field has the
    // same caller, owner and width. Only the original MemberRef distinguishes it.
    const auto& first = left.field_references.at(access_site(left, ir::ManagedOp::StoreField));
    check(first.id() != original.id() && table.field(first.id()).owner == field.owner, "Missing sibling field");
    replace(first);
    replace(alternate);
    replace(sibling);
    const auto& unrelated = foreign.field_references.at(key);
    check(unrelated.id() == original.id(), "Expected equal local IDs in separate tables");
    replace(unrelated);
}

void run_twins(bool reverse) {
    const metadata::CliImage caller(view(read("TwinUse.dll")));
    const metadata::CliImage left_image(view(read("Left.dll")));
    const metadata::CliImage right_image(view(read("Right.dll")));
    const loader::FrameworkInput core(view(read("System.Private.CoreLib.dll")), "win-x64");
    const types::BindingScope scope({&caller, reverse ? &right_image : &left_image,
                                     reverse ? &left_image : &right_image, &core.image()}, {&core});
    types::InstantiationTable table(scope), foreign(scope);
    const auto prepare_entry = [&](auto& instances, const char* name) {
        const auto id = instances.entry({0, caller.resolve_i32("TwinUse", name, "i32(i32)")});
        return prepare::plan_host(instances, id, {});
    };
    const auto a = prepare_entry(table, "Left");
    const auto b = prepare_entry(table, "Unsigned");
    const auto c = prepare_entry(table, "Right");
    const auto d = prepare_entry(table, "Plain");
    check_twins(table, a, b, c, prepare_entry(foreign, "Left"), ir::ManagedOp::LoadField);
    const auto left = prepare_entry(table, "LeftAddress");
    const auto other = prepare_entry(table, "UnsignedAddress");
    const auto right = prepare_entry(table, "RightAddress");
    for (const auto name : {"Unsigned", "Right", "Plain"}) prepare_entry(foreign, name);
    check_twins(table, left, other, right, prepare_entry(foreign, "LeftAddress"), ir::ManagedOp::FieldAddress);
    const auto left_relay = prepare_entry(table, "LeftRelay");
    const auto other_relay = prepare_entry(table, "UnsignedRelay");
    const auto right_relay = prepare_entry(table, "RightRelay");
    for (const auto name : {"UnsignedAddress", "RightAddress"}) prepare_entry(foreign, name);
    check_relay_identity(table, left_relay, other_relay, right_relay, prepare_entry(foreign, "LeftRelay"));
    const auto declaring_image = [&](const auto& plan, ir::ManagedOp op) {
        return table.field(plan.field_references.at(access_site(plan, op)).id()).definition.image;
    };
    check(declaring_image(a, ir::ManagedOp::LoadField) == (reverse ? 2u : 1u) &&
          declaring_image(c, ir::ManagedOp::LoadField) == (reverse ? 1u : 2u) &&
          declaring_image(left, ir::ManagedOp::FieldAddress) == (reverse ? 2u : 1u) &&
          declaring_image(right, ir::ManagedOp::FieldAddress) == (reverse ? 1u : 2u) &&
          declaring_image(left_relay, ir::ManagedOp::FieldAddress) == (reverse ? 2u : 1u) &&
          declaring_image(right_relay, ir::ManagedOp::FieldAddress) == (reverse ? 1u : 2u) &&
          declaring_image(d, ir::ManagedOp::StoreField) == (reverse ? 1u : 2u),
          "Field resolved by load order instead of assembly identity");

    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    std::puts("method,input,result");
    for (const auto* plan : {&a, &b, &c, &d, &left, &other, &right,
                             &left_relay, &other_relay, &right_relay}) {
        review(table, *plan);
        const bool relay = plan == &left_relay || plan == &other_relay || plan == &right_relay;
        if (relay) {
            check_transfers(table, *plan, 3);
            check_address(table, *plan, access_site(*plan, ir::ManagedOp::FieldAddress), false);
        }
        const auto program = runtime::compile_calls(*plan, state);
        const auto name = caller.method(table.method(plan->entry).definition.token).name;
        const bool address = relay || plan == &left || plan == &other || plan == &right;
        for (std::int32_t x : {13, -9, 0}) {
            interp::Execution execution{10000};
            runtime::CallStatus status;
            const runtime::HostValue arg{1, static_cast<Id>(x), {}};
            runtime::HostCall call{&arg, 1};
            std::printf("%.*s,%d,", static_cast<int>(name.size()), name.data(), x);
            try {
                runtime::invoke_values(program, state, call, execution, {}, &status, &services);
                check(call.result.kind == 1 && !call.exception.address, "Ambiguous twin return");
                std::printf("%d\n", static_cast<std::int32_t>(call.result.bits));
            } catch (const Failure& error) {
                if (error.code != Error::ManagedException) throw;
                const auto at = access_site(*plan, address ? ir::ManagedOp::FieldAddress : ir::ManagedOp::LoadField);
                const auto origin = table.method(at.first).definition;
                check(origin.image == (relay ? declaring_image(*plan, ir::ManagedOp::FieldAddress) : 0u) &&
                      error.image_index == origin.image && error.token == origin.token &&
                      error.il_offset == at.second && !call.result.kind && call.exception.address &&
                      heap.type_id(call.exception) == table.core_type("NullReferenceException"),
                      "Wrong field exception or source image");
                std::puts("NullReferenceException");
            }
            check(status.stress_collections && !status.faulted && execution.executed, "Missing twin stress result");
            check(status.collection_calls == (address && !x ? 1u : 0u), "Wrong twin collection count");
        }
    }
}

void run() {
    const metadata::CliImage caller(view(read("Novel.dll")));
    const loader::FrameworkInput core(view(read("System.Private.CoreLib.dll")), "win-x64");
    const loader::FrameworkInput rt(view(read("System.Runtime.dll")), "win-x64");
    const loader::FrameworkInput col(view(read("System.Collections.dll")), "win-x64");
    const types::BindingScope scope({&caller, &core.image(), &rt.image(), &col.image()}, {&core, &rt, &col});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    std::puts("method,input,result");
    for (const std::string_view method : {"Read", "Objects", "Forward", "Second", "Local", "Immediate",
             "BadResult", "WrongBranch", "Stale", "Sink", "Different", "Foreign", "Write", "ReadItem",
             "WriteItem", "DirectWrite", "FieldRead", "FieldWrite", "FieldObject", "FieldCatch",
             "ExternalField", "ExternalWrite", "AddressZero", "AddressNext", "AddressPass", "AddressReturn",
             "AddressLocal", "AddressView", "AddressControlled", "AddressObject", "AddressNested", "AddressOrder",
             "AddressChoice", "AddressReadChoice", "AddressCallee", "AddressRelay", "AddressStable"}) {
        const auto name = method.data();
        const auto entry = table.entry({0, caller.resolve_i32("Unrelated.Exercises", name, "i32(i32)")});
        auto plan = prepare::plan_host(table, entry, {});
        const auto cost = review(table, plan);
        std::reverse(plan.methods.begin(), plan.methods.end());
        const auto reversed = review(table, plan);
        std::reverse(plan.methods.begin(), plan.methods.end());
        if (method == "Read" || method == "Objects" || method == "Forward") check_guards(table, plan);
        if (method == "Forward") check_forward(table, plan);
        if (method == "BadResult" || method == "ReadItem") check_access(table, plan, false);
        if (method == "Write" || method == "WriteItem") check_access(table, plan, true);
        if (method == "FieldRead" || method == "FieldWrite" || method == "FieldObject" || method == "ExternalWrite") {
            check_field(table, plan, method);
        }
        const bool address = method.substr(0, 7) == "Address";
        if (address) {
            Id projections = 0;
            for (const auto& owner : plan.methods) {
                for (const auto& site : owner.checked.sites) {
                    if (site.op != ir::ManagedOp::FieldAddress) continue;
                    check_address(table, plan, {owner.id, site.il_offset}, method == "AddressControlled");
                    ++projections;
                }
            }
            // Nested also addresses Item2 on readback. The increment in
            // AddressOrder takes the address of First after Second succeeds.
            const Id expected = method == "AddressNested" ? 3u : method == "AddressOrder" ? 2u : 1u;
            check(projections == expected, "Unexpected field address count");
            check_transfers(table, plan, method == "AddressCallee" ? 1u : method == "AddressRelay" ? 3u :
                            method == "AddressStable" ? 2u : 0u);
        }
        const auto program = runtime::compile_calls(plan, state);
        for (std::int32_t x : {13, -9, 0}) {
            interp::Execution execution{10000};
            runtime::CallStatus status;
            const runtime::HostValue arg{1, static_cast<Id>(x), {}};
            runtime::HostCall call{&arg, 1};
            try {
                runtime::invoke_values(program, state, call, execution, {}, &status, &services);
                check(call.result.kind == 1 && !call.exception.address, "Ambiguous return");
                if (method == "FieldCatch") {
                    check(status.wrote_heap && call.result.bits == (x ? 100u : 11u),
                          "Field assignment lost or replayed its right-hand side");
                }
                if (method == "AddressOrder") {
                    check(status.wrote_heap == !x && call.result.bits == (x ? 0u : 11u),
                          "Right-hand side ran before the address was available");
                }
                std::printf("%s,%d,%d\n", name, x, static_cast<std::int32_t>(call.result.bits));
            } catch (const Failure& error) {
                if (error.code != Error::ManagedException) throw;
                check(!call.result.kind && !call.result.bits && !call.result.object.address &&
                      call.exception.address && heap.type_id(call.exception) == table.core_type("NullReferenceException"),
                      "Incorrect typed exception or partial output");
                check(error.image_index == 0 && error.steps == execution.executed, "Lost fault origin");
                const bool prior_write = method == "Write" || method == "FieldRead" || method == "AddressPass" ||
                    method == "AddressReturn" || method == "AddressControlled" || method == "AddressLocal" ||
                    method == "AddressReadChoice";
                check(!status.wrote_statics && status.wrote_heap == prior_write,
                      "Missing prior write or spurious failed store");
                const auto expected = address ? il::Code::Ldflda :
                    (method == "FieldRead" || method == "ExternalField") ? il::Code::Ldfld :
                    (method == "FieldWrite" || method == "FieldObject" || method == "ExternalWrite") ? il::Code::Stfld :
                    method == "WriteItem" ? il::Code::StindRef :
                    method == "ReadItem" ? il::Code::LdindRef :
                    (method == "Write" || method == "DirectWrite") ? il::Code::StindI4 : il::Code::LdindI4;
                const auto code = il::decode(caller.body(error.token).il);
                const auto origin = method == "Sink" ? "Use" : method == "AddressView" ? "View" :
                    method == "AddressChoice" ? "FromChoice" : method == "AddressReadChoice" ? "ReadChoice" :
                    method == "AddressCallee" ? "FromCallee" :
                    (method == "AddressReturn" || method == "AddressLocal" || method == "AddressRelay")
                        ? "Project" : method;
                check(caller.method(error.token).name == origin &&
                      std::any_of(code.begin(), code.end(), [&](const auto& ins) {
                          return ins.il_offset == error.il_offset && ins.code == expected;
                      }), "Exception did not originate at the dereference");
                std::printf("%s,%d,NullReferenceException\n", name, x);
                std::fprintf(stderr, "fault,%s,%d,%08x,%08x,%llu\n", name, x, error.token,
                             error.il_offset, execution.executed);
            }
            check(status.stress_collections && !status.faulted && execution.executed, "Missing stress result");
            const bool after_address = address && method != "AddressZero" && method != "AddressNext" &&
                method != "AddressPass" && method != "AddressOrder";
            const auto collections = method == "Read" || method == "ReadItem" || method == "AddressStable" ||
                ((method == "WriteItem" || method == "FieldObject" || method == "ExternalWrite" ||
                  after_address) && !x) ? 1u :
                method == "Objects" ? (x > 0 ? 2u : 1u) : 0u;
            check(status.collection_calls == collections, "Missing or replayed collection");
            std::fprintf(stderr, "%s %d cost=%u reversed=%u stress=%llu collections=%llu\n",
                         name, x, cost, reversed, static_cast<unsigned long long>(status.stress_collections),
                         static_cast<unsigned long long>(status.collection_calls));
        }
    }
}
}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 1) run();
        else run_twins(std::string_view(argv[1]) == "reverse");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "%s token=%08x il=%08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
