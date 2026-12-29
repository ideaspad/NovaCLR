    struct ResourceRecord {
        Type type{};
        uint32_t stream = 0;
        uint32_t reader = 0;
        bool closed = false;
        std::map<std::u16string, std::u16string, io_record::resources::FoldedLess> names;
        std::map<std::u16string, Value> objects;
        bool runtime_set = false;
        uint32_t base_name = 0;
        uint32_t assembly = embedded_assembly;
        uint32_t cached_set = 0;
        bool ignore = false;
        bool generated = false;
        io_record::resources::Table table;
    };
    // ResourceSet returns Object. A managed identity separates its byte[]
    // payload from local array IDs and keeps the latter out of heap slots.
    std::map<uint32_t, uint32_t> resource_arrays_;
    std::vector<ResourceRecord> resources_;
    // Handle numbers belong to this execution's assembly context. Do not
    // share a manifest by simple name or retain a pointer into loaded_.
    using ManifestFiles = std::map<std::string, metadata::FileRange>;
    std::map<uint32_t, ManifestFiles> resource_manifests_;
    size_t resource_manifest_remaining_ = 4u << 20;
    size_t resource_size_ = 0;
    size_t resource_entries_ = 0;

    static bool resource_handle(uint32_t id) {
        return (id & 0xffff0000u) == 0x72010000u;
    }

    ResourceRecord& resource_record(uint32_t id, Location site) {
        const auto slot = id & 0xffffu;
        if (!resource_handle(id) || !slot || slot > resources_.size())
            site.error(3, "invalid resource handle");
        return resources_.at(slot - 1);
    }

    // Buffered and compression streams drop their base on close,
    // while binary and text readers continue to reference their closed stream.
    uint32_t resource_assembly(uint32_t id, Location site) {
        if (resource_handle(id)) {
            const auto& record = resource_record(id, site);
            // A set built from an IResourceReader can outlive its separately
            // closed reader. Follow that record instead of copying its owner.
            return record.reader ? resource_record(record.reader, site).assembly : record.assembly;
        }
        if (io_record::BinaryStreams::is_binary(id)) id = binary_streams_.source_stream(id);
        else if (io_record::BufferedStreams::is_buffered(id)) id = buffered_streams_.source_stream(id);
        else if (io_record::CompressionStreams::is_compressed(id)) id = compression_streams_.source_stream(id);
        else if (io_record::TextStreams::is_text(id)) id = text_streams_.source_stream(id);
        return memory_streams_.source_assembly(id);
    }

    uint32_t resource_stream(uint32_t id, io_record::StreamOp op, uint32_t value = 0) {
        return memory_streams_.invoke(bytes_, id, op, value, 0, 0);
    }

    uint32_t resource_array(const uint8_t* data, size_t size) {
        io_record::resources::require_room(0, size);
        const auto id = bytes_.create(static_cast<int32_t>(size));
        for (uint32_t i = 0; i < size; ++i) bytes_.write(id, i, data[i]);
        return id;
    }

    uint32_t resource_array(const io_record::resources::Buffer& data) {
        return resource_array(data.data(), data.size());
    }

    void resource_charge(size_t size) {
        io_record::resources::require_room(resource_size_, size);
        resource_size_ += size;
    }

    static std::string resource_file_name(std::u16string_view name) {
        namespace res = io_record::resources;
        const auto encoded = res::string_data(name);
        res::Cursor cursor{encoded, 0, encoded.size()};
        const auto size = cursor.length();
        const auto bytes = encoded.data() + cursor.take(size);
        return std::string(reinterpret_cast<const char*>(bytes), size);
    }

    const ManifestFiles& resource_manifest(uint32_t assembly, const Image& source, Location site) {
        // ResourceManager plans may already carry the entry manifest. A direct
        // Assembly call can instead be the first consumer of any image.
        if (assembly == embedded_assembly && !plan_.resource_files.empty()) return plan_.resource_files;
        if (const auto hit = resource_manifests_.find(assembly); hit != resource_manifests_.end())
            return hit->second;
        ManifestFiles rows;
        auto remaining = resource_manifest_remaining_;
        try {
            const metadata::PeView pe(source.bytes);
            const metadata::Tables tables(pe);
            io_record::resources::manifest_files(pe, tables, rows, remaining, site.token);
        } catch (const ir::Error& error) {
            site.error(error.status, error.reason);
        } catch (const metadata::ParseError& error) {
            site.error(error.status, error.reason);
        }
        resource_manifest_remaining_ = remaining;
        return resource_manifests_.emplace(assembly, std::move(rows)).first->second;
    }

    struct ManifestEntry {
        uint32_t assembly;
        metadata::FileRange range;
    };

    ManifestEntry resource_file(uint32_t requester, uint32_t name, Location site) {
        // The QCall reads a zero-terminated UTF-16 name. Use one UTF-8 key
        // for the manifest search and the ResourceResolve callback.
        if (!name) throw io_record::BadArgument{"System.ArgumentNullException", {}};
        const std::u16string_view text = strings_.text(name);
        const auto prefix = text.substr(0, text.find(u'\0'));
        if (prefix.empty()) throw io_record::BadArgument{"System.ArgumentException", {}};
        const auto filename = resource_file_name(prefix);
        const auto lookup = [&](uint32_t assembly) -> ManifestEntry {
            const auto& source = heap_.domain.contexts.image_of(assembly, *plan_.image);
            const auto& files = resource_manifest(assembly, source, site);
            const auto file = files.find(filename);
            if (file == files.end()) return {};
            return {assembly, file->second};
        };
        const auto local = lookup(requester);
        if (local.assembly) return local;
        const auto fallback = heap_.domain.contexts.resolve_resource(requester, filename, strings_,
            [&](AssemblyEvent event, uint32_t handlers, uint32_t args) {
                return assembly_notification(event, handlers, args, site);
            });
        // A resolver grants exactly one further lookup, even when it returns
        // the requester itself. Only an explicit managed call can raise again.
        return fallback ? lookup(fallback) : local;
    }

    Value resource_manifest_stream(Value receiver, uint32_t name, Location site) {
        site.nonnull(receiver);
        const auto file = resource_file(receiver.bits, name, site);
        if (!file.assembly) return {0, Kind::IoRecord};
        return publish_manifest_stream(file, site);
    }

    Value publish_manifest_stream(const ManifestEntry& file, Location) {
        // The checked range excludes the length prefix. Give each stream a
        // private read-only copy and an independent cursor, never a PE pointer.
        const auto& source = heap_.domain.contexts.image_of(file.assembly, *plan_.image);
        resource_charge(file.range.size);
        const auto id = resource_array(source.bytes.data() + file.range.offset, file.range.size);
        const auto stream = memory_streams_.create(bytes_, true, 2, {id, 0});
        memory_streams_.attach_assembly(stream, file.assembly);
        return {stream, Kind::IoRecord};
    }

    io_record::resources::Buffer resource_bytes(uint32_t id, bool prefix) {
        namespace res = io_record::resources;
        res::Buffer data;
        const auto size = bytes_.size(id);
        resource_charge(size + (prefix ? 4u : 0u));
        if (prefix) res::put(data, size);
        data.reserve(size + data.size());
        for (uint32_t i = 0; i < size; ++i) data.push_back(bytes_.read(id, i));
        return data;
    }

    void resource_generate(ResourceRecord& record, Location site) {
        namespace res = io_record::resources;
        using Stream = io_record::StreamOp;
        if (record.generated || record.closed) site.error(6, "System.InvalidOperationException");
        for (auto& item : record.table.entries) {
            auto& entry = item.second;
            if (!entry.source) continue;
            auto source = entry.source;
            if (!entry.serialized && entry.code == res::stream_code) {
                res::require_room(resource_size_, resource_stream(source, Stream::Length));
                if (io_record::MemoryStreams::is_wrapper(source))
                    resource_stream(source, Stream::Move, resource_stream(source, Stream::Length));
                source = resource_stream(source, Stream::Snapshot);
            }
            entry.data = resource_bytes(source, !entry.serialized);
            if (entry.close) resource_stream(entry.source, Stream::Close);
        }
        const auto data = res::generate(record.table.entries);
        const auto bytes = resource_array(data);
        memory_streams_.span_io(bytes_, record.stream, Stream::WriteSpan, bytes, 0,
                                static_cast<uint32_t>(data.size()), 0, false);
        record.generated = true;
        record.names.clear();
        record.table.entries.clear();
    }

    void resource_close(uint32_t id, Location site) {
        namespace res = io_record::resources;
        auto& record = resource_record(id, site);
        if (record.closed) return;
        if (record.type == res::writer && !record.generated) resource_generate(record, site);
        if (record.reader) resource_close(record.reader, site);
        else if (record.stream) resource_stream(record.stream, io_record::StreamOp::Close);
        record.assembly = 0;
        record.objects.clear();
        record.closed = true;
    }

    Value resource_create(const Call& call, uint32_t source, Location site) {
        namespace res = io_record::resources;
        using Stream = io_record::StreamOp;
        if (resources_.size() >= 4096) site.error(7, "resource handle limit");
        const auto type = call.owner;
        ResourceRecord record;
        record.type = type;
        if (call.signature.parameters.front() == res::ireader) {
            if (!source) throw io_record::BadArgument{"System.ArgumentNullException", u"reader"};
            auto& other = resource_record(source, site);
            if (other.type != res::reader || other.closed) site.error(6, "System.InvalidOperationException");
            record.reader = source;
            resource_stream(other.stream, Stream::Move, other.table.last_end);
        } else {
            if (!source) throw io_record::BadArgument{"System.ArgumentNullException", u"stream"};
            record.stream = source;
            record.assembly = memory_streams_.source_assembly(source);
            const bool writing = type == res::writer;
            if (!resource_stream(source, writing ? Stream::CanWrite : Stream::CanRead))
                site.error(6, "System.ArgumentException");
            if (resource_stream(source, Stream::Position)) site.error(5, "resource stream must start at zero");
            if (!writing) {
                res::require_room(resource_size_, resource_stream(source, Stream::Length));
                const auto data = resource_bytes(resource_stream(source, Stream::Snapshot), false);
                record.table = res::parse(data);
                resource_entries_ += record.table.entries.size();
                if (resource_entries_ > res::max_entries) site.error(7, "resource entry limit");
                resource_stream(source, Stream::Move, type == res::set
                    ? record.table.last_end : record.table.directory_end);
            }
        }
        resources_.push_back(std::move(record));
        return {0x72010000u | static_cast<uint32_t>(resources_.size()), Kind::IoRecord};
    }

    void resource_add(ResourceRecord& record, io_record::resources::Op op,
                      const std::vector<Value>& args, Location site) {
        namespace res = io_record::resources;
        using Op = res::Op;
        if (!args[0].bits) throw io_record::BadArgument{"System.ArgumentNullException", u"name"};
        if (record.generated || record.closed) site.error(6, "System.InvalidOperationException");
        const auto& name = strings_.text(args[0].bits);
        auto& entries = record.table.entries;
        if (record.names.count(name)) site.error(6, "System.ArgumentException");
        if (resource_entries_ >= res::max_entries) site.error(7, "resource entry limit");
        resource_charge(name.size() * 2);
        const auto input = args[1];
        res::Entry entry;
        if (op == Op::Data) {
            if (!input.bits) throw io_record::BadArgument{"System.ArgumentNullException", u"typeName"};
            if (!args[2].bits) throw io_record::BadArgument{"System.ArgumentNullException", u"serializedData"};
            entry.code = res::type_code(strings_.text(input.bits));
            entry.serialized = true;
            entry.source = args[2].bits;
        } else if (input.bits) {
            if (op == Op::Bytes || op == Op::Stream) {
                entry.code = op == Op::Stream ? res::stream_code : res::bytes_code;
                entry.source = input.bits;
                // ResourceWriter takes the MemoryStream snapshot fast path:
                // only a general Stream wrapper honors closeAfterWrite.
                entry.close = args.size() == 3 && args[2].bits && io_record::MemoryStreams::is_wrapper(input.bits);
            } else if (op == Op::String || input.kind == Kind::String) {
                entry.code = res::string_code;
                entry.data = res::string_data(strings_.text(input.bits));
                resource_charge(entry.data.size());
            } else if (input.kind == Kind::Object && storage_.boxed(input.bits)) {
                entry.code = res::int_code;
                res::put(entry.data, static_cast<uint32_t>(storage_.unbox(input.bits)));
            } else site.error(5, "unsupported boxed resource");
        }
        record.names.emplace(name, std::u16string{});
        entries.emplace(name, std::move(entry));
        ++resource_entries_;
    }

    // Dynamic Type objects do not have caller-side TypeDef tokens. Keep only
    // owned metadata strings and non-reused handles in the invocation cache.
    // Reachability is determined by the live resource records, not this index.
    struct ResourceSource {
        uint32_t assembly;
        std::string key;
    };
    std::map<uint32_t, ResourceSource> resource_sources_;

    std::string_view resource_type_key(uint32_t id, uint32_t& assembly, Location site) {
        if (!PrivateImages::type(id) && !CoreClasses::projected(id)) {
            const auto name = plan_.resource_types.find(id);
            if (name == plan_.resource_types.end()) site.error(5, "unprojected resource source type");
            assembly = embedded_assembly;
            return name->second;
        }
        auto found = resource_sources_.find(id);
        if (found == resource_sources_.end()) {
            try {
                const auto source = PrivateImages::type(id) ? heap_.private_images.type_definition(id)
                    : core_classes_.type_definition(id, *plan_.image, heap_.domain.contexts);
                auto remaining = resource_manifest_remaining_;
                auto key = io_record::resources::type_key(source, remaining, site.token);
                found = resource_sources_.emplace(id, ResourceSource{source.assembly, std::move(key)}).first;
                resource_manifest_remaining_ = remaining;
            } catch (const metadata::ParseError& error) {
                site.error(error.status, error.reason);
            } catch (const ir::Error& error) {
                site.error(error.status, error.reason);
            }
        }
        assembly = found->second.assembly;
        return found->second.key;
    }

    Value resource_manager(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        namespace res = io_record::resources;
        using Op = res::Op;
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Create) {
            if (resources_.size() >= 4096) site.error(7, "resource handle limit");
            ResourceRecord item;
            item.type = res::manager;
            if (args.size() == 1) {
                if (!args[0].bits) throw io_record::BadArgument{"System.ArgumentNullException", u"resourceSource"};
                const auto key = resource_type_key(args[0].bits, item.assembly, site);
                item.base_name = domain_metadata_string(strings_, key);
            } else {
                if (!args[0].bits) throw io_record::BadArgument{"System.ArgumentNullException", u"baseName"};
                if (!args[1].bits) throw io_record::BadArgument{"System.ArgumentNullException", u"assembly"};
                item.assembly = args[1].bits;
                heap_.domain.contexts.image_of(item.assembly, *plan_.image);
                if (args.size() == 3 && args[2].bits) site.error(5, "custom resource sets unsupported");
                item.base_name = args[0].bits;
            }
            resources_.push_back(std::move(item));
            return {0x72010000u | static_cast<uint32_t>(resources_.size()), Kind::IoRecord};
        }
        site.nonnull(receiver);
        auto& item = resource_record(receiver.bits, site);
        if (item.type != res::manager) site.error(3, "invalid resource manager");
        if (op == Op::BaseName) return {item.base_name, Kind::String};
        if (op == Op::Ignore) return {item.ignore};
        if (op == Op::SetIgnore) {
            item.ignore = args[0].bits != 0;
            return {};
        }
        if (op == Op::Release) {
            if (item.cached_set) resource_close(item.cached_set, site);
            item.cached_set = 0;
            return {};
        }
        const bool set = op == Op::GetSet;
        if (!args[0].bits)
            throw io_record::BadArgument{"System.ArgumentNullException", set ? u"culture" : u"name"};
        auto id = item.cached_set;
        if (!id) {
            const auto name = strings_.create(strings_.text(item.base_name) + u".resources");
            const auto requester = item.assembly;
            auto file = resource_file(requester, name, site);
            // A resolver may allocate resource records or fill this cache
            // recursively. Never use the pre-callback vector reference again.
            id = resource_record(receiver.bits, site).cached_set;
            // GetResourceSet probes the invariant manifest first. If that
            // probe did not create a set, the normal lookup is independent
            // and may observe different handlers or a different result.
            if (!id && set && args[0].bits == 1 && (!args[1].bits || !file.assembly)) {
                file = resource_file(requester, name, site);
                id = resource_record(receiver.bits, site).cached_set;
            }
            if (!id) {
                if (!file.assembly) {
                    if (set && !args[2].bits) return {0, Kind::IoRecord};
                    site.error(6, "System.Resources.MissingManifestResourceException");
                }
                if (set && !args[1].bits) return {0, Kind::IoRecord};
                if (resources_.size() >= 4096) site.error(7, "resource handle limit");
                resource_charge(file.range.size);
                const auto& source = heap_.domain.contexts.image_of(file.assembly, *plan_.image);
                const auto begin = source.bytes.begin() + file.range.offset;
                ResourceRecord loaded;
                loaded.assembly = file.assembly;
                loaded.runtime_set = true;
                loaded.type = res::set;
                loaded.table = res::parse(res::Buffer(begin, begin + file.range.size));
                resource_entries_ += loaded.table.entries.size();
                if (resource_entries_ > res::max_entries) site.error(7, "resource entry limit");
                id = 0x72010000u | static_cast<uint32_t>(resources_.size() + 1);
                resources_.push_back(std::move(loaded));
                resource_record(receiver.bits, site).cached_set = id;
            }
        }
        if (set) return {id, Kind::IoRecord};
        const auto ignore = resource_record(receiver.bits, site).ignore;
        auto lookup = call;
        lookup.owner = res::set;
        return resource_call(lookup, {id, Kind::IoRecord}, {args[0], {ignore}}, site);
    }

    Value resource_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        namespace res = io_record::resources;
        using Op = res::Op;
        const auto op = static_cast<Op>(call.id);
        if (op == Op::ManifestStream) return resource_manifest_stream(receiver, args.at(0).bits, site);
        if (call.owner == res::manager) return resource_manager(call, receiver, args, site);
        if (op == Op::Create) return resource_create(call, args.at(0).bits, site);
        site.nonnull(receiver);
        auto& record = resource_record(receiver.bits, site);
        if (record.type != call.owner && !res::assignable(call.owner, record.type))
            site.error(3, "incorrect resource receiver");
        if (op == Op::Close) {
            resource_close(receiver.bits, site);
            return {};
        }
        if (record.type == res::writer) {
            if (op == Op::Generate) resource_generate(record, site);
            else resource_add(record, op, args, site);
            return {};
        }
        if (!args[0].bits) throw io_record::BadArgument{"System.ArgumentNullException", u"name"};
        if (record.closed) site.error(6, record.type == res::set
            ? "System.ObjectDisposedException" : "System.InvalidOperationException");
        const auto& entries = record.reader ? resource_record(record.reader, site).table.entries : record.table.entries;
        const auto& name = strings_.text(args[0].bits);
        auto it = entries.find(name);
        if (op == Op::ReadData) {
            if (it == entries.end()) site.error(6, "System.ArgumentException");
            for (size_t i = 1; i < 3; ++i) {
                if (args[i].kind != Kind::ReferenceAddress || !args[i].frame || args[i].read_only)
                    site.error(3, "invalid resource output");
            }
            const auto& entry = it->second;
            const auto id = resource_array(entry.data);
            const auto type = strings_.create(res::type_name(entry.code));
            resource_stream(record.stream, io_record::StreamOp::Move, entry.end);
            slot(args[1], site) = {type, Kind::String};
            slot(args[2], site) = {id, Kind::ByteArray};
            return {};
        }
        if (it == entries.end() && args.size() == 2 && args[1].bits) {
            if (record.names.empty()) {
                for (const auto& pair : entries) {
                    if (!record.names.emplace(pair.first, pair.first).second) {
                        record.names.clear();
                        site.error(6, "System.ArgumentException");
                    }
                }
            }
            const auto match = record.names.find(name);
            if (match != record.names.end()) it = entries.find(match->second);
        }
        if (it == entries.end() || it->second.code == res::null_code)
            return {0, call.signature.result.kind};
        if (const auto found = record.objects.find(it->first); found != record.objects.end()) {
            if (op == Op::GetString && found->second.kind != Kind::String)
                site.error(6, record.runtime_set ? "System.InvalidCastException" : "System.InvalidOperationException");
            return found->second;
        }
        const auto remember = [&](Value object) {
            record.objects.emplace(it->first, object);
            return object;
        };
        const auto& entry = it->second;
        if (entry.code == res::string_code)
            return remember({strings_.create(res::read_string(entry.data)), Kind::String});
        if (op == Op::GetString) site.error(6, "System.InvalidOperationException");
        if (entry.code == res::int_code) {
            res::Cursor cursor{entry.data, 0, entry.data.size()};
            if (entry.data.size() != 4) res::malformed();
            return remember({storage_.box(interp::signed_bits(cursor.word())), Kind::Object});
        }
        if (entry.code == res::bytes_code) {
            res::Cursor cursor{entry.data, 0, entry.data.size()};
            const auto length = cursor.word();
            if (length != entry.data.size() - 4) res::malformed();
            const auto array = bytes_.create(static_cast<int32_t>(length));
            for (uint32_t i = 0; i < length; ++i) bytes_.write(array, i, entry.data[i + 4]);
            if (resource_arrays_.size() >= res::max_entries) site.error(7, "resource array budget");
            const Value value{storage_.object(0), Kind::Object};
            resource_arrays_.emplace(value.bits, array);
            return record.runtime_set ? value : remember(value);
        }
        site.error(5, "unsupported resource object projection");
    }
