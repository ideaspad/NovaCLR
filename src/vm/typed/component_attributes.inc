// Component model constants are readonly object identities, including aliases
// such as BrowsableAttribute.Default and BrowsableAttribute.Yes. Field loads
// and static category getters share the same per-invocation identity cache.
namespace {

constexpr char16_t toolbox_item[] = u"System.Drawing.Design.ToolboxItem, System.Drawing, Version=4.0.0.0, "
                                    u"Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a";

struct ComponentValue {
    std::string_view owner;
    std::string_view member;
    uint32_t value;
    const char16_t* label = nullptr;
};

constexpr ComponentValue components[] = {
    {"BindableAttribute", "Yes", 1}, {"BindableAttribute", "No", 0},
    {"BindableAttribute", "Default", 0},
    {"BrowsableAttribute", "Yes", 1}, {"BrowsableAttribute", "No", 0},
    {"BrowsableAttribute", "Default", 1},
    {"DesignOnlyAttribute", "Yes", 1}, {"DesignOnlyAttribute", "No", 0},
    {"DesignOnlyAttribute", "Default", 0},
    {"DesignTimeVisibleAttribute", "Yes", 1}, {"DesignTimeVisibleAttribute", "No", 0},
    {"DesignTimeVisibleAttribute", "Default", 1},
    {"ImmutableObjectAttribute", "Yes", 1}, {"ImmutableObjectAttribute", "No", 0},
    {"ImmutableObjectAttribute", "Default", 0},
    {"ListBindableAttribute", "Yes", 1}, {"ListBindableAttribute", "No", 0},
    {"ListBindableAttribute", "Default", 1},
    {"LocalizableAttribute", "Yes", 1}, {"LocalizableAttribute", "No", 0},
    {"LocalizableAttribute", "Default", 0},
    {"MergablePropertyAttribute", "Yes", 1}, {"MergablePropertyAttribute", "No", 0},
    {"MergablePropertyAttribute", "Default", 1},
    {"NotifyParentPropertyAttribute", "Yes", 1}, {"NotifyParentPropertyAttribute", "No", 0},
    {"NotifyParentPropertyAttribute", "Default", 0},
    {"PasswordPropertyTextAttribute", "Yes", 1}, {"PasswordPropertyTextAttribute", "No", 0},
    {"PasswordPropertyTextAttribute", "Default", 0},
    {"ReadOnlyAttribute", "Yes", 1}, {"ReadOnlyAttribute", "No", 0},
    {"ReadOnlyAttribute", "Default", 0},
    {"RecommendedAsConfigurableAttribute", "Yes", 1}, {"RecommendedAsConfigurableAttribute", "No", 0},
    {"RecommendedAsConfigurableAttribute", "Default", 0},
    {"RunInstallerAttribute", "Yes", 1}, {"RunInstallerAttribute", "No", 0},
    {"RunInstallerAttribute", "Default", 0},
    {"SettingsBindableAttribute", "Yes", 1}, {"SettingsBindableAttribute", "No", 0},
    {"ParenthesizePropertyNameAttribute", "Default", 0},
    {"DataObjectAttribute", "DataObject", 1}, {"DataObjectAttribute", "NonDataObject", 0},
    {"DataObjectAttribute", "Default", 0},
    {"DesignerSerializationVisibilityAttribute", "Hidden", 0},
    {"DesignerSerializationVisibilityAttribute", "Visible", 1},
    {"DesignerSerializationVisibilityAttribute", "Content", 2},
    {"DesignerSerializationVisibilityAttribute", "Default", 1},
    {"RefreshPropertiesAttribute", "Default", 0},
    {"RefreshPropertiesAttribute", "All", 1},
    {"RefreshPropertiesAttribute", "Repaint", 2},
    {"InheritanceAttribute", "Inherited", 1},
    {"InheritanceAttribute", "InheritedReadOnly", 2},
    {"InheritanceAttribute", "NotInherited", 3},
    {"InheritanceAttribute", "Default", 3},
    {"DefaultPropertyAttribute", "Default", 0},
    {"DefaultBindingPropertyAttribute", "Default", 0},
    {"ComplexBindingPropertiesAttribute", "Default", 0},
    {"LookupBindingPropertiesAttribute", "Default", 0},
    {"HelpKeywordAttribute", "Default", 0},
    {"DescriptionAttribute", "Default", 0, u""},
    {"DisplayNameAttribute", "Default", 0, u""},
    {"TypeConverterAttribute", "Default", 0, u""},
    {"DesignerCategoryAttribute", "Default", 0, u""},
    {"DesignerCategoryAttribute", "Component", 1, u"Component"},
    {"DesignerCategoryAttribute", "Form", 2, u"Form"},
    {"DesignerCategoryAttribute", "Generic", 3, u"Designer"},
    {"ToolboxItemAttribute", "Default", 1},
    {"ToolboxItemAttribute", "None", 0},
    {"CategoryAttribute", "Action", 0, u"Action"},
    {"CategoryAttribute", "Appearance", 1, u"Appearance"},
    {"CategoryAttribute", "Asynchronous", 2, u"Asynchronous"},
    {"CategoryAttribute", "Behavior", 3, u"Behavior"},
    {"CategoryAttribute", "Data", 4, u"Data"},
    {"CategoryAttribute", "Default", 5, u"Default"},
    {"CategoryAttribute", "Design", 6, u"Design"},
    {"CategoryAttribute", "DragDrop", 7, u"DragDrop"},
    {"CategoryAttribute", "Focus", 8, u"Focus"},
    {"CategoryAttribute", "Format", 9, u"Format"},
    {"CategoryAttribute", "Key", 10, u"Key"},
    {"CategoryAttribute", "Layout", 11, u"Layout"},
    {"CategoryAttribute", "Mouse", 12, u"Mouse"},
    {"CategoryAttribute", "WindowStyle", 13, u"WindowStyle"},
};

bool bind_shared(Shape shape, Type owner, uint32_t token, const attribute_detail::Descriptor& descriptor,
                 std::string_view name, bool property, Call& result) {
    if (property != (descriptor.family == Family::Category)) return false;
    uint32_t declared = 0;
    if (!(property ? shape.take({0, 0, 0x12}) : shape.take({6, 0x12})) || !shape.type_ref(declared) ||
        declared != owner.token || !shape.end()) return false;
    for (uint32_t i = 0; i < std::size(components); ++i) {
        const auto& item = components[i];
        if (descriptor.name != item.owner || name != item.member) continue;
        result = {{owner, {}, false}, property ? Type{} : owner, token,
                  property ? Builtin::AttributeGet : Builtin::AttributeStatic, i + 1};
        return true;
    }
    return false;
}

uint32_t category_name(StringPool& strings, uint32_t text_id, bool use_default) {
    // Invariant .NET 10 property category resources that differ from the key.
    if (use_default) return strings.create(u"Misc");
    if (!text_id) return 0;
    const auto& key = strings.text(text_id);
    if (key == u"Default") return strings.create(u"Misc");
    if (key == u"Config") return strings.create(u"Configurations");
    if (key == u"DragDrop") return strings.create(u"Drag Drop");
    if (key == u"WindowStyle") return strings.create(u"Window Style");
    return text_id;
}

}  // namespace

