
// Reuse the reader/writer bridge for navigator output. In particular a selected
// subtree can require namespace declarations that were inherited in its input.
uint32_t XmlSettingsValues::Tree::emit_xpath(Id node, Id target, bool outer, XmlInput input, bool pretty) {
    Output output(arena_, strings_, input);
    Call call{};
    call.owner = {Kind::XmlSettings, xml_settings::XmlWriter};
    Id buffer = 0;
    if (!target) {
        auto options = arena_.defaults(xml_settings::Writer, strings_);
        options.fields[4] = pretty; // Indent
        options.fields[6] = 1; // OmitXmlDeclaration
        options.fields[8] = 1; // Fragment
        buffer = input.builders.temporary();
        call.id = xml_output::Open;
        call.signature.parameters = {{Kind::Builder}, {Kind::XmlSettings, xml_settings::Writer}};
        target = output.invoke(call, 0, buffer, arena_.add(options), 0, 0);
    }
    const auto copy = [&](Id item) {
        Call cursor{};
        cursor.owner = {Kind::XmlSettings, xml_settings::XNode};
        cursor.id = xml_cursor::FromNode;
        const auto source = reader(cursor, item, 0, 0, 0, input);
        call.id = xml_output::CopyNode;
        output.invoke(call, target, source, 1, 0, 0);
    };
    if (outer || kind(node) == xml_settings::XDocument) copy(node);
    else for (Id item = at(node, Head); item; item = at(item, NextLink)) copy(item);
    if (!buffer) return 0;
    call.id = xml_output::Finish;
    output.invoke(call, target, 0, 0, 0, 0);
    return input.builders.to_string(buffer, strings_);
}
