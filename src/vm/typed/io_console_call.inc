    // No process-global console or host handles. The embedding boundary owns
    // no terminal. Getters expose per-invocation null streams until redirected,
    // and only explicitly supplied streams can service a static read or write.
    Value console_call(const Call& call, const std::vector<Value>& args, Location site) {
        namespace redirects = io_record::console_io;
        const auto op = call.id & ~redirects::tag;
        if (op >= redirects::get && op < redirects::set) {
            const auto index = op - redirects::get;
            const auto handle = redirected_io_.at(index);
            if (handle) return {handle, Kind::IoRecord};
            return {index ? io_writers_.null_writer() : io_readers_.null_reader(), Kind::IoRecord};
        }
        if (op >= redirects::set && op < redirects::set + 3) {
            const auto index = op - redirects::set;
            const auto id = args.at(0).bits;
            if (!id) throw io_record::BadArgument{"System.ArgumentNullException",
                                                  index == 0 ? u"newIn" : index == 1 ? u"newOut" : u"newError"};
            redirected_io_.at(index) = io_record::TextStreams::is_text(id) ? text_streams_.sync(id) :
                                       index ? io_writers_.sync(id) : io_readers_.sync(id);
            return {};
        }
        const bool input = op == io_record::Read || op == io_record::Line;
        const auto id = redirected_io_[input ? 0 : 1];
        if (!id) throw StorageError{5, "console stream has not been redirected"};
        Call instance = call;
        instance.owner = input ? io_record::reader : io_record::writer;
        instance.signature.instance = true;
        instance.id = op;
        return builtin(instance, {id, Kind::IoRecord}, args, site);
    }
