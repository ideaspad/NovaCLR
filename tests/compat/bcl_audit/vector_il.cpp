// Windows x64 AVX2 experiment, never selected by the public ABI.
// The pinned DLL supplies the loop, lane reduction and exception branches.
// Reads use a bounded span or an instrumented test source.
#include "vm/typed/local_method_spec.h"
#include "vm/typed/list_value.h"
#include "vm/typed/span_bind.h"
#include "checked_i32.h"
#include "create_i32.h"
#include "try_span_il.h"

#include <immintrin.h>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
namespace typed = vm::typed;
using Bytes = std::vector<uint8_t>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

metadata::Image image(const char* path, const std::string& expected) {
    std::ifstream file(path, std::ios::binary);
    check(bool(file), "missing input");
    const Bytes bytes{std::istreambuf_iterator<char>(file), {}};
    auto result = metadata::parse_image(bytes.data(), bytes.size());
    std::string digest;
    constexpr char hex[] = "0123456789abcdef";
    for (const auto b : result.sha256) {
        digest += hex[b >> 4];
        digest += hex[b & 15];
    }
    check(digest == expected, "unrecognized implementation image");
    return result;
}

typed::Function decoded(const typed::Module& module, const metadata::Method& method) {
    typed::Function fn;
    fn.method = &method;
    fn.origin = &module.image;
    typed::decode(module, fn);
    typed::decode_handlers(module, fn);
    return fn;
}

// Resolve each local call from the pinned wrapper. Source identities in this
// diagnostic are simulated, the values themselves come from the input buffer.
const metadata::Method& vector_method(const typed::Module& module) {
    const auto& wrapper = module.image.methods.at(0x10c);
    const auto nested = [&](const metadata::Method& caller, uint32_t il, size_t argc,
                            const typed::LinkedArguments& scope) {
        const auto fn = decoded(module, caller);
        for (const auto& ins : fn.code) {
            if (ins.il != il) continue;
            check(ins.op == 0x28, "expected MethodSpec call");
            auto result = typed::local_i4_spec(module, caller, ins.operand, scope);
            check(result.arguments.method.size() == argc, "unexpected generic arity");
            return result;
        }
        throw std::runtime_error("missing call site");
    };
    const auto outer = nested(wrapper, 1, 2, {});
    const auto try_span = nested(*outer.method, 0xd, 1, outer.arguments);
    check(try_span.method->token == 0x06000062, "wrong TryGetSpan target");
    const auto span = nested(*outer.method, 0x15, 2, outer.arguments);
    const auto vector = nested(*span.method, 0x99, 1, span.arguments);
    check(outer.method->token == 0x06000112 && span.method->token == 0x06000113 &&
          vector.method->token == 0x06000114 && vector.method->local_count == 13 &&
          vector.method->parameter_count == 1 && vector.method->il_size == 0x213, "wrong closed target");
    return *vector.method;
}

enum class Kind { Empty, Span, SpanAddress, Address, Local, Native, Int32, Vector, Handle, Type, Box, Source, Cursor };
enum class Entry { Vector, AcceleratedSpan, PortableSpan, Wrapper, Enumerable };
struct EnumeratorRequired {};

// Adapter for the test IEnumerable in SumEnumerator.cs. The pinned System.Linq
// IL owns the loop, checked addition, leave and cleanup.
struct Cursor {
    uint32_t opens = 0, moves = 0, reads = 0, closes = 0;
};

struct Slot {
    Kind kind = Kind::Empty;
    uint64_t bits = 0;
    std::array<int32_t, 8> lanes{};

    Slot() = default;
    Slot(Kind k, uint64_t value = 0) : kind(k), bits(value) {}
    explicit Slot(const __m256i& value) : kind(Kind::Vector) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(lanes.data()), value);
    }
};

struct Overflow {
    uint32_t offset;
};

class Probe {
    const typed::Function body_;
    const typed::Function span_;
    const typed::Function wrapper_;
    const typed::Function enumerable_;
    const typed::Function overflow_;
    const audit::CheckedI32 integers_;
    const audit::CreateI32 conversion_;
    const audit::TrySpanI32 try_span_;

public:
    explicit Probe(const typed::Module& module, const metadata::Image& core)
        : body_(decoded(module, vector_method(module))),
          span_(decoded(module, module.image.methods.at(0x112))),
          wrapper_(decoded(module, module.image.methods.at(0x10c))),
          enumerable_(decoded(module, module.image.methods.at(0x111))),
          overflow_(decoded(module, module.image.methods.at(0x55c))), integers_(core),
          conversion_(core), try_span_(module) {
        const auto& cleanup = enumerable_.handlers.at(0);
        check(enumerable_.handlers.size() == 1 && !cleanup.catch_type && !cleanup.fault &&
              cleanup.filter == UINT32_MAX && enumerable_.code.at(cleanup.begin).il == 0x2e &&
              cleanup.end == cleanup.handler && enumerable_.code.at(cleanup.handler).il == 0x5a &&
              enumerable_.code.at(cleanup.handler_end).il == 0x64, "invalid enumerator finally");
        check(overflow_.code.size() == 2 && overflow_.code[0].op == 0x73 &&
              overflow_.code[0].operand == 0x0a00065b && overflow_.code[1].op == 0x7a,
              "unexpected ThrowHelper implementation");
    }

