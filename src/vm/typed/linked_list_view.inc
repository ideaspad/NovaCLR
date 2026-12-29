        void verify_collection(uint32_t type) const {
            const auto spec = plan.collection_spec;
            const auto interface_type = ((spec & mask) << 2) | 2u;
            unsigned implemented = 0;
            for (uint32_t i = 1; i <= t.count(9); ++i) {
                if (t.get(9, i, 0) == (type & mask) && t.get(9, i, 1) == interface_type) ++implemented;
            }
            require(implemented == 1, "missing collection interface");
            for (uint32_t i = 1; i <= t.count(25); ++i) {
                require(t.get(25, i, 0) != (type & mask) ||
                        !explicit_collection_member(t.get(25, i, 2), spec), "remapped collection method");
            }
        }

        // Follow ReadOnlyCollection<!0>.list only on a live VM wrapper.
        // The instance field and both forwarding bodies must belong to the
        // resolved CoreLib. No wrapper instance or static field is synthesized.
        void view_methods(uint32_t type, const metadata::TypeNode& integer) {
            const metadata::MethodSignatureReader reader(core.pe, t);
            const auto& cls = core.classes.at(type);
            const auto row = type & mask;
            require(cls.attributes == 0x102001 && !cls.enclosing && cls.generic && reader.type_arity(type) == 1,
                    "invalid read-only collection type");
            verify_collection(type);
            metadata::validate_generic_constraints(core.pe, t, type, {integer});
            body(ViewCount, find(type, "get_Count", 0x9e6, {0x20, 0, 8}));
            body(ViewCopy, find(type, "CopyTo", 0x1e6, {0x20, 2, 1, 0x1d, 0x13, 0, 8}));
            const auto& count = plan.bodies[ViewCount].code;
            const auto& copy = plan.bodies[ViewCopy].code;
            require(count.size() == 4 && count[0].op == 2 && count[1].op == 0x7b &&
                    count[2].op == 0x6f && count[3].op == 0x2a &&
                    copy.size() == 6 && copy[0].op == 2 && copy[1].op == 0x7b &&
                    copy[1].operand == count[1].operand && copy[2].op == 3 && copy[3].op == 4 &&
                    copy[4].op == 0x6f && copy[5].op == 0x2a, "invalid read-only collection forwarding");
            const auto field = count[1].operand;
            const auto ref = field & mask;
            require(field >> 24 == 10 && ref && ref <= t.count(10) && t.string(t.get(10, ref, 1)) == "list",
                    "invalid read-only collection field reference");
            const auto parent = t.get(10, ref, 0);
            require((parent & 7u) == 4, "invalid read-only collection field owner");
            const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 0});
            const auto& shape = spec.type;
            require(shape.kind == E::GenericInst && shape.children.size() == 2 && shape.children[0].kind == E::Class &&
                    shape.children[0].type_token == type && variable(shape.children[1]),
                    "wrong read-only collection field type");
            const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
            for (auto i = t.get(2, row, 4); i < end; ++i) {
                if (t.get(4, i, 0) & 0x10u) continue;
                const auto signature = reader.read_field(0x04000000u | i);
                const auto declared = t.blob(t.get(4, i, 2));
                const auto referenced = t.blob(t.get(10, ref, 2));
                const auto* bytes = core.image.bytes.data();
                require(!plan.view_field && t.get(4, i, 0) == 0x21 && t.string(t.get(4, i, 1)) == "list" &&
                        declared.size == referenced.size &&
                        !std::memcmp(bytes + declared.offset, bytes + referenced.offset, declared.size) &&
                        sequence(core, signature.type, "IList`1"),
                        "invalid read-only collection backing");
                const auto backing = signature.type.children.front().type_token;
                metadata::validate_generic_constraints(core.pe, t, backing, {integer});
                verify_collection(backing);
                plan.view_field = field;
            }
            require(plan.view_field, "missing read-only collection backing");
        }
