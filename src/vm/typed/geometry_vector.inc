Number invoke_vector(const Member& m, uint32_t& receiver, const Number* args,
                     std::vector<Geometry::Components>& pool) {
    using Components = Geometry::Components;
    const auto op = m.name;
    // Operate on raw binary32 bits so masks and NaN payloads survive bitwise calls.
    const size_t width = m.owner - V2 + 2;
    const auto arg = [&](size_t k) {
        Components lanes{};
        if (!m.args[k]) return lanes;
        const auto id = static_cast<uint32_t>(args[k].bits);
        if (m.args[k] < V2) lanes.fill(id);
        else lanes = pool.at(id);
        return lanes;
    };
    const auto read = [](uint32_t bits) {
        float result;
        std::memcpy(&result, &bits, sizeof(result));
        return result;
    };
    const auto raw = [](float f) {
        uint32_t result;
        std::memcpy(&result, &f, sizeof(result));
        return result;
    };
    const auto scalar = [&](float f) { return Number{Kind::F32, raw(f)}; };
    const bool ctor = op == ".ctor";
    const auto a = m.instance && !ctor ? pool.at(receiver) : arg(0);
    const auto b = arg(m.instance && !ctor ? 0 : 1);
    const auto c = arg(2);
    Components out{};
    if (ctor || op == "Create") {
        size_t j = 0;
        for (size_t k = 0; k < 4 && m.args[k]; ++k) {
            const size_t size = m.args[k] >= V2 ? m.args[k] - V2 + 2 : (m.args[1] ? 1 : width);
            const auto source = arg(k);
            for (size_t lane = 0; lane < size; ++lane) out.at(j++) = source[lane];
        }
    } else if (op == "set_Item") {
        if (b[0] >= width) throw GeometryError{"System.ArgumentOutOfRangeException"};
        out = a;
        out[b[0]] = arg(1)[0];
    } else if (op == "get_Item") {
        if (b[0] >= width) throw GeometryError{"System.ArgumentOutOfRangeException"};
        return {Kind::F32, a[b[0]]};
    } else if (op == "Shuffle") {
        // Select raw lanes without normalizing signed zero or NaN payloads.
        for (size_t i = 0; i < width; ++i) {
            const auto index = static_cast<uint8_t>(args[i + 1].bits);
            if (index < width) out[i] = a[index];
        }
    } else if (op == "CreateScalar") {
        out[0] = a[0];
    } else if (op.substr(0, 8) == "get_Unit") {
        out[op.back() == 'W' ? 3 : op.back() - 'X'] = raw(1.f);
    } else if (op.substr(0, 4) == "get_") {
        const uint32_t bits = op == "get_E" ? 0x402df854u : op == "get_Epsilon" ? 1u :
            op == "get_AllBitsSet" ? UINT32_MAX : op == "get_NaN" ? 0xffc00000u :
            op == "get_NegativeInfinity" ? 0xff800000u : op == "get_NegativeZero" ? 0x80000000u :
            op == "get_One" ? raw(1.f) : op == "get_Pi" ? 0x40490fdbu :
            op == "get_PositiveInfinity" ? 0x7f800000u : op == "get_Tau" ? 0x40c90fdbu : 0u;
        std::fill_n(out.begin(), width, bits);
    } else if (op == "Sum" || op == "Length" || op == "LengthSquared" || op == "Normalize" ||
               op == "Distance" || op == "DistanceSquared" || op == "Dot" || op == "Reflect") {
        float parts[4]{};
        for (size_t i = 0; i < width; ++i) {
            float x = read(a[i]);
            const float y = read(b[i]);
            if (op == "Distance" || op == "DistanceSquared") x -= y;
            parts[i] = op == "Sum" ? x : x * (op == "Dot" || op == "Reflect" ? y : x);
        }
        float total = parts[0] + parts[1];
        if (width > 2) total += parts[2] + parts[3];
        if (op == "Reflect") {
            for (size_t i = 0; i < width; ++i) out[i] = raw(read(a[i]) - (2 * total) * read(b[i]));
        } else if (op == "Normalize") {
            for (size_t i = 0; i < width; ++i) out[i] = raw(read(a[i]) / std::sqrt(total));
        } else return scalar(op == "Length" || op == "Distance" ? std::sqrt(total) : total);
    } else if (op == "Cross") {
        if (width == 2) return scalar(read(a[0]) * read(b[1]) - read(a[1]) * read(b[0]));
        for (size_t i = 0; i < 3; ++i) {
            const auto j = (i + 1) % 3, k = (i + 2) % 3;
            out[i] = raw(read(a[j]) * read(b[k]) - read(a[k]) * read(b[j]));
        }
        if (width == 4) out[3] = raw(read(a[3]) * read(b[3]));
    } else {
        uint32_t matches = 0, first = UINT32_MAX, last = UINT32_MAX;
        for (uint32_t i = 0; i < width; ++i) {
            const auto u = a[i], v = b[i], shift = v & 31;
            const auto x = read(u), y = read(v), z = read(c[i]);
            bool test = false;
            if (op == "Abs") out[i] = u & 0x7fffffff;
            else if (op == "Add" || op == "op_Addition") out[i] = raw(x + y);
            else if (op == "Subtract" || op == "op_Subtraction") out[i] = raw(x - y);
            else if (op == "Multiply" || op == "op_Multiply") out[i] = raw(x * y);
            else if (op == "Divide" || op == "op_Division") out[i] = raw(x / y);
            else if (op == "Negate" || op == "op_UnaryNegation") out[i] = u ^ 0x80000000u;
            else if (op == "op_UnaryPlus") out[i] = u;
            else if (op == "BitwiseAnd" || op == "op_BitwiseAnd") out[i] = u & v;
            else if (op == "BitwiseOr" || op == "op_BitwiseOr") out[i] = u | v;
            else if (op == "AndNot") out[i] = u & ~v;
            else if (op == "Xor" || op == "op_ExclusiveOr") out[i] = u ^ v;
            else if (op == "OnesComplement" || op == "op_OnesComplement") out[i] = ~u;
            else if (op == "op_LeftShift") out[i] = u << shift;
            else if (op == "op_RightShift") out[i] = ((u & 0x80000000u) ? ~(~u >> shift) : u >> shift);
            else if (op == "op_UnsignedRightShift") out[i] = u >> shift;
            else if (op == "ConditionalSelect") out[i] = (u & v) | (~u & c[i]);
            else if (op == "CopySign") out[i] = (u & 0x7fffffff) | (v & 0x80000000u);
            else if (op == "DegreesToRadians") out[i] = raw((x * read(0x40490fdb)) / 180.f);
            else if (op == "RadiansToDegrees") out[i] = raw((x * 180.f) / read(0x40490fdb));
            else if (op == "Truncate") out[i] = raw(std::trunc(x));
            else if (op == "Round") {
                // MidpointRounding is a scalar argument broadcast across the lanes.
                switch (v) {
                case 0: out[i] = raw(std::nearbyint(x)); break;
                case 1: out[i] = raw(std::round(x)); break;
                case 2: out[i] = raw(std::trunc(x)); break;
                case 3: out[i] = raw(std::floor(x)); break;
                case 4: out[i] = raw(std::ceil(x)); break;
                default: throw GeometryError{"System.ArgumentException"};
                }
            }
            else if (op == "Cos") out[i] = raw(std::cos(x));
            else if (op == "Sin") out[i] = raw(std::sin(x));
            else if (op == "Exp") out[i] = raw(std::exp(x));
            else if (op == "Log") out[i] = raw(std::log(x));
            else if (op == "Log2") out[i] = raw(std::log2(x));
            else if (op == "Hypot") out[i] = raw(std::hypot(x, y));
            else if (op == "MultiplyAddEstimate") out[i] = raw(x * y + z);
            else if (op == "SquareRoot") out[i] = raw(std::sqrt(x));
            else if (op == "FusedMultiplyAdd") out[i] = raw(std::fma(x, y, z));
            else if (op == "Lerp") out[i] = raw(x * (1.f - z) + y * z);
            else if (op == "Clamp") out[i] = raw(static_cast<float>(extreme(extreme(x, y, true), z, false)));
            else if (op == "ClampNative") out[i] = raw((x > y ? x : y) < z ? (x > y ? x : y) : z);
            else if (op.substr(0, 3) == "Max" || op.substr(0, 3) == "Min") {
                const bool maximum = op[1] == 'a';
                const bool magnitude = op.find("Magnitude") != op.npos;
                const auto left = magnitude ? std::fabs(x) : x, right = magnitude ? std::fabs(y) : y;
                if (op.substr(3) == "Native") out[i] = (maximum ? x > y : x < y) ? u : v;
                else if (std::isnan(x) || std::isnan(y))
                    out[i] = (std::isnan(x) != (op.find("Number") != op.npos)) ? u : v;
                else if (left == right) out[i] = (std::signbit(x) == maximum) ? v : u;
                else out[i] = (left > right) == maximum ? u : v;
            } else {
                if (op == "IsEvenInteger") test = std::isfinite(x) && std::fmod(x, 2.f) == 0;
                else if (op == "IsFinite") test = std::isfinite(x);
                else if (op == "IsInfinity") test = std::isinf(x);
                else if (op == "IsInteger") test = std::isfinite(x) && x == std::trunc(x);
                else if (op == "IsNaN") test = std::isnan(x);
                else if (op == "IsNegative") test = std::signbit(x);
                else if (op == "IsNegativeInfinity") test = u == 0xff800000u;
                else if (op == "IsNormal") test = std::isnormal(x);
                else if (op == "IsOddInteger") test = std::isfinite(x) && std::fabs(std::fmod(x, 2.f)) == 1;
                else if (op == "IsPositive") test = !std::signbit(x);
                else if (op == "IsPositiveInfinity") test = u == 0x7f800000u;
                else if (op == "IsSubnormal") test = std::fpclassify(x) == FP_SUBNORMAL;
                else if (op == "IsZero") test = x == 0;
                else if (op.find("WhereAllBitsSet") != op.npos) test = u == UINT32_MAX;
                else if (op.find("GreaterThanOrEqual") == 0) test = x >= y;
                else if (op.find("LessThanOrEqual") == 0) test = x <= y;
                else if (op.find("GreaterThan") == 0) test = x > y;
                else if (op.find("LessThan") == 0) test = x < y;
                else test = x == y || (m.instance && std::isnan(x) && std::isnan(y));
                out[i] = test ? UINT32_MAX : 0;
                if (test) {
                    if (!matches) first = i;
                    ++matches;
                    last = i;
                }
            }
        }
        if (m.result == Int) {
            if (op.find("IndexOf") != op.npos) return {Kind::I32, op.front() == 'L' ? last : first};
            return {Kind::I32, matches};
        }
        if (m.result == Bool) {
            const bool value = op == "op_Inequality" ? matches != width :
                op.find("Any") != op.npos ? matches != 0 : op.find("None") == 0 ? matches == 0 : matches == width;
            return {Kind::I32, value ? 1u : 0u};
        }
    }
    uint32_t id = 0;
    if (out != Components{}) {
        if (pool.size() >= 1048576) throw GeometryError{"System.OutOfMemoryException"};
        id = static_cast<uint32_t>(pool.size());
        pool.push_back(out);
    }
    if (m.result == Void) receiver = id;
    return {Kind::GeometryValue, id};
}