    // Intrinsic operands belong only to the SHA-256-locked System.Linq module.
    // See sum_il.py for the matching TypeSpec, MemberRef and MethodSpec signatures.
    int32_t run(const std::vector<int32_t>& input, uint32_t& budget, uint32_t& loads, Entry entry,
                int source = 0, bool portable = false, const typed::SpanView* view = nullptr,
                Cursor* cursor = nullptr) const {
        const bool vector = entry == Entry::Vector;
        const bool object = entry == Entry::Enumerable || entry == Entry::Wrapper;
        const auto& fn = vector ? body_ : entry == Entry::Wrapper ? wrapper_ :
                         entry == Entry::Enumerable ? enumerable_ : span_;
        check((!vector || input.size() >= 4 * lanes) && input.size() <= 65536, "vector entry precondition");
        std::array<Slot, 13> locals{};
        // The enumerable frame owns the list. The borrowed view is consumed
        // synchronously before returning from this frame or propagating a fault.
        typed::IntLists lists;
        typed::SpanView borrowed;
        const auto read = [&](uint64_t index) {
            check(index < input.size(), "span index outside input");
            return view ? view->get(static_cast<uint32_t>(index)) : input.at(index);
        };
        std::vector<Slot> stack;
        const auto pop = [&](Kind kind) {
            check(!stack.empty() && stack.back().kind == kind, "unexpected evaluation stack");
            const auto result = stack.back();
            stack.pop_back();
            return result;
        };
        const auto number = [&](int32_t n) {
            stack.push_back({Kind::Int32, static_cast<uint32_t>(n)});
        };
        const auto i4 = [&]() { return static_cast<int32_t>(pop(Kind::Int32).bits); };
        const auto vec = [&]() {
            const auto local = pop(Kind::Vector);
            return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(local.lanes.data()));
        };
        const auto push_vector = [&](const __m256i& data) { stack.emplace_back(data); };
        const auto step = [&]() {
            if (!budget) throw std::length_error("instruction budget");
            --budget;
        };
        uint32_t pc = 0;
        uint32_t resume = 0, failure = 0;
        const auto enter_cleanup = [&]() {
            const auto& clause = fn.handlers.at(0);
            check(cursor && pc > clause.begin && pc <= clause.end && stack.empty(), "invalid finally edge");
            pc = clause.handler;
        };
        for (;;) {
            step();
            const auto& ins = fn.code.at(pc++);
            const auto op = ins.op;
            const auto operand = ins.operand;
            check(stack.size() <= fn.method->max_stack, "invalid stack depth");
            // An unrecognized source must reach the real enumerator fallback.
            if (entry == Entry::Enumerable && ins.il == 0x1b) {
                check(stack.empty() && !loads, "invalid fallback");
                if (!cursor) throw EnumeratorRequired{};
            }
            if (op == 0x02) stack.push_back({object ? Kind::Source : Kind::Span});
            else if (op == 0x0f) stack.push_back({Kind::SpanAddress});
            else if (op == 0x12) stack.push_back({Kind::Local, operand});
            else if ((op >= 6 && op <= 9) || op == 0x11) {
                check(locals.at(operand).kind != Kind::Empty, "uninitialized local");
                stack.push_back(locals.at(operand));
            } else if ((op >= 10 && op <= 13) || op == 0x13) {
                check(!stack.empty(), "missing local value");
                locals.at(operand) = stack.back();
                stack.pop_back();
            } else if (op >= 0x16 && op <= 0x1e) {
                number(static_cast<int32_t>(operand));
            } else if (op == 0xd0) {
                // Both !!0 and !!1 are closed over Int32 by local_i4_spec.
                check(operand == 0x1b00000e || operand == 0x1b000021 ||
                      operand == 0x01000041 || operand == 0x01000043, "unknown type handle");
                stack.push_back({Kind::Handle, operand == 0x01000043 ? 10u : 8u});
            } else if (op == 0x8c) {
                check(operand == 0x01000041, "expected Int32 box");
                stack.push_back({Kind::Box, pop(Kind::Int32).bits});
            } else if (op == 0xa5) {
                check(operand == 0x1b000021, "expected !!1 unbox");
                stack.push_back({Kind::Int32, pop(Kind::Box).bits});
            } else if (op == 0xd3) {
                stack.push_back({Kind::Native, static_cast<uint64_t>(static_cast<int64_t>(i4()))});
            } else if (op >= 0x58 && op <= 0x5a) {
                check(stack.size() >= 2, "missing arithmetic operands");
                const auto right = stack.back().kind;
                const auto left = stack[stack.size() - 2].kind;
                const auto integer = [](Kind type) { return type == Kind::Native || type == Kind::Int32; };
                check(integer(left) && integer(right), "invalid arithmetic operands");
                // CLI native-int arithmetic widens a mixed I4 operand by sign extension.
                const auto k = left == right ? left : Kind::Native;
                const auto fetch = [&](Kind type) {
                    const auto bits = pop(type).bits;
                    return type == k ? bits :
                        static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(bits)));
                };
                const auto b = fetch(right);
                const auto a = fetch(left);
                const auto value = op == 0x58 ? a + b : op == 0x59 ? a - b : a * b;
                stack.push_back({k, k == Kind::Int32 ? static_cast<uint32_t>(value) : value});
            } else if (op == 0x71) {
                check(operand == 0x1b00000e, "expected !!0 element");
                number(read(pop(Kind::Address).bits));
            } else if (op == 0x2b) pc = ins.target;
            else if (op == 0x2d) {
                if (!stack.empty() && stack.back().kind == Kind::Int32) {
                    if (i4()) pc = ins.target;
                } else {
                    pop(Kind::Source);
                    if (source) pc = ins.target;
                }
            }
            else if (op == 0x2c || op == 0x39) {
                if (!stack.empty() && stack.back().kind == Kind::Cursor) {
                    check(cursor && cursor->opens == 1, "missing cursor");
                    pop(Kind::Cursor);
                } else if (!i4()) pc = ins.target;
            } else if (op == 0xde) {
                resume = ins.target;
                enter_cleanup();
            } else if (op == 0xdc) {
                check(cursor && cursor->closes == 1 && stack.empty(), "invalid endfinally");
                if (failure) throw Overflow{failure};
                check(resume == fn.handlers.at(0).handler_end, "invalid leave target");
                pc = resume;
            } else if (op == 0x6f) {
                check(entry == Entry::Enumerable && cursor && !cursor->closes, "invalid cursor receiver");
                if (operand == 0x0a000043) {
                    pop(Kind::Source);
                    check(!cursor->opens, "duplicate GetEnumerator");
                    ++cursor->opens;
                    stack.push_back({Kind::Cursor});
                } else {
                    pop(Kind::Cursor);
                    if (operand == 0x0a000026) {
                        number(++cursor->moves <= input.size());
                    } else if (operand == 0x0a000044) {
                        number(input.at(cursor->moves - 1));
                        ++cursor->reads;
                    } else {
                        check(operand == 0x0a000027, "unknown cursor method");
                        ++cursor->closes;
                    }
                }
            } else if (op == 0x31) {
                const auto right = i4();
                if (i4() <= right) pc = ins.target;
            } else if (op == 0x32) {
                const auto right = i4();
                if (i4() < right) pc = ins.target;
            } else if (op == 0x34 || op == 0x37 || op == 0x44) {
                const auto right = pop(Kind::Native).bits;
                const auto left = pop(Kind::Native).bits;
                if (op == 0x34 ? left >= right : left < right) pc = ins.target;
            } else if (op == 0x2a) {
                check(stack.size() == 1, "invalid return stack");
                return i4();
            } else if (op == 0x28) {
                const bool constrained = operand == 0x0a00015c || operand == 0x0a0000e0 ||
                                         operand == 0x0a000162;
                const bool accumulator = operand == 0x0a0000f5 || operand == 0x2b000013 || operand == 0x0a00005f;
                check(ins.constraint == (constrained ? 0x1b00000eu : accumulator ? 0x1b000021u : 0u),
                      "wrong constrained receiver");
                switch (operand) {
                case 0x2b0000ce:
                    check(entry == Entry::Wrapper && ins.il == 1, "unexpected enumerable call");
                    pop(Kind::Source);
                    number(run(input, budget, loads, Entry::Enumerable, source, portable, nullptr, cursor));
                    break;
                case 0x2b000009: {
                    check(entry == Entry::Enumerable && pop(Kind::Local).bits == 0, "wrong out span");
                    pop(Kind::Source);
                    // Reserve the nested interpreter's bounded instruction allowance.
                    if (budget < 64) throw std::length_error("TryGetSpan budget");
                    budget -= 64;
                    const bool success = try_span_.accept(source, [&] {
                        check(source == 2 && !borrowed.get, "unexpected list conversion");
                        const auto id = static_cast<uint32_t>(lists.materialize(input, true).bits);
                        borrowed = lists.read_span(id, 0, lists.length(id));
                        // Read-only views install a throwing setter, not a null callback.
                        check(borrowed.length == input.size() && borrowed.get &&
                              borrowed.element_size == sizeof(int32_t), "list view mismatch");
                    }, 64);
                    check(bool(borrowed.get) == (source == 2), "missing list conversion");
                    locals[0] = Slot(success ? Kind::Span : Kind::Empty);
                    number(success);
                    break;
                }
                case 0x2b000010:
                    check(entry == Entry::Enumerable && ins.il == 0x15, "unexpected span call");
                    pop(Kind::Span);
                    number(run(input, budget, loads, portable ? Entry::PortableSpan : Entry::AcceleratedSpan,
                               0, false, borrowed.get ? &borrowed : nullptr));
                    break;
                case 0x2b000013:
                    if (budget < audit::CreateI32::steps) throw std::length_error("conversion budget");
                    budget -= audit::CreateI32::steps;
                    number(conversion_.convert(i4()));
                    break;
                case 0x0a000040: {
                    const auto index = i4();
                    check(locals.at(pop(Kind::Local).bits).kind == Kind::Span &&
                          index >= 0 && static_cast<size_t>(index) < input.size(), "span index");
                    stack.push_back({Kind::Address, static_cast<uint32_t>(index)});
                    break;
                }
                case 0x0a000003:
                    stack.push_back({Kind::Type, pop(Kind::Handle).bits});
                    break;
                case 0x0a0000a8: {
                    const auto right = pop(Kind::Type).bits;
                    number(pop(Kind::Type).bits == right);
                    break;
                }
                case 0x0a00011d: number(1); break; // Vector<Int32>.IsSupported
                case 0x0a000051: number(entry == Entry::AcceleratedSpan); break;
                case 0x2b0000d5: // Unsafe.BitCast<ReadOnlySpan<int>, ReadOnlySpan<int>>
                    check(!vector && stack.size() == 1 && stack.back().kind == Kind::Span,
                          "invalid span cast");
                    break;
                case 0x2b0000d6:
                    check(!vector && ins.il == 0x99, "unexpected vector call");
                    pop(Kind::Span);
                    number(run(input, budget, loads, Entry::Vector, 0, false, view));
                    break;
                case 0x2b000081: // MemoryMarshal.GetReference<T>
                    pop(Kind::Span);
                    stack.push_back({Kind::Address});
                    break;
                case 0x0a000042: // ReadOnlySpan<T>.Length
                    if (vector || ins.il == 0x39) pop(Kind::SpanAddress);
                    else check(locals.at(pop(Kind::Local).bits).kind == Kind::Span, "invalid span local");
                    number(static_cast<int32_t>(input.size()));
                    break;
                case 0x0a00011e: number(entry == Entry::PortableSpan ? 4 : lanes); break;
                case 0x0a00015b: push_vector(_mm256_setzero_si256()); break;
                case 0x0a00015c: number(integers_.minimum()); break;
                case 0x0a0000f5: case 0x0a0000e0: number(integers_.zero()); break;
                case 0x0a000120: {
                    const auto value = i4();
                    locals.at(pop(Kind::Local).bits) = Slot(_mm256_set1_epi32(value));
                    break;
                }
                case 0x0a000126: {
                    const auto index = i4();
                    const auto& local = locals.at(pop(Kind::Local).bits);
                    check(local.kind == Kind::Vector && index >= 0 && index < lanes, "invalid vector item");
                    number(local.lanes[index]);
                    break;
                }
                case 0x2b0000d7: // Vector.LoadUnsafe<T>
                case 0x2b0000d8: { // Unsafe.Add<T>
                    const auto offset = pop(Kind::Native).bits;
                    const auto start = pop(Kind::Address).bits;
                    check(start <= input.size() && offset < input.size() - start, "invalid element address");
                    const auto index = start + offset;
                    if (operand == 0x2b0000d8) {
                        stack.push_back({Kind::Address, index});
                    } else {
                        check(input.size() - index >= lanes, "short vector read");
                        std::array<int32_t, lanes> buffer{};
                        if (view) {
                            for (size_t lane = 0; lane < buffer.size(); ++lane) buffer[lane] = read(index + lane);
                        }
                        const auto* data = reinterpret_cast<const __m256i*>(view ? buffer.data() : input.data() + index);
                        push_vector(_mm256_loadu_si256(data));
                        ++loads;
                    }
                    break;
                }
                case 0x0a000121: case 0x0a00015e: case 0x0a00015f: case 0x0a000160: case 0x0a000161: {
                    const auto right = vec();
                    const auto left = vec();
                    if (operand == 0x0a000121) push_vector(_mm256_add_epi32(left, right));
                    else if (operand == 0x0a00015e) push_vector(_mm256_xor_si256(left, right));
                    else if (operand == 0x0a00015f) push_vector(_mm256_and_si256(left, right));
                    else if (operand == 0x0a000160) push_vector(_mm256_or_si256(left, right));
                    else {
                        const auto diff = _mm256_xor_si256(left, right);
                        number(!_mm256_testz_si256(diff, diff));
                    }
                    break;
                }
                case 0x0a00005f: case 0x0a000162: {
                    const auto right = i4();
                    const auto left = i4();
                    try {
                        number(integers_.add(left, right));
                    } catch (const std::overflow_error&) {
                        if (!cursor || entry != Entry::Enumerable) throw Overflow{ins.il};
                        failure = ins.il;
                        enter_cleanup();
                    }
                    break;
                }
                case 0x0600055d:
                    // The diagnostic stops at the verified throw-helper edge.
                    // No claim of allocating or unwinding a managed exception here.
                    throw Overflow{ins.il};
                default: throw std::runtime_error("unsupported intrinsic");
                }
            } else throw std::runtime_error("unsupported IL instruction");
        }
    }
