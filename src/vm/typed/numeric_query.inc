// Included inside Execution. The deferred projection retains its source and
// delegate, not a snapshot. Enumeration reuses the checked Int32 iterator.
struct NumericProjection {
    Value source;
    Value selector;
    std::shared_ptr<SequenceProjection> projection{};
};
std::vector<NumericProjection> numeric_projections_;

static Value present_numeric(Value scalar) {
    // Both words of a Double or Int64 are payload. A distinct flag keeps
    // every signed zero and NaN bit pattern representable. UInt32 uses the
    // same flag even though its constructor takes an I32 stack value.
    scalar.kind = Kind::NullableNumeric;
    scalar.index = 1;
    return scalar;
}

static Value optional_number(Value scalar) {
    if (scalar.kind != Kind::I32) return present_numeric(scalar);
    scalar.kind = Kind::NullableInt;
    scalar.high = 1;
    return scalar;
}

Value numeric_nullable(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    const auto op = static_cast<NullableOp>(call.id);
    // Normalize at the narrow argument boundary, before storing or returning
    // the stack representation. Preserve the exact box tag via call.owner.
    const auto argument = [&]() {
        auto scalar = args.at(0);
        const auto tag = call.owner.token;
        if (tag >= 3 && tag <= 7) {
            const auto mask = tag == 4 || tag == 5 ? 0xffu : 0xffffu;
            const auto sign = (mask + 1u) >> 1;
            scalar.bits &= mask;
            if ((tag == 4 || tag == 6) && (scalar.bits & sign)) scalar.bits |= ~mask;
        }
        return scalar;
    };
    if (op == NullableOp::Ctor) {
        const auto value = present_numeric(argument());
        if (receiver.kind == Kind::NullableNumericAddress) slot(receiver, site) = value;
        return value;
    }
    auto value = slot(receiver, site);
    if (value.kind != Kind::NullableNumeric) site.error(3, "invalid numeric optional receiver");
    if (op == NullableOp::HasValue) return Value::number(value.index != 0);
    if (!value.index) {
        if (op == NullableOp::Value) site.error(6, "System.InvalidOperationException");
        if (op == NullableOp::DefaultFallback) return argument();
        return {0, call.signature.result.kind};
    }
    value.kind = call.signature.result.kind;
    value.index = 0;
    return value;
}

Value query_numeric(const Call& call, LinqOp op, const std::vector<Value>& args, Location site) {
    if (!args.at(0).bits) null_serialization_argument("source", site);
    if (args.size() == 2 && !args[1].bits) null_serialization_argument("selector", site);
    if (op == LinqOp::NumericSelect) {
        if (numeric_projections_.size() >= 65536) site.error(7, "numeric projection limit");
        numeric_projections_.push_back({args[0], args.at(1)});
        return {static_cast<uint32_t>(numeric_projections_.size()), Kind::QueryNumbers};
    }
    const auto projection = args.size() == 2 ? NumericProjection{args[0], args[1]}
        : numeric_projections_.at(args[0].bits - 1);
    const auto tag = call.owner.token & ~numeric_query::parallel;
    const bool optional = (tag & numeric_query::optional) != 0;
    const auto scalar = numeric_query::scalar_type(tag & ~numeric_query::optional);
    const bool average = op == LinqOp::NumericAverage;
    const bool minimum = op == LinqOp::NumericMin;
    const bool reduce = minimum || op == LinqOp::NumericMax;
    int64_t total = 0;
    double floating = 0;
    uint32_t count = 0;
    Value answer{0, scalar.kind};
    try {
        const auto query = sequence_query(projection.source, site);
        query.for_each([&](int32_t item) {
            if (!remaining_) site.error(7, "numeric sequence budget");
            --remaining_;
            auto value = invoke_delegate(projection.selector, {Value::number(item)}, site);
            if (value.kind != numeric_query::value_type(tag).kind) site.error(3, "numeric selector result");
            if (optional) {
                if (scalar.kind == Kind::I32) {
                    if (!value.high) return true;
                    value.high = 0;
                } else {
                    if (!value.index) return true;
                    value.index = 0;
                }
                value.kind = scalar.kind;
            }
            if (count == UINT32_MAX) site.error(7, "numeric element limit");
            ++count;
            if (scalar.kind == Kind::Decimal) {
                if (!reduce) answer = Value::from(decimals_.sum_pair(answer.bits, value.bits));
                else if (count == 1 || (minimum ? decimals_.compare_pair(value.bits, answer.bits) < 0
                                                : decimals_.compare_pair(value.bits, answer.bits) > 0))
                    answer = value;
            } else if (scalar.kind == Kind::F32 || scalar.kind == Kind::F64) {
                double element;
                if (scalar.kind == Kind::F32) {
                    float narrow;
                    std::memcpy(&narrow, &value.bits, sizeof(narrow));
                    element = narrow;
                } else {
                    const auto bits = value.numeric().bits;
                    std::memcpy(&element, &bits, sizeof(element));
                }
                // Single sums and averages accumulate in Double. For extrema,
                // retain the original words (zero sign and NaN payload).
                if (!reduce) floating += element;
                else if (count == 1 || (minimum ? element < floating || std::isnan(element)
                                                : element > floating || std::isnan(floating))) {
                    answer = value;
                    floating = element;
                }
                if (minimum && std::isnan(element)) return false;
            } else {
                int64_t element = value.integer();
                if (scalar.kind == Kind::I64) {
                    const auto bits = value.numeric().bits;
                    std::memcpy(&element, &bits, sizeof(element));
                }
                if (reduce) {
                    if (count == 1 || (minimum ? element < total : element > total)) {
                        total = element;
                        answer = value;
                    }
                } else {
                    if ((element > 0 && total > INT64_MAX - element) ||
                        (element < 0 && total < INT64_MIN - element)) site.error(6, "System.OverflowException");
                    total += element;
                    if (!average && scalar.kind == Kind::I32 && (total < INT32_MIN || total > INT32_MAX))
                        site.error(6, "System.OverflowException");
                }
            }
            return true;
        });
    } catch (const linq::QueryError& error) {
        site.error(6, error.type);
    }
    if (!count && op != LinqOp::NumericSum) {
        if (optional) return {0, call.signature.result.kind};
        site.error(6, "System.InvalidOperationException");
    }
    if (!reduce) {
        if (scalar.kind == Kind::Decimal) {
            if (average) answer = Value::from(decimals_.mean(answer.bits, count));
        } else if (average || scalar.kind == Kind::F32 || scalar.kind == Kind::F64) {
            if (scalar.kind == Kind::I64 || scalar.kind == Kind::I32) floating = static_cast<double>(total);
            if (average) floating /= count;
            if (scalar.kind == Kind::F32) {
                const float narrow = static_cast<float>(floating);
                std::memcpy(&answer.bits, &narrow, sizeof(narrow));
            } else {
                uint64_t bits;
                std::memcpy(&bits, &floating, sizeof(bits));
                answer = Value::from({Kind::F64, bits});
            }
        } else {
            answer = Value::from({scalar.kind, static_cast<uint64_t>(total)});
        }
    }
    return optional ? optional_number(answer) : answer;
}
