// TextFieldParser overloads accepting an existing in-memory reader/stream only.
inline constexpr Type field_parser{Kind::IoRecord, 480};
enum class FieldOp : uint32_t {
    New, Close, Peek, Fields, Line, Tail, SetComments, SetDelimiters, SetWidths,
    Comments, Delimiters, Widths, Eof, Error, ErrorNumber, Number, Quotes,
    SetQuotes, Trim, SetTrim, Layout, SetLayout
};

inline bool bind_field_parser(const BindingRequest& request, Call& result) {
    using Op = FieldOp;
    auto shape = request.shape;
    const auto name = request.name;
    constexpr Type integer{Kind::I32}, wide{Kind::I64}, string{Kind::String},
                   strings{Kind::StringArray}, widths{Kind::Array}, encoding{Kind::Encoding};
    const auto emit = [&](Op op, Type output, std::initializer_list<Type> inputs = {}) {
        result = {{output, inputs, true}, field_parser, request.token, Builtin::IoRecord, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == ".ctor") {
        if (shape.take({32, 1, 1, 18})) {
            auto arg = shape;
            if (arg.runtime("TextReader", "System.IO") && arg.end()) return emit(Op::New, {}, {reader});
            return shape.runtime("Stream", "System.IO") && shape.end() && emit(Op::New, {}, {stream_type});
        }
        const bool pair = shape.take({32, 2, 1, 18});
        const bool triple = !pair && shape.take({32, 3, 1, 18});
        if (!pair && !triple && !shape.take({32, 4, 1, 18})) return false;
        if (!shape.runtime("Stream", "System.IO") || !shape.take({18}) || !shape.runtime("Encoding", "System.Text"))
            return false;
        if (pair) return shape.end() && emit(Op::New, {}, {stream_type, encoding});
        if (triple) return shape.end({2}) && emit(Op::New, {}, {stream_type, encoding, integer});
        return shape.end({2, 2}) && emit(Op::New, {}, {stream_type, encoding, integer, integer});
    }
    if (name == "Close" || name == "Dispose") return shape.end({32, 0, 1}) && emit(Op::Close, {});
    if (name == "PeekChars") return shape.end({32, 1, 14, 8}) && emit(Op::Peek, string, {integer});
    if (name == "ReadFields") return shape.end({32, 0, 29, 14}) && emit(Op::Fields, strings);
    if (name == "ReadLine") return shape.end({32, 0, 14}) && emit(Op::Line, string);
    if (name == "ReadToEnd") return shape.end({32, 0, 14}) && emit(Op::Tail, string);
    if (name == "SetDelimiters" || name == "set_Delimiters")
        return shape.end({32, 1, 1, 29, 14}) && emit(Op::SetDelimiters, {}, {strings});
    if (name == "SetFieldWidths" || name == "set_FieldWidths")
        return shape.end({32, 1, 1, 29, 8}) && emit(Op::SetWidths, {}, {widths});
    if (name == "set_CommentTokens")
        return shape.end({32, 1, 1, 29, 14}) && emit(Op::SetComments, {}, {strings});
    if (name == "get_CommentTokens") return shape.end({32, 0, 29, 14}) && emit(Op::Comments, strings);
    if (name == "get_Delimiters") return shape.end({32, 0, 29, 14}) && emit(Op::Delimiters, strings);
    if (name == "get_FieldWidths") return shape.end({32, 0, 29, 8}) && emit(Op::Widths, widths);
    if (name == "get_EndOfData") return shape.end({32, 0, 2}) && emit(Op::Eof, integer);
    if (name == "get_ErrorLine") return shape.end({32, 0, 14}) && emit(Op::Error, string);
    if (name == "get_ErrorLineNumber") return shape.end({32, 0, 10}) && emit(Op::ErrorNumber, wide);
    if (name == "get_LineNumber") return shape.end({32, 0, 10}) && emit(Op::Number, wide);
    if (name == "get_HasFieldsEnclosedInQuotes") return shape.end({32, 0, 2}) && emit(Op::Quotes, integer);
    if (name == "set_HasFieldsEnclosedInQuotes")
        return shape.end({32, 1, 1, 2}) && emit(Op::SetQuotes, {}, {integer});
    if (name == "get_TrimWhiteSpace") return shape.end({32, 0, 2}) && emit(Op::Trim, integer);
    if (name == "set_TrimWhiteSpace") return shape.end({32, 1, 1, 2}) && emit(Op::SetTrim, {}, {integer});
    if (name == "get_TextFieldType" || name == "set_TextFieldType") {
        const bool set = name.front() == 's';
        uint32_t token = 0;
        if (set ? !shape.take({32, 1, 1, 17}) : !shape.take({32, 0, 17})) return false;
        if (!shape.type_ref(token) || !shape.end() ||
            !assembly_type_ref(request.module, token & 0xffffffu, "FieldType", "Microsoft.VisualBasic.FileIO",
                               exception_catalog::Scope::VisualBasic)) return false;
        return set ? emit(Op::SetLayout, {}, {integer}) : emit(Op::Layout, integer);
    }
    return false;
}
