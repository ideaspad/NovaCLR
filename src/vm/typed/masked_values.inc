#include "masked_cells.inc"
#include "masked_change.inc"

Number Providers::add(Provider provider) {
    if (items_.size() >= 4096 || provider.cells.size() > 262144 - units_) limit();
    units_ += provider.cells.size();
    items_.push_back(std::move(provider));
    return {Kind::MaskedText, static_cast<uint32_t>(items_.size())};
}

const Provider& Providers::get(uint32_t receiver) const {
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    return items_.at(receiver - 1);
}

Number Providers::text(uint32_t receiver, StringPool& strings) const {
    const auto& p = get(receiver);
    return {Kind::String, strings.create(p.render(false, p.prompts, p.literals, 0, p.size()))};
}

std::vector<int32_t> Providers::positions(uint32_t receiver) const {
    const auto& p = get(receiver);
    std::vector<int32_t> result;
    for (int32_t i = 0; i < p.size(); ++i)
        if (p.cells[i].editable) result.push_back(i);
    return result;
}

Number Providers::invoke(const Call& call, uint32_t receiver, const std::vector<uint32_t>& args,
                         StringPool& strings, Outcome& out) {
    const auto spec = signatures[call.id];
    const auto op = spec.op;
    const auto scalar_result = [](int32_t n) { return Number{Kind::I32, static_cast<uint32_t>(n)}; };
    const auto arg = [&](size_t i) { return interp::signed_bits(args.at(i)); };
    const auto unit = [&](size_t i) { return static_cast<char16_t>(args.at(i)); };
    if (op == Op::Create) {
        if (!args[0]) throw ArgumentError{"System.ArgumentNullException", u"mask"};
        Provider p;
        p.mask = args[0];
        if (args.size() == 6) {
            p.allow_prompt = args[2] != 0;
            p.prompt = unit(3);
            p.password = unit(4);
            p.ascii = args[5] != 0;
        } else if (call.signature.parameters.back().kind == Kind::I32) {
            const auto index = args.size() - 2;
            if (call.signature.parameters[index].kind == Kind::I32) {
                p.password = unit(index);
                p.allow_prompt = args.back() != 0;
            } else p.ascii = args.back() != 0;
        }
        p.parse(strings.text(p.mask));
        return add(std::move(p));
    }
    if (op == Op::Result) return scalar_result(arg(0) > 0);
    if (op == Op::InvalidIndex) return scalar_result(-1);
    if (op == Op::DefaultPassword) return scalar_result(u'*');
    if (op == Op::Valid || op == Op::PasswordValid)
        return scalar_result((op == Op::PasswordValid && !unit(0)) || valid_char(unit(0)));
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    auto& p = items_.at(receiver - 1);
    if (op == Op::Clone) return add(p);
    if (op >= Op::AssignedFrom && op <= Op::FreeRange) {
        const bool forward = args.back() != 0;
        const auto lo = args.size() == 3 || forward ? arg(0) : 0;
        const auto hi = args.size() == 3 ? arg(1) : forward ? p.size() - 1 : arg(0);
        return scalar_result(p.find(op, lo, hi, forward));
    }
    const auto flag = [&](bool& value) {
        if (args.empty()) return scalar_result(value);
        value = args[0] != 0;
        return Number{};
    };
    switch (op) {
    case Op::Culture: return {Kind::InvariantCulture, 1};
    case Op::Length: return scalar_result(p.size());
    case Op::Mask: return {Kind::String, p.mask};
    case Op::AllowPrompt: return scalar_result(p.allow_prompt);
    case Op::AsciiOnly: return scalar_result(p.ascii);
    case Op::Literals: return flag(p.literals);
    case Op::Prompts: return flag(p.prompts);
    case Op::ResetPrompt: return flag(p.reset_prompt);
    case Op::ResetSpace: return flag(p.reset_space);
    case Op::SkipLiterals: return flag(p.skip);
    case Op::IsPassword:
        if (args.empty()) return scalar_result(p.password != 0);
        if ((p.password != 0) != (args[0] != 0)) p.password = args[0] ? u'*' : 0;
        return {};
    case Op::PromptChar: case Op::PasswordChar: {
        const bool prompt = op == Op::PromptChar;
        auto& value = prompt ? p.prompt : p.password;
        if (args.empty()) return scalar_result(value);
        if (unit(0) == (prompt ? p.password : p.prompt)) throw StorageError{6, "System.InvalidOperationException"};
        if (!valid_char(unit(0)) && (prompt || unit(0))) argument();
        value = unit(0);
        return {};
    }
    case Op::Last: return scalar_result(p.find(Op::AssignedRange, 0, p.size() - 1, false));
    case Op::Item: case Op::Available: case Op::Edit: {
        if (arg(0) < 0 || arg(0) >= p.size()) {
            if (op == Op::Item) throw StorageError{6, "System.IndexOutOfRangeException"};
            return scalar_result(false);
        }
        const auto& cell = p.cells[args[0]];
        if (op == Op::Item) return scalar_result(cell.editable && !cell.assigned ? p.prompt : cell.value);
        return scalar_result(cell.editable && (op == Op::Edit || !cell.assigned));
    }
    case Op::AssignedCount: case Op::FreeCount: case Op::EditCount: case Op::Completed: case Op::Full: {
        int32_t editable = 0, assigned = 0;
        for (const auto& cell : p.cells) {
            if (!cell.editable) continue;
            ++editable;
            if (cell.assigned) ++assigned;
            else if (op == Op::Completed && required(cell.token)) return scalar_result(false);
        }
        if (op == Op::AssignedCount) return scalar_result(assigned);
        if (op == Op::EditCount) return scalar_result(editable);
        if (op == Op::FreeCount) return scalar_result(editable - assigned);
        return scalar_result(op == Op::Completed || assigned == editable);
    }
    case Op::Display: return {Kind::String, strings.create(p.render(true, true, true, 0, p.size()))};
    case Op::Text: {
        const bool slice = spec.args.find('I') != std::string_view::npos;
        const auto flags = args.size() - (slice ? 2 : 0);
        const bool hide = (flags == 1 || flags == 3) && !args[0];
        const bool prompts = flags >= 2 ? args[flags - 2] != 0 : p.prompts;
        const bool literals = flags >= 2 ? args[flags - 1] != 0 : p.literals;
        const auto start = slice ? arg(flags) : 0;
        const auto length = slice ? arg(flags + 1) : p.size();
        return {Kind::String, strings.create(p.render(hide, prompts, literals, start, length))};
    }
    case Op::VerifyChar: case Op::Escape:
        if (arg(1) < 0 || arg(1) >= p.size()) out.hint = Range;
        else if (op == Op::Escape) return scalar_result(p.escape(unit(0), p.cells[args[1]]));
        else out.hint = p.test(unit(0), p.cells[args[1]]);
        return scalar_result(out.hint > 0);
    default: break;
    }
    const auto single = !spec.args.empty() && spec.args.front() == 'H';
    char16_t code_unit = 0;
    std::u16string_view input;
    if (single) {
        code_unit = unit(0);
        input = {&code_unit, 1};
    } else if (!spec.args.empty() && spec.args.front() == 'S') {
        if (!args[0] && op != Op::Verify) throw ArgumentError{"System.ArgumentNullException", u"input"};
        if (args[0]) input = strings.text(args[0]);
    }
    const auto position = spec.args.find('I');
    const auto start = position == std::string_view::npos ? 0 : arg(position);
    const bool range = spec.args.find("II") != std::string_view::npos;
    const auto end = range ? arg(position + 1) : -1;
    out = p.change(op, input, start, end, range, single);
    return op == Op::Clear ? Number{} : scalar_result(out.hint > 0);
}