private:
    static constexpr int lanes = sizeof(__m256i) / sizeof(int32_t);
};
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3 || argc == 4, "expected System.Linq.dll and System.Private.CoreLib.dll");
    Entry entry = Entry::Vector;
    int source = 0;
    bool portable = false;
    bool enumerate = false;
    if (argc == 4) {
        const std::string mode = argv[3];
        if (mode == "span" || mode == "portable") {
            entry = mode == "span" ? Entry::AcceleratedSpan : Entry::PortableSpan;
        } else {
            if (mode == "array" || mode == "array-soft") source = 1;
            if (mode == "list" || mode == "list-soft") source = 2;
            if (mode == "other") source = 3;
            if (mode == "enumerate") {
                source = 3;
                enumerate = true;
            }
            check(source != 0, "invalid span mode");
            portable = mode == "array-soft" || mode == "list-soft";
            entry = Entry::Wrapper;
        }
    }
    const auto linq = image(argv[1], "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1");
    const auto core = image(argv[2], "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28");
    const typed::Module module(linq);
    const Probe probe(module, core);
    uint32_t n = 0;
    size_t rows = 0;
    while (std::cin >> std::ws && !std::cin.eof()) {
        check(bool(std::cin >> n), "invalid length");
        check((entry != Entry::Vector || n >= 32) && n <= 65536, "invalid vector input size");
        std::vector<int32_t> input(n);
        for (auto& element : input) check(bool(std::cin >> element), "truncated input");
        uint32_t loads = 0;
        if (!rows++) {
            try {
                uint32_t fuel = 1;
                probe.run(input, fuel, loads, entry, source, portable);
                throw std::runtime_error("ignored fuel");
            } catch (const std::length_error&) {
                check(!loads, "budget overrun");
            }
        }
        Cursor cursor;
        try {
            uint32_t fuel = 4000000;
            const auto result = probe.run(input, fuel, loads, entry, source, portable, nullptr,
                                          enumerate ? &cursor : nullptr);
            std::cout << "ok\t" << result;
            if (!enumerate) std::cout << "\t0";
        } catch (const EnumeratorRequired&) {
            std::cout << "enumerator\t-\t27";
        } catch (const Overflow& event) {
            std::cout << "overflow\t-";
            if (enumerate) check(event.offset == 0x44, "unexpected enumerator overflow");
            else std::cout << '\t' << event.offset;
        }
        if (enumerate) {
            check(!loads, "vector read in enumerator");
            std::cout << '\t' << cursor.opens << '\t' << cursor.moves << '\t' << cursor.reads
                      << '\t' << cursor.closes << '\n';
        } else std::cout << '\t' << loads << '\n';
    }
    check(std::cin.eof() && rows, "missing or invalid input");
    return 0;
} catch (const metadata::ParseError& error) {
    std::cerr << error.status << " at " << error.offset << " " << error.reason << '\n';
    return 1;
} catch (const ir::Error& error) {
    std::cerr << error.status << " at " << error.il_offset << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

