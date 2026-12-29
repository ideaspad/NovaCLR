// Row-major matrices, with row vectors multiplied on the left. Values stay
// in the invocation-local four-component arena. The zero snapshot is
// shared by every width and a full matrix is charged four slots.
namespace transform {
using Data = std::array<float, 16>;
using Pool = std::vector<Geometry::Components>;

size_t count(Tag t) {
    if (t == Mat3) return 6;
    if (t == Mat4) return 16;
    return t == V2 ? 2 : t == V3 ? 3 : 4;
}

float component(uint32_t value) {
    float f;
    std::memcpy(&f, &value, sizeof(f));
    return f;
}

uint32_t bits(float f) {
    uint32_t value;
    std::memcpy(&value, &f, sizeof(value));
    return value;
}

Data load(const Pool& pool, uint32_t id, Tag t) {
    Data data{};
    if (!id) return data;
    for (size_t i = 0; i < count(t); ++i) data[i] = component(pool.at(id + i / 4)[i % 4]);
    return data;
}

uint32_t save(Pool& pool, const Data& value, Tag t) {
    const auto size = count(t);
    if (std::none_of(value.begin(), value.begin() + size, [](float f) { return bits(f) != 0; })) return 0;
    const size_t slots = (size + 3) / 4;
    if (pool.size() > 1048576 - slots) throw GeometryError{"System.OutOfMemoryException"};
    const auto start = pool.size();
    pool.resize(start + slots);
    for (size_t i = 0; i < size; ++i) pool[start + i / 4][i % 4] = bits(value[i]);
    return static_cast<uint32_t>(start);
}

bool equal(const Data& a, const Data& b, Tag t, bool nan_equal) {
    for (size_t i = 0; i < count(t); ++i) {
        if (a[i] == b[i] || (nan_equal && std::isnan(a[i]) && std::isnan(b[i]))) continue;
        return false;
    }
    return true;
}

Number describe(Tag t, uint32_t id, const Pool& pool, bool hash, StringPool& strings) {
    auto data = load(pool, id, t);
    if (hash) {
        uint32_t h = t;
        for (size_t i = 0; i < count(t); ++i) {
            const auto f = data[i];
            const auto word = std::isnan(f) ? 0x7fc00000u : f == 0 ? 0u : bits(f);
            h = (h * 16777619u) ^ word;
        }
        return {Kind::I32, h};
    }
    const auto part = [&](size_t index) { return builder_scalar(Real, bits(data[index])); };
    std::u16string text;
    if (t == Quat) {
        text = u"{X:" + part(0) + u" Y:" + part(1) + u" Z:" + part(2) + u" W:" + part(3) + u"}";
    } else if (t == Plane) {
        text = u"{Normal:<" + part(0) + u", " + part(1) + u", " + part(2) + u"> D:" + part(3) + u"}";
    } else {
        text = u"{ ";
        const size_t width = t == Mat3 ? 2 : 4;
        for (size_t i = 0; i < count(t); ++i) {
            text += (i % width == 0) ? u"{M" : u" M";
            text += static_cast<char16_t>(u'1' + i / width);
            text += static_cast<char16_t>(u'1' + i % width);
            text += u":" + part(i);
            if (i % width == width - 1) text += u"} ";
        }
        text += u"}";
    }
    return {Kind::String, strings.create(text)};
}

Data identity(Tag t) {
    if (t == Quat) return {0, 0, 0, 1};
    if (t == Mat3) return {1, 0, 0, 1, 0, 0};
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

Data row(const Data& a, size_t index) {
    const auto start = index * 4;
    return {a[start], a[start + 1], a[start + 2], a[start + 3]};
}

void put_row(Data& value, size_t index, const Data& data, size_t width = 3) {
    std::copy_n(data.begin(), width, value.begin() + index * 4);
}

float dot(const Data& a, const Data& b, size_t width = 3) {
    const float xy = a[0] * b[0] + a[1] * b[1];
    const float z = a[2] * b[2];
    return xy + (width == 4 ? z + a[3] * b[3] : z);
}

Data normalized(Data value, size_t dimensions = 3) {
    const float length = std::sqrt(dot(value, value, dimensions));
    for (size_t i = 0; i < dimensions; ++i) value[i] /= length;
    return value;
}

Data difference(const Data& a, const Data& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

Data scale(const Data& a, float k) {
    return {a[0] * k, a[1] * k, a[2] * k, a[3] * k};
}

Data cross(const Data& a, const Data& b) {
    return {a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]};
}

Data conjugate(const Data& q) { return {-q[0], -q[1], -q[2], q[3]}; }

Data inverse_quaternion(const Data& q) {
    const float norm_squared = dot(q, q, 4);
    if (norm_squared <= std::numeric_limits<float>::epsilon()) return {};
    auto result = conjugate(q);
    for (size_t i = 0; i < 4; ++i) result[i] /= norm_squared;
    return result;
}

Data hamilton(const Data& a, const Data& b) {
    Data result = cross(a, b);
    for (size_t i = 0; i < 3; ++i) result[i] += a[3]*b[i] + b[3]*a[i];
    result[3] = a[3]*b[3] - dot(a, b);
    return result;
}

Data yaw_pitch_roll(float yaw, float pitch, float roll) {
    const auto sy = std::sin(yaw * 0.5f), cy = std::cos(yaw * 0.5f);
    const auto sp = std::sin(pitch * 0.5f), cp = std::cos(pitch * 0.5f);
    const auto sr = std::sin(roll * 0.5f), cr = std::cos(roll * 0.5f);
    return {cy*sp*cr + sy*cp*sr, sy*cp*cr - cy*sp*sr, cy*cp*sr - sy*sp*cr, cy*cp*cr + sy*sp*sr};
}

Data axis_angle(const Data& axis, float angle) {
    Data q = scale(axis, std::sin(0.5f * angle));
    q[3] = std::cos(0.5f * angle);
    return q;
}

Data rotation(const Data& q) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    return {
        1 - 2*(y*y + z*z), 2*(x*y + w*z), 2*(x*z - w*y), 0,
        2*(x*y - w*z), 1 - 2*(x*x + z*z), 2*(y*z + w*x), 0,
        2*(x*z + w*y), 2*(y*z - w*x), 1 - 2*(x*x + y*y), 0,
        0, 0, 0, 1
    };
}

Data quaternion(const Data& m) {
    const float trace = m[0] + m[5] + m[10];
    if (trace > 0) {
        const float s = std::sqrt(trace + 1);
        const float k = 0.5f / s;
        return {(m[6] - m[9])*k, (m[8] - m[2])*k, (m[1] - m[4])*k, s*0.5f};
    }
    const size_t i = m[0] >= m[5] && m[0] >= m[10] ? 0 : m[5] > m[10] ? 1 : 2;
    const size_t j = (i + 1) % 3, k = (i + 2) % 3;
    const float root = std::sqrt(1 + m[i*5] - m[j*5] - m[k*5]);
    const float factor = 0.5f / root;
    Data q{};
    q[i] = root*0.5f;
    q[j] = (m[i*4+j] + m[j*4+i])*factor;
    q[k] = (m[i*4+k] + m[k*4+i])*factor;
    q[3] = (m[j*4+k] - m[k*4+j])*factor;
    return q;
}

Data rotate_vector(const Data& v, const Data& q) {
    return hamilton(hamilton(q, v), conjugate(q));
}

Data multiply(const Data& a, const Data& b, Tag t) {
    if (t == Quat) return hamilton(a, b);
    Data out{};
    const size_t n = t == Mat3 ? 2 : 4;
    for (size_t i = 0; i < count(t); ++i) {
        const size_t r = i / n, c = i % n;
        float sum = a[r*n] * b[c];
        for (size_t j = 1; j < n; ++j) sum += a[r*n+j] * b[j*n+c];
        out[i] = r == n ? sum + b[i] : sum;
    }
    return out;
}

float minor4(const Data& m, size_t r, size_t c) {
    float a[9]{};
    size_t n = 0;
    for (size_t i = 0; i < 16; ++i) if (i / 4 != r && i % 4 != c) a[n++] = m[i];
    return a[0]*(a[4]*a[8]-a[5]*a[7]) - a[1]*(a[3]*a[8]-a[5]*a[6]) + a[2]*(a[3]*a[7]-a[4]*a[6]);
}

float determinant(const Data& a, Tag t) {
    if (t == Mat3) return a[0]*a[3] - a[1]*a[2];
    return a[0]*minor4(a,0,0) - a[1]*minor4(a,0,1) + a[2]*minor4(a,0,2) - a[3]*minor4(a,0,3);
}

bool inverse(const Data& a, Tag t, Data& result) {
    const auto det = determinant(a, t);
    if (det == 0) {
        result.fill(std::numeric_limits<float>::quiet_NaN());
        return false;
    }
    const float k = 1.0f / det;
    if (t == Mat3) {
        result = {a[3]*k, -a[1]*k, -a[2]*k, a[0]*k, (a[2]*a[5]-a[4]*a[3])*k, (a[1]*a[4]-a[0]*a[5])*k};
    } else {
        for (size_t i = 0; i < 16; ++i) {
            const auto r = i / 4, c = i % 4;
            result[i] = minor4(a, c, r) * ((r+c)%2 == 0 ? k : -k);
        }
    }
    return true;
}

bool decompose(const Data& matrix, Data& scales, Data& orientation, Data& translation) {
    translation = row(matrix, 3);
    const Data axes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    Data basis[] = {row(matrix, 0), row(matrix, 1), row(matrix, 2)};
    size_t order[] = {0, 1, 2};
    for (size_t i = 0; i < 3; ++i) scales[i] = std::sqrt(dot(basis[i], basis[i]));
    if (scales[order[0]] < scales[order[1]]) std::swap(order[0], order[1]);
    if (scales[order[1]] < scales[order[2]]) std::swap(order[1], order[2]);
    if (scales[order[0]] < scales[order[1]]) std::swap(order[0], order[1]);
    const auto a = order[0], b = order[1], c = order[2];
    constexpr float epsilon = 1e-4f;
    if (scales[a] < epsilon) basis[a] = axes[a];
    basis[a] = normalized(basis[a]);
    if (scales[b] < epsilon) {
        size_t k = 0;
        for (size_t j = 1; j < 3; ++j) if (std::abs(basis[a][j]) <= std::abs(basis[a][k])) k = j;
        basis[b] = cross(basis[a], axes[k]);
    }
    basis[b] = normalized(basis[b]);
    if (scales[c] < epsilon) basis[c] = cross(basis[a], basis[b]);
    basis[c] = normalized(basis[c]);
    float det = dot(basis[0], cross(basis[1], basis[2]));
    if (det < 0) {
        det = -det;
        scales[a] = -scales[a];
        basis[a] = scale(basis[a], -1);
    }
    Data m = identity(Mat4);
    for (size_t i = 0; i < 3; ++i) put_row(m, i, basis[i]);
    if ((det - 1)*(det - 1) > epsilon) {
        orientation = identity(Quat);
        return false;
    }
    orientation = quaternion(m);
    return true;
}

Data normal_plane(const Data& p) {
    const float n = dot(p, p);
    if (std::abs(n - 1) < std::numeric_limits<float>::epsilon()) return p;
    return scale(p, 1.0f / std::sqrt(n));
}

Data apply(Tag owner, Tag source, Tag kind, const Data& value, const Data& by, bool normal) {
    if (owner == Mat4) return multiply(value, rotation(by), Mat4);
    Data out{};
    if (owner == Plane) {
        if (kind == Quat) {
            // Transform the entire coefficient vector. Unnormalized
            // quaternions scale D by the squared length, too.
            out = rotate_vector(value, by);
        } else {
            Data inv{};
            inverse(by, Mat4, inv);
            for (size_t i = 0; i < 4; ++i) out[i] = dot(row(inv, i), value, 4);
        }
        return out;
    }
    Data v = value;
    if (source != V4) v[3] = normal ? 0.0f : 1.0f;
    if (kind == Quat) return rotate_vector(v, by);
    if (kind == Mat3) {
        out[0] = v[0]*by[0] + v[1]*by[2];
        out[1] = v[0]*by[1] + v[1]*by[3];
        if (!normal) {
            out[0] += by[4];
            out[1] += by[5];
        }
    } else {
        for (size_t i = 0; i < count(owner); ++i) {
            out[i] = v[0]*by[i] + v[1]*by[4+i];
            if (source != V2) out[i] += v[2]*by[8+i];
            if (!normal) out[i] += v[3]*by[12+i];
        }
    }
    return out;
}

Data view_matrix(std::string_view op, const Data& pos, const Data& target, const Data& up, bool left) {
    const bool world = op == "CreateWorld";
    const auto forward = op.find("LookAt") != op.npos ? difference(target, pos) : target;
    const auto z = normalized(left ? forward : scale(forward, -1));
    const auto x = normalized(cross(up, z));
    const auto y = cross(z, x);
    Data result = identity(Mat4);
    if (world) {
        put_row(result, 0, x);
        put_row(result, 1, y);
        put_row(result, 2, z);
        put_row(result, 3, pos);
    } else {
        for (size_t i = 0; i < 3; ++i) {
            result[i*4] = x[i];
            result[i*4+1] = y[i];
            result[i*4+2] = z[i];
        }
        put_row(result, 3, {-dot(x, pos), -dot(y, pos), -dot(z, pos)});
    }
    return result;
}

Data billboard(bool left, bool constrained, const Data& pos, const Data& camera, const Data& up,
               const Data& forward, const Data& object_forward) {
    Data z = left ? difference(camera, pos) : difference(pos, camera);
    z = dot(z, z) < 1e-4f ? (left ? forward : scale(forward, -1)) : normalized(z);
    Data x{}, y{};
    if (constrained) {
        constexpr float parallel = 0.99825467f;
        y = up;
        if (std::abs(dot(y, z)) > parallel) {
            z = object_forward;
            if (std::abs(dot(y, z)) > parallel)
                z = std::abs(y[2]) > parallel ? Data{1, 0, 0} : Data{0, 0, -1};
        }
        x = normalized(cross(y, z));
        z = normalized(cross(x, y));
    } else {
        x = normalized(cross(up, z));
        y = cross(z, x);
    }
    auto result = identity(Mat4);
    put_row(result, 0, x);
    put_row(result, 1, y);
    put_row(result, 2, z);
    put_row(result, 3, pos);
    return result;
}

Data projection(std::string_view op, const Data& s, bool left) {
    constexpr float pi = 3.14159265358979323846f;
    const float sign = left ? 1.0f : -1.0f;
    if (op.find("Viewport") != op.npos) {
        return {s[2]/2,0,0,0, 0,-s[3]/2,0,0, 0,0,sign*(s[5]-s[4]),0, s[0]+s[2]/2,s[1]+s[3]/2,s[4],1};
    }
    const bool perspective = op.find("Perspective") != op.npos;
    const bool off = op.find("OffCenter") != op.npos;
    const bool fov = op.find("FieldOfView") != op.npos;
    const float zn = s[off ? 4 : 2], zf = s[off ? 5 : 3];
    if (perspective && (!(zn > 0 && zf > zn) || (fov && !(s[0] > 0 && s[0] < pi))))
        throw GeometryError{"System.ArgumentOutOfRangeException"};
    Data m{};
    const float width = off ? s[1]-s[0] : s[0], height = off ? s[3]-s[2] : s[1];
    if (fov) {
        m[5] = 1.0f/std::tan(s[0] * 0.5f);
        m[0] = m[5]/s[1];
    } else {
        const float numerator = perspective ? 2*zn : 2.0f;
        m[0] = numerator/width;
        m[5] = numerator/height;
    }
    if (off) {
        const float factor = perspective ? -sign : -1.0f;
        const size_t index = perspective ? 8 : 12;
        m[index] = factor*(s[0]+s[1])/width;
        m[index+1] = factor*(s[2]+s[3])/height;
    }
    if (perspective) {
        m[10] = std::isinf(zf) ? sign : sign*zf/(zf-zn);
        m[11] = sign;
        m[14] = -sign*zn*m[10];
    } else {
        m[10] = sign/(zf-zn);
        m[14] = -sign*zn*m[10];
        m[15] = 1;
    }
    return m;
}

Data planar_rotation(Tag tag, size_t axis, float angle, const Data& center) {
    const size_t width = tag == Mat3 ? 2 : 4;
    const size_t offset = tag == Mat3 ? 4 : 12;
    const size_t x = (axis + 1) % 3, y = (axis + 2) % 3;
    float s = std::sin(angle), c = std::cos(angle);
    if (tag == Mat3) {
        constexpr float pi = 3.14159265358979323846f;
        constexpr float tolerance = 1.74532925e-5f;
        const float a = std::remainder(angle, pi * 2);
        if (std::abs(a) < tolerance) { s = 0; c = 1; }
        else if (std::abs(std::abs(a) - pi/2) < tolerance) { s = std::copysign(1.0f, a); c = 0; }
        else if (std::abs(std::abs(a) - pi) < tolerance) { s = 0; c = -1; }
        else { s = std::sin(a); c = std::cos(a); }
    }
    auto m = identity(tag);
    m[x*width+x] = m[y*width+y] = c;
    m[x*width+y] = s;
    m[y*width+x] = -s;
    m[offset+x] = center[x]*(1-c) + center[y]*s;
    m[offset+y] = center[y]*(1-c) - center[x]*s;
    return m;
}

Number invoke(const Member& m, uint32_t& receiver, Number* args, Pool& pool) {
    const auto tag = m.owner;
    const auto op = m.name;
    const bool ctor = op == ".ctor";
    const bool instance = m.instance && !ctor;
    const auto arg = [&](size_t i) {
        const auto t = m.args[i];
        if (t < V2 || t >= Object) return Data{};
        return load(pool, static_cast<uint32_t>(args[i].bits), t);
    };
    const auto scalar = [](float x) { return Number{Kind::F32, bits(x)}; };
    const auto truth = [](bool x) { return Number{Kind::I32, x ? 1u : 0u}; };
    const auto publish = [&](const Data& data, Tag kind) { return Number{Kind::GeometryValue, save(pool, data, kind)}; };
    const auto index = [&](size_t i, size_t limit) {
        if (args[i].bits >= limit) throw GeometryError{"System.ArgumentOutOfRangeException"};
        return static_cast<size_t>(args[i].bits);
    };
    Data s{};
    size_t arity = 0;
    while (arity < std::size(m.args) && m.args[arity]) {
        if (m.args[arity] == Real) s[arity] = component(static_cast<uint32_t>(args[arity].bits));
        ++arity;
    }
    const auto a = instance ? load(pool, receiver, tag) : arg(0);
    const auto b = arg(instance ? 0 : 1);
    const auto n = count(tag);
    const bool left = op.find("LeftHanded") != op.npos;
    const size_t width = tag == Mat3 ? 2 : 4, offset = tag == Mat3 ? 4 : 12;
    const size_t dim = tag == Mat3 ? 2 : 3;
    Data out{};

    if (ctor || op == "Create") {
        if (m.args[0] == Mat3) {
            out = {a[0],a[1],0,0, a[2],a[3],0,0, 0,0,1,0, a[4],a[5],0,1};
        } else if (m.args[0] == Real) {
            out = s;
            if (arity == 1) out.fill(s[0]);
        } else if (tag == Plane || tag == Quat) {
            out = a;
            if (arity == 2) out[3] = s[1];
        } else {
            for (size_t r = 0; r < n / width; ++r) {
                const auto data = arg(arity == 1 ? 0 : r);
                std::copy_n(data.begin(), width, out.begin() + r*width);
            }
        }
    } else if (op == "get_Identity") out = identity(tag);
    else if (op == "get_Zero") out = {};
    else if (op == "get_IsIdentity") return truth(equal(a, identity(tag), tag, false));
    else if (op == "Equals" || op == "op_Equality" || op == "op_Inequality") {
        return truth(equal(a, b, tag, op == "Equals") != (op == "op_Inequality"));
    } else if (op == "get_Translation") {
        std::copy_n(a.begin() + offset, dim, out.begin());
    } else if (op == "set_Translation") {
        out = a;
        std::copy_n(b.begin(), dim, out.begin() + offset);
    } else if (tag == Quat && (op == "get_Item" || op == "set_Item")) {
        const auto i = index(0, 4);
        if (op == "get_Item") return scalar(a[i]);
        out = a;
        out[i] = s[1];
    } else if (op == "get_Item" || op == "set_Item" || op == "GetElement" || op == "WithElement" ||
               op == "GetRow" || op == "WithRow" || (op.size() == 5 && (op.substr(0,4) == "get_" || op.substr(0,4) == "set_"))) {
        const bool named = op.size() == 5;
        const size_t r = named ? std::string_view("XYZW").find(op[4]) : index(0, n / width);
        if (r >= n / width) throw GeometryError{"System.InvalidOperationException"};
        if (!named && m.args[1] == Int) {
            const size_t i = r*width + index(1, width);
            if (m.result == Real) return scalar(a[i]);
            out = a;
            out[i] = s[2];
        } else if (m.result == V2 || m.result == V4) {
            std::copy_n(a.begin() + r*width, width, out.begin());
        } else {
            out = a;
            const auto data = arg(named ? 0 : 1);
            std::copy_n(data.begin(), width, out.begin() + r*width);
        }
    } else if (op == "GetDeterminant") return scalar(determinant(a, tag));
    else if (op == "Invert") {
        const bool valid = inverse(a, tag, out);
        args[1] = publish(out, tag);
        return truth(valid);
    } else if (op == "Decompose") {
        Data scales{}, orientation{}, translation{};
        const bool valid = decompose(a, scales, orientation, translation);
        args[1] = publish(scales, V3);
        args[2] = publish(orientation, Quat);
        args[3] = publish(translation, V3);
        return truth(valid);
    } else if (op == "Transpose") {
        for (size_t i = 0; i < 16; ++i) out[i] = a[(i%4)*4+i/4];
    } else if (op == "Add" || op == "op_Addition" || op == "Subtract" || op == "op_Subtraction") {
        const bool add = op == "Add" || op == "op_Addition";
        for (size_t i = 0; i < n; ++i) out[i] = add ? a[i] + b[i] : a[i] - b[i];
    } else if (op == "Negate" || op == "op_UnaryNegation") {
        for (size_t i = 0; i < n; ++i) out[i] = -a[i];
    } else if (op == "Multiply" || op == "op_Multiply") {
        if (m.args[1] == Real) {
            for (size_t i = 0; i < n; ++i) out[i] = a[i]*s[1];
        } else out = multiply(a, b, tag);
    } else if (op == "Lerp" || op == "Slerp") {
        float wa = 1 - s[2], wb = s[2];
        if (tag == Quat) {
            const float cos_angle = dot(a, b, 4);
            if (op == "Slerp" && std::abs(cos_angle) < 0.999999f) {
                const float angle = std::acos(std::abs(cos_angle));
                const float inv = 1.0f/std::sin(angle);
                wa = std::sin(wa*angle)*inv;
                wb = std::sin(wb*angle)*inv;
            }
            if (cos_angle < 0) wb = -wb;
        }
        for (size_t i = 0; i < n; ++i) out[i] = a[i]*wa + b[i]*wb;
        if (tag == Quat && op == "Lerp") out = normalized(out, 4);
    } else if (op == "Transform" || op == "TransformNormal") {
        out = apply(tag, m.args[0], m.args[1], a, b, op == "TransformNormal");
    } else if (op == "CreateTranslation") {
        out = identity(tag);
        const auto& from = m.args[0] == Real ? s : a;
        std::copy_n(from.begin(), dim, out.begin() + offset);
    } else if (op == "CreateScale") {
        const auto center = arg(arity - 1);
        out = identity(tag);
        for (size_t i = 0; i < dim; ++i) {
            const float factor = m.args[0] == Real ? s[m.args[1] == Real ? i : 0] : a[i];
            out[i*(width+1)] = factor;
            if (arity > 1 && m.args[arity-1] >= V2) out[offset+i] = center[i]*(1-factor);
        }
    } else if (op == "CreateRotation" || op == "CreateRotationX" || op == "CreateRotationY" || op == "CreateRotationZ") {
        out = planar_rotation(tag, op.back() == 'X' ? 0 : op.back() == 'Y' ? 1 : 2, s[0], b);
    } else if (op == "CreateSkew") {
        const auto center = arg(2);
        const float x = std::tan(s[0]), y = std::tan(s[1]);
        out = {1,y,x,1,-center[1]*x,-center[0]*y};
    } else if (op == "CreateFromQuaternion") out = rotation(a);
    else if (op == "CreateFromRotationMatrix") out = quaternion(a);
    else if (op == "CreateFromYawPitchRoll") {
        const auto q = yaw_pitch_roll(s[0], s[1], s[2]);
        out = tag == Quat ? q : rotation(q);
    } else if (op == "CreateFromAxisAngle") {
        const auto q = axis_angle(a, s[1]);
        out = tag == Quat ? q : rotation(q);
    } else if (op == "CreateFromVertices") {
        out = normalized(cross(difference(b, a), difference(arg(2), a)));
        out[3] = -dot(out, a);
    } else if (op == "CreateReflection" || op == "CreateShadow") {
        const bool reflect = op == "CreateReflection";
        const auto p = normal_plane(reflect ? a : b);
        const auto direction = reflect ? scale(p, 2) : a;
        const float diagonal = reflect ? 1.0f : dot(a, p);
        for (size_t i = 0; i < 4; ++i) {
            out[i*5] = diagonal;
            for (size_t j = 0; j < 3; ++j) out[i*4+j] -= p[i]*direction[j];
        }
    } else if (op.find("CreateLook") == 0 || op == "CreateWorld") {
        out = view_matrix(op, a, b, arg(2), left);
    } else if (op.find("Billboard") != op.npos) {
        out = billboard(left, op.find("Constrained") != op.npos, a, b, arg(2), arg(3), arg(4));
    } else if (op.find("CreateOrthographic") == 0 || op.find("CreatePerspective") == 0 ||
               op.find("CreateViewport") == 0) {
        out = projection(op, s, left);
    } else if (op == "Normalize") out = tag == Plane ? normal_plane(a) : normalized(a, 4);
    else if (op == "Dot") return scalar(dot(a, b, 4));
    else if (op == "DotCoordinate") return scalar(dot(a, b) + a[3]);
    else if (op == "DotNormal") return scalar(dot(a, b));
    else if (op == "Length") return scalar(std::sqrt(dot(a, a, 4)));
    else if (op == "LengthSquared") return scalar(dot(a, a, 4));
    else if (op == "Conjugate") out = conjugate(a);
    else if (op == "Concatenate") out = hamilton(b, a);
    else if (op == "Inverse") out = inverse_quaternion(a);
    else if (op == "Divide" || op == "op_Division") out = hamilton(a, inverse_quaternion(b));
    else throw GeometryError{"System.InvalidOperationException"};

    const auto result = publish(out, m.result == Void ? tag : m.result);
    if (m.result == Void) receiver = static_cast<uint32_t>(result.bits);
    return result;
}
}  // namespace transform