const char16_t* attribute_detail::null_argument(const Call& call, uint32_t first, uint32_t second) {
    if (call.signature.parameters.empty()) return nullptr;
    const auto family = static_cast<Family>(call.id);
    if (family == Family::Provider && first && call.signature.parameters.size() == 2 && !second)
        return u"propertyName";
    if (first) return nullptr;
    switch (family) {
        case Family::Provider: case Family::Editor: case Family::Converter: return u"typeName";
        case Family::Designer: return u"designerTypeName";
        case Family::HelpKeyword: return u"keyword";
        case Family::Toolbox: return call.signature.parameters.front() == text ? u"toolboxItemTypeName" : nullptr;
        default: return nullptr;
    }
}

uint32_t Attributes::shared_value(const Call& call, StringPool& strings) {
    if (call.builtin == Builtin::AttributeStatic && !call.id) return default_event(call);
    const auto type = call.signature.result;
    if (type.kind != Kind::Attribute || !call.id || call.id > std::size(components))
        throw StorageError{3, "invalid shared attribute"};
    const auto& item = components[call.id - 1];
    for (const auto& cached : shared_)
        if (cached.token == type.token && cached.id == item.value) return cached.handle;
    if (shared_.size() >= std::size(components)) throw StorageError{7, "shared attribute limit"};
    for (const auto& descriptor : attribute_detail::supported) {
        if (item.owner != descriptor.name) continue;
        const auto family = descriptor.family;
        Call ctor{{{}, {}, true}, type, call.method, Builtin::AttributeCtor, static_cast<uint32_t>(family)};
        if (item.label || family == Family::Text) ctor.signature.parameters.push_back(text);
        else if (family != Family::Binding && family != Family::LookupBindingProperties &&
                 family != Family::OptionalText && family != Family::HelpKeyword)
            ctor.signature.parameters.push_back(integer);
        const auto first = item.label ? strings.create(item.label) : item.value;
        const auto handle = create(ctor, first, 0, &strings);
        shared_.push_back({type.token, item.value, handle});
        return handle;
    }
    throw StorageError{3, "missing shared attribute type"};
}
