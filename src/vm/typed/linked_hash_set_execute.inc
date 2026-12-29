// Included by execute.cpp alongside dictionary_lookup_execute.inc.
    struct HSWord {
        enum Role : uint8_t {
            Empty,
            I32,
            I64,
            F64,
            Null,
            String,
            Set,
            BucketsArr,
            EntriesArr,
            CallerArr,
            Enumerable,
            SeqIter,
            SetEnum,
            BitHelperVal,
            SpanVal,
            TupleVal,
            EntryVal,
            Comparer,
            Box,
            TypeHandle,
            RuntimeType,
            NativeHandle,
            FieldHandle,
            CharPtr,
            BucketRef,
            EntryRef,
            EntryValRef,
            SpanElemRef,
            ArgRef,
            LocalRef,
            EnumCurRef,
            OutRef,
            OutIntRef,
            Exception,
            Pointer,
            Self
        };
        Role role = Empty;
        uint64_t bits = 0;
        uint32_t aux = 0;
        uint32_t aux2 = 0;
        uint32_t aux3 = 0;
        uint32_t low() const { return static_cast<uint32_t>(bits); }
        int32_t i32() const { return interp::signed_bits(low()); }
    };

    struct HSSession {
        bool is_string = false;
        Value out_slot{};
        std::vector<std::shared_ptr<std::vector<int32_t>>> int_arrays;
        std::vector<std::shared_ptr<std::vector<IntLists::HashEntry>>> entry_arrays;
        struct SeqCursor {
            std::vector<uint32_t> items;
            size_t index = 0;
            uint32_t current = 0;
            bool disposed = false;
        };
        std::vector<SeqCursor> seq_iters;
        std::vector<HSWord*> out_slots;

        uint32_t track_int_array(std::shared_ptr<std::vector<int32_t>> arr) {
            if (!arr) return 0;
            for (size_t i = 0; i < int_arrays.size(); ++i)
                if (int_arrays[i].get() == arr.get()) return static_cast<uint32_t>(i + 1);
            int_arrays.push_back(std::move(arr));
            return static_cast<uint32_t>(int_arrays.size());
        }
        uint32_t track_entry_array(std::shared_ptr<std::vector<IntLists::HashEntry>> arr) {
            if (!arr) return 0;
            for (size_t i = 0; i < entry_arrays.size(); ++i)
                if (entry_arrays[i].get() == arr.get()) return static_cast<uint32_t>(i + 1);
            entry_arrays.push_back(std::move(arr));
            return static_cast<uint32_t>(entry_arrays.size());
        }
    };

    enum class HSEnumKind : uint32_t {
        HashSet = 1,
        IntArray = 2,
        IntList = 3,
        LinearInt = 4,
        IntQuery = 5,
        StringArray = 6,
        StringList = 7,
        SortedInt,
        SortedReverseInt
    };

    static constexpr uint32_t string_hash_set_tag = 0x53480001u;

    HSWord hs_enumerable_word(Value v, bool is_string, Location site) {
        if (!v.bits || v.kind == Kind::Null) return {HSWord::Null, 0};
        if (is_string) {
            if (v.kind == Kind::StringList && v.index == string_hash_set_tag)
                return {HSWord::Set, v.bits, static_cast<uint32_t>(HSEnumKind::HashSet)};
            if (v.kind == Kind::StringArray)
                return {HSWord::Enumerable, v.bits, static_cast<uint32_t>(HSEnumKind::StringArray)};
            if (v.kind == Kind::StringList && v.index != string_hash_set_tag)
                return {HSWord::Enumerable, v.bits, static_cast<uint32_t>(HSEnumKind::StringList)};
            site.error(5, "unsupported HashSet<string> enumerable operand");
        }
        if (v.kind == Kind::IntHashSet)
            return {HSWord::Set, v.bits, static_cast<uint32_t>(HSEnumKind::HashSet)};
        if (v.kind == Kind::Array)
            return {HSWord::Enumerable, v.bits, static_cast<uint32_t>(HSEnumKind::IntArray)};
        if (v.kind == Kind::IntList)
            return {HSWord::Enumerable, v.bits, static_cast<uint32_t>(HSEnumKind::IntList)};
        if (v.kind == Kind::SortedSet || v.kind == Kind::SortedSetReverse) {
            const auto tag = storage_.type(v.bits);
            if (v.kind == Kind::SortedSet && (tag == sorted_set_int_tag || tag == sorted_subset_int_tag))
                return {HSWord::Enumerable, v.bits, static_cast<uint32_t>(HSEnumKind::SortedInt)};
            if (v.kind == Kind::SortedSetReverse && tag == sorted_rev_int_tag)
                return {HSWord::Enumerable, v.bits, static_cast<uint32_t>(HSEnumKind::SortedReverseInt)};
            site.error(3, "invalid SortedSet<int> enumerable handle");
        }
        if (linear_container(v.kind))
            return {HSWord::Enumerable, v.bits, static_cast<uint32_t>(HSEnumKind::LinearInt),
                    static_cast<uint32_t>(v.kind)};
        if (v.kind == Kind::IntEnumerable)
            return {HSWord::Enumerable, v.bits, static_cast<uint32_t>(HSEnumKind::IntQuery)};
        site.error(5, "unsupported HashSet<int> enumerable operand");
    }

    bool hs_is_icollection(const HSWord& w) const {
        if (w.role == HSWord::Set && w.bits) return true;
        if (w.role != HSWord::Enumerable || !w.bits) return false;
        switch (static_cast<HSEnumKind>(w.aux)) {
        case HSEnumKind::SortedInt:
        case HSEnumKind::IntArray:
        case HSEnumKind::IntList:
        case HSEnumKind::StringArray:
        case HSEnumKind::StringList:
            return true;
        case HSEnumKind::LinearInt: {
            const auto k = static_cast<Kind>(w.aux2);
            return k != Kind::IntStack && k != Kind::IntQueue;
        }
        case HSEnumKind::IntQuery:
            return int_queries_.collection(w.low());
        default:
            return false;
        }
    }

    int32_t hs_icollection_count(const HSWord& w, Location site) {
        if (w.role == HSWord::Set && w.bits) {
            const auto& h = int_lists_.hash_table(w.low());
            return h.entry_count - h.free_count;
        }
        if (w.role != HSWord::Enumerable || !w.bits) site.error(6, "System.NullReferenceException");
        switch (static_cast<HSEnumKind>(w.aux)) {
        case HSEnumKind::SortedInt: {
            // A live view may need to refresh its count through TreeSubSet.VersionCheck.
            using namespace sorted_set_exec;
            const auto* graph = plan_.dependencies ? plan_.dependencies->sorted_set_graph(8u) : nullptr;
            if (!graph) site.error(3, "missing SortedSet<int> graph for hash source");
            if (frames_.size() >= depth_) site.error(7, "SortedSet count call depth limit");
            SortedSetRunner runner{*graph, storage_, strings_, int_lists_, remaining_,
                                   depth_ - static_cast<uint32_t>(frames_.size()), {}};
            try {
                return runner.run_frame(LinkedSortedSet::SetGetCount, {SVal::gc_ref(w.low())}).s32();
            } catch (const RaisedExc& ex) {
                site.error(6, ex.data.reason);
            }
        }
        case HSEnumKind::IntArray: return storage_.length(w.low());
        case HSEnumKind::IntList: return int_lists_.length(w.low());
        case HSEnumKind::LinearInt: return int_lists_.linear_length(w.low());
        case HSEnumKind::StringArray:
        case HSEnumKind::StringList:
            return strings_.array_length(w.low());
        case HSEnumKind::IntQuery: {
            try {
                return static_cast<int32_t>(sequence_query({w.low(), Kind::IntEnumerable}, site).to_array().size());
            } catch (const linq::QueryError& error) {
                site.error(6, error.type);
            }
        }
        default: site.error(3, "invalid HashSet collection count");
        }
    }

    uint32_t hs_open_seq_iter(HSSession& session, const HSWord& src, Location site) {
        if ((src.role != HSWord::Set && src.role != HSWord::Enumerable) || !src.bits)
            site.error(6, "System.NullReferenceException");
        HSSession::SeqCursor cur;
        if (src.role == HSWord::Set) {
            const auto& h = int_lists_.hash_table(src.low());
            if (h.entries) {
                for (int32_t i = 0; i < h.entry_count; ++i) {
                    const auto& e = (*h.entries)[static_cast<size_t>(i)];
                    if (e.next >= -1) cur.items.push_back(e.value);
                }
            }
        } else {
            switch (static_cast<HSEnumKind>(src.aux)) {
            case HSEnumKind::SortedInt:
            case HSEnumKind::SortedReverseInt: {
                const auto kind = static_cast<HSEnumKind>(src.aux) == HSEnumKind::SortedInt
                    ? Kind::SortedSet : Kind::SortedSetReverse;
                const auto items = materialize_sorted_int_sequence({src.low(), kind}, site);
                cur.items.reserve(items.size());
                for (int32_t item : items) cur.items.push_back(static_cast<uint32_t>(item));
                break;
            }
            case HSEnumKind::IntArray: {
                const auto n = storage_.length(src.low());
                cur.items.reserve(static_cast<size_t>(n));
                for (int32_t i = 0; i < n; ++i)
                    cur.items.push_back(static_cast<uint32_t>(storage_.element(src.low(), i)));
                break;
            }
            case HSEnumKind::IntList: {
                const auto n = int_lists_.length(src.low());
                cur.items.reserve(static_cast<size_t>(n));
                for (int32_t i = 0; i < n; ++i)
                    cur.items.push_back(static_cast<uint32_t>(int_lists_.item(src.low(), i)));
                break;
            }
            case HSEnumKind::LinearInt: {
                const auto k = static_cast<Kind>(src.aux2);
                const auto n = int_lists_.linear_length(src.low());
                cur.items.reserve(static_cast<size_t>(n));
                for (int32_t i = 0; i < n; ++i)
                    cur.items.push_back(static_cast<uint32_t>(int_lists_.linear_item(k, src.low(), i)));
                break;
            }
            case HSEnumKind::IntQuery: {
                try {
                    const auto vals = sequence_query({src.low(), Kind::IntEnumerable}, site).to_array();
                    cur.items.reserve(vals.size());
                    for (int32_t v : vals) cur.items.push_back(static_cast<uint32_t>(v));
                } catch (const linq::QueryError& error) {
                    site.error(6, error.type);
                }
                break;
            }
            case HSEnumKind::StringArray:
            case HSEnumKind::StringList: {
                const auto n = strings_.array_length(src.low());
                cur.items.reserve(static_cast<size_t>(n));
                for (int32_t i = 0; i < n; ++i) cur.items.push_back(strings_.element(src.low(), i));
                break;
            }
            default:
                site.error(3, "unsupported HashSet sequence enumerator");
            }
        }
        session.seq_iters.push_back(std::move(cur));
        return static_cast<uint32_t>(session.seq_iters.size());
    }

    std::u16string hs_format_arg(const HSWord& w, Location site) const {
        if (w.role == HSWord::String) return w.bits ? strings_.text(w.low()) : std::u16string{};
        if (w.role == HSWord::Null) return {};
        if (w.role == HSWord::Box) {
            if (w.aux == 1) return w.bits ? strings_.text(w.low()) : std::u16string{};
            const auto s = std::to_string(interp::signed_bits(w.low()));
            return std::u16string(s.begin(), s.end());
        }
        if (w.role == HSWord::I32) {
            const auto s = std::to_string(w.i32());
            return std::u16string(s.begin(), s.end());
        }
        site.error(3, "unsupported HashSet format argument");
    }

    std::u16string hs_format_string(const std::u16string& fmt, const std::vector<std::u16string>& parts) const {
        std::u16string out;
        for (size_t i = 0; i < fmt.size(); ++i) {
            if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 2] == u'}' &&
                fmt[i + 1] >= u'0' && fmt[i + 1] <= u'9') {
                const auto idx = static_cast<size_t>(fmt[i + 1] - u'0');
                if (idx < parts.size()) out += parts[idx];
                i += 2;
                continue;
            }
            out.push_back(fmt[i]);
        }
        return out;
    }

    HSWord hash_set_service(const LinkedHashSet& graph, LinkedHashSet::Target target, HSSession& session,
                            const std::array<HSWord, 4>& args, Location site) {
        using HS = LinkedHashSet;
        using W = HSWord;
        switch (target) {
        case HS::SvcUnsafeAsRef:
            if (args[0].role != W::Pointer || args[0].bits != 0) site.error(3, "invalid HashSet Unsafe.AsRef");
            return {W::BucketRef, 0, 0};
        case HS::SvcCreateSpan:
            if (args[0].role != W::FieldHandle) site.error(3, "invalid HashSet CreateSpan field handle");
            return {W::SpanVal, 0, 0, static_cast<uint32_t>(graph.primes.size())};
        case HS::SvcIsRefOrContainsRef:
            return {W::I32, session.is_string ? 1u : 0u};
        case HS::SvcArrayClearAll: {
            const auto& arr = args[0];
            if (arr.role == W::BucketsArr && arr.bits) {
                auto& v = *session.int_arrays.at(arr.low() - 1);
                std::fill(v.begin(), v.end(), 0);
            } else if (arr.role == W::EntriesArr && arr.bits) {
                auto& v = *session.entry_arrays.at(arr.low() - 1);
                std::fill(v.begin(), v.end(), IntLists::HashEntry{});
            } else {
                site.error(3, "invalid HashSet Array.Clear");
            }
            return {};
        }
        case HS::SvcArrayClearRange: {
            const auto& arr = args[0];
            const auto idx = args[1].i32();
            const auto len = args[2].i32();
            if (idx < 0 || len < 0) site.error(6, "System.IndexOutOfRangeException");
            if (arr.role == W::EntriesArr && arr.bits) {
                auto& v = *session.entry_arrays.at(arr.low() - 1);
                if (static_cast<size_t>(idx) + static_cast<size_t>(len) > v.size())
                    site.error(6, "System.IndexOutOfRangeException");
                for (int32_t i = 0; i < len; ++i) v[static_cast<size_t>(idx + i)] = IntLists::HashEntry{};
            } else if (arr.role == W::BucketsArr && arr.bits) {
                auto& v = *session.int_arrays.at(arr.low() - 1);
                if (static_cast<size_t>(idx) + static_cast<size_t>(len) > v.size())
                    site.error(6, "System.IndexOutOfRangeException");
                for (int32_t i = 0; i < len; ++i) v[static_cast<size_t>(idx + i)] = 0;
            } else {
                site.error(3, "invalid HashSet Array.Clear range");
            }
            return {};
        }
        case HS::SvcArrayCopy: {
            if (args[0].role != W::EntriesArr || args[1].role != W::EntriesArr || !args[0].bits || !args[1].bits)
                site.error(3, "invalid HashSet Array.Copy");
            const auto& src = *session.entry_arrays.at(args[0].low() - 1);
            auto& dst = *session.entry_arrays.at(args[1].low() - 1);
            const auto len = args[2].i32();
            if (len < 0 || static_cast<size_t>(len) > src.size() || static_cast<size_t>(len) > dst.size())
                site.error(6, "System.ArgumentException");
            for (int32_t i = 0; i < len; ++i) dst[static_cast<size_t>(i)] = src[static_cast<size_t>(i)];
            return {};
        }
        case HS::SvcArrayClone: {
            if (args[0].role == W::BucketsArr && args[0].bits) {
                const auto& src = *session.int_arrays.at(args[0].low() - 1);
                const auto n = static_cast<uint32_t>(src.size());
                int_lists_.hash_charge(0, n);
                int_lists_.hash_charge(n, 0);
                auto copy = std::make_shared<std::vector<int32_t>>(src);
                return {W::BucketsArr, session.track_int_array(std::move(copy))};
            }
            if (args[0].role == W::EntriesArr && args[0].bits) {
                const auto& src = *session.entry_arrays.at(args[0].low() - 1);
                const auto n = static_cast<uint32_t>(src.size());
                int_lists_.hash_charge(0, n);
                int_lists_.hash_charge(n, 0);
                auto copy = std::make_shared<std::vector<IntLists::HashEntry>>(src);
                return {W::EntriesArr, session.track_entry_array(std::move(copy))};
            }
            site.error(3, "invalid HashSet Array.Clone");
        }
        case HS::SvcStringEquals: {
            const uint32_t a = args[0].role == W::String ? args[0].low() : 0u;
            const uint32_t b = args[1].role == W::String ? args[1].low() : 0u;
            if (a == b) return {W::I32, 1u};
            if (!a || !b) return {W::I32, 0u};
            return {W::I32, strings_.text(a) == strings_.text(b) ? 1u : 0u};
        }
        case HS::SvcStringLength: {
            if (args[0].role != W::String || !args[0].bits) site.error(6, "System.NullReferenceException");
            return {W::I32, static_cast<uint32_t>(strings_.text(args[0].low()).size())};
        }
        case HS::SvcStringComparerOrdinal:
            return {W::Comparer, 4u};
        case HS::SvcStringComparerOrdinalIgnoreCase:
            return {W::Comparer, 5u};
        case HS::SvcSpanCtor: {
            // new Span<int>(void* ptr, int length)
            if (args[1].role != W::Pointer || !args[1].bits) site.error(3, "invalid HashSet Span pointer");
            const auto len = args[2].i32();
            if (len < 0 || static_cast<uint32_t>(len) * 4u > args[1].aux)
                site.error(6, "System.ArgumentOutOfRangeException");
            return {W::SpanVal, args[1].bits, 0u, static_cast<uint32_t>(len)};
        }
        case HS::SvcSpanImplicitArray: {
            if (args[0].role == W::Null || !args[0].bits) return {W::SpanVal, 0u, 0u, 0u};
            if (args[0].role != W::BucketsArr) site.error(3, "invalid HashSet Span implicit array");
            const auto& v = *session.int_arrays.at(args[0].low() - 1);
            return {W::SpanVal, args[0].bits, 0u, static_cast<uint32_t>(v.size())};
        }
        case HS::SvcSpanSlice: {
            const auto& s = args[0];
            if (s.role != W::SpanVal) site.error(3, "invalid HashSet Span.Slice");
            const auto start = static_cast<uint32_t>(args[1].i32());
            const auto len = static_cast<uint32_t>(args[2].i32());
            if (args[1].i32() < 0 || args[2].i32() < 0 || start > s.aux2 || len > s.aux2 - start)
                site.error(6, "System.ArgumentOutOfRangeException");
            return {W::SpanVal, s.bits, s.aux + start, len};
        }
        case HS::SvcSpanClear: {
            const auto& s = args[0];
            if (s.role != W::SpanVal) site.error(3, "invalid HashSet Span.Clear");
            if (s.bits && s.aux2) {
                auto& v = *session.int_arrays.at(s.low() - 1);
                for (uint32_t i = 0; i < s.aux2; ++i) v.at(static_cast<size_t>(s.aux + i)) = 0;
            }
            return {};
        }
        case HS::SvcSpanLength:
        case HS::SvcRoSpanLength:
            if (args[0].role != W::SpanVal) site.error(3, "invalid HashSet Span.Length");
            return {W::I32, args[0].aux2};
        case HS::SvcSpanItem:
        case HS::SvcRoSpanItem: {
            const auto& s = args[0];
            if (s.role != W::SpanVal) site.error(3, "invalid HashSet Span.Item");
            const auto idx = static_cast<uint32_t>(args[1].i32());
            if (args[1].i32() < 0 || idx >= s.aux2) site.error(6, "System.IndexOutOfRangeException");
            return {W::SpanElemRef, s.bits, s.aux + idx};
        }
        case HS::SvcSpanToRo:
            if (args[0].role != W::SpanVal) site.error(3, "invalid HashSet Span->ROSpan");
            return args[0];
        case HS::SvcTupleCtor:
            return {W::TupleVal, args[1].low(), args[2].low()};
        case HS::SvcSrGetResourceString:
            if (args[0].role != W::String || !args[0].bits) site.error(3, "invalid HashSet SR key");
            return {W::String, linked_resource_id(*graph.module, graph.module->image, args[0].low(), site)};
        case HS::SvcSrFormat2: {
            if (args[0].role != W::String || !args[0].bits) site.error(3, "invalid HashSet SR.Format2");
            const auto out = hs_format_string(strings_.text(args[0].low()),
                                              {hs_format_arg(args[1], site), hs_format_arg(args[2], site)});
            return {W::String, strings_.create(out)};
        }
        case HS::SvcSrFormat3: {
            if (args[0].role != W::String || !args[0].bits) site.error(3, "invalid HashSet SR.Format3");
            const auto out = hs_format_string(strings_.text(args[0].low()),
                                              {hs_format_arg(args[1], site), hs_format_arg(args[2], site),
                                               hs_format_arg(args[3], site)});
            return {W::String, strings_.create(out)};
        }
        case HS::SvcNewArgNull: {
            const auto id = exception_id("System.ArgumentNullException", site);
            auto& e = exception_types_.at(id - 1);
            e.arity = 1;
            e.parameter = args[1].role == W::String ? args[1].low() : 0u;
            e.original = linked_resource_id(*graph.module, graph.module->image,
                                            strings_.symbol(u"ArgumentNull_Generic"), site);
            e.message = exception_text(strings_, "System.ArgumentNullException", e.original, e.parameter, 0);
            return {W::Exception, id};
        }
        case HS::SvcNewArgOutOfRange1: {
            const auto id = exception_id("System.ArgumentOutOfRangeException", site);
            auto& e = exception_types_.at(id - 1);
            e.arity = 1;
            e.parameter = args[1].role == W::String ? args[1].low() : 0u;
            e.original = linked_resource_id(*graph.module, graph.module->image,
                                            strings_.symbol(u"Arg_ArgumentOutOfRangeException"), site);
            e.message = exception_text(strings_, "System.ArgumentOutOfRangeException", e.original, e.parameter, 0);
            return {W::Exception, id};
        }
        case HS::SvcNewArgOutOfRange3: {
            const auto id = exception_id("System.ArgumentOutOfRangeException", site);
            auto& e = exception_types_.at(id - 1);
            e.arity = 3;
            e.parameter = args[1].role == W::String ? args[1].low() : 0u;
            e.original = args[3].role == W::String ? args[3].low() : 0u;
            uint32_t actual_text = 0;
            if (args[2].role == W::Box && args[2].aux == 0) {
                e.actual = {storage_.box(interp::signed_bits(args[2].low())), Kind::Object};
                actual_text = integer_text(strings_, args[2].low());
            }
            e.message = exception_text(strings_, "System.ArgumentOutOfRangeException",
                                       e.original, e.parameter, actual_text);
            return {W::Exception, id};
        }
        case HS::SvcNewArg: {
            const auto id = exception_id("System.ArgumentException", site);
            auto& e = exception_types_.at(id - 1);
            e.arity = 1;
            e.message = args[1].role == W::String ? args[1].low() : 0u;
            return {W::Exception, id};
        }
        case HS::SvcNewInvalidOp: {
            const auto id = exception_id("System.InvalidOperationException", site);
            auto& e = exception_types_.at(id - 1);
            e.arity = 1;
            e.message = args[1].role == W::String ? args[1].low() : 0u;
            return {W::Exception, id};
        }
        case HS::SvcMathSqrt: {
            double v = 0.0;
            std::memcpy(&v, &args[0].bits, sizeof(double));
            const double r = std::sqrt(v);
            uint64_t rb = 0;
            std::memcpy(&rb, &r, sizeof(double));
            return {W::F64, rb};
        }
        case HS::SvcSeqGetEnumerator:
            return {W::SeqIter, hs_open_seq_iter(session, args[0], site)};
        case HS::SvcSeqMoveNext: {
            if (args[0].role != W::SeqIter || !args[0].bits) site.error(6, "System.NullReferenceException");
            auto& cur = session.seq_iters.at(args[0].low() - 1);
            if (cur.index < cur.items.size()) {
                cur.current = cur.items[cur.index++];
                return {W::I32, 1u};
            }
            cur.current = 0;
            return {W::I32, 0u};
        }
        case HS::SvcSeqCurrent: {
            if (args[0].role != W::SeqIter || !args[0].bits) site.error(6, "System.NullReferenceException");
            const auto& cur = session.seq_iters.at(args[0].low() - 1);
            if (session.is_string) return cur.current ? W{W::String, cur.current} : W{W::Null, 0};
            return {W::I32, cur.current};
        }
        case HS::SvcSeqDispose: {
            if (args[0].role == W::SeqIter && args[0].bits)
                session.seq_iters.at(args[0].low() - 1).disposed = true;
            return {};
        }
        case HS::SvcSeqCount:
            return {W::I32, static_cast<uint32_t>(hs_icollection_count(args[0], site))};
        default:
            site.error(5, "unsupported HashSet CoreLib path");
        }
    }

    HSWord hash_set_body(const LinkedHashSet& graph, LinkedHashSet::Target target, HSSession& session,
                         std::array<HSWord, 4>& args, uint32_t depth, Location site) {
        using HS = LinkedHashSet;
        using W = HSWord;
        if (!depth) site.error(7, "HashSet call depth exhausted");
        const auto& body = graph.bodies[target];
        W stack[12]{};
        size_t sp = 0;
        std::array<W, 12> locals{};
        W constructed{};

        const auto push = [&](W w) {
            if (sp >= 12 || w.role == W::Empty) site.error(3, "invalid HashSet evaluation stack push");
            stack[sp++] = w;
        };
        const auto pop = [&]() {
            if (!sp) site.error(3, "invalid HashSet evaluation stack pop");
            return stack[--sp];
        };
        const auto truth = [&](const W& w) -> bool {
            switch (w.role) {
            case W::Null: return false;
            case W::Box:
                return w.aux == 0 || w.bits != 0;
            case W::I32:
            case W::I64:
            case W::String:
            case W::Set:
            case W::BucketsArr:
            case W::EntriesArr:
            case W::CallerArr:
            case W::Enumerable:
            case W::SeqIter:
            case W::Comparer:
            case W::RuntimeType:
            case W::Pointer:
                return w.bits != 0;
            default:
                site.error(3, "invalid HashSet branch condition");
            }
        };
        const auto read_t = [&](const W& w) -> uint32_t {
            if (session.is_string) {
                if (w.role == W::Null) return 0u;
                if (w.role == W::String) return w.low();
                site.error(3, "expected HashSet<string> element");
            }
            if (w.role != W::I32) site.error(3, "expected HashSet<int> element");
            return w.low();
        };
        const auto make_t = [&](uint32_t raw) -> W {
            if (session.is_string) return raw ? W{W::String, raw} : W{W::Null, 0};
            return {W::I32, raw};
        };
        const auto resolve_slot = [&](const W& ref) -> W& {
            if (ref.role == W::ArgRef) return args.at(ref.low());
            if (ref.role == W::LocalRef) return locals.at(ref.low());
            site.error(3, "invalid HashSet slot reference");
        };

        // Finally handler state for leave/endfinally and exception unwind
        bool in_finally = false;
        size_t leave_target = 0;
        std::exception_ptr pending_exc;
        const auto find_finally = [&](size_t pc) -> const Handler* {
            for (const auto& h : body.fn.handlers) {
                if (!h.catch_type && h.filter == UINT32_MAX && !h.fault && pc >= h.begin && pc < h.end)
                    return &h;
            }
            return nullptr;
        };

        for (size_t pc = 0; pc < body.fn.code.size();) {
            if (!remaining_) site.error(7, "HashSet instruction budget exhausted");
            --remaining_;
            const size_t cur_pc = pc;
            const auto& ins = body.fn.code[pc++];
            const auto& meta = body.sites[cur_pc];
            try {
                switch (ins.op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                    push(args.at(ins.operand));
                    break;
                case 0x0f:
                    push({W::ArgRef, ins.operand});
                    break;
                case 0x10:
                    args.at(ins.operand) = pop();
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                    push(locals.at(ins.operand));
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                    locals.at(ins.operand) = pop();
                    break;
                case 0x12:
                    push({W::LocalRef, ins.operand});
                    break;
                case 0x14:
                    push({W::Null, 0});
                    break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                case 0x1f: case 0x20:
                    push({W::I32, ins.operand});
                    break;
                case 0x25: {
                    if (!sp) site.error(3, "empty HashSet dup");
                    push(stack[sp - 1]);
                    break;
                }
                case 0x26:
                    pop();
                    break;
                case 0x28: case 0x6f: case 0x73: {
                    const auto child = meta.call;
                    if (child >= HS::Size || !graph.bodies[child].fn.method)
                        site.error(5, "unbound HashSet CoreLib call");
                    const auto& cbody = graph.bodies[child];
                    const bool is_new = ins.op == 0x73;
                    const uint32_t take_n = cbody.param_count - (is_new ? 1u : 0u);
                    if (take_n > sp || cbody.param_count > 4u)
                        site.error(3, "invalid HashSet call arity");
                    std::array<W, 4> cargs{};
                    for (uint32_t i = take_n; i > 0; --i) cargs[i - 1 + (is_new ? 1u : 0u)] = pop();
                    if (is_new) cargs[0] = {W::Self, 0};

                    // Dereference ArgRef/LocalRef receivers for value-type methods where appropriate
                    // (except Enumerator/BitHelper/Span/Int32 methods that mutate or read byref).
                    const bool mutates_struct =
                        child == HS::EnumCtor || child == HS::EnumMoveNext || child == HS::EnumCurrent ||
                        child == HS::EnumDispose || child == HS::BitHelperCtor || child == HS::BitHelperMarkBit ||
                        child == HS::BitHelperIsMarked || child == HS::SvcSpanClear ||
                        child == HS::SvcSpanSlice || child == HS::SvcSpanLength || child == HS::SvcSpanItem ||
                        child == HS::SvcRoSpanLength || child == HS::SvcRoSpanItem ||
                        child == HS::TypeHandleIsTypeDesc || child == HS::TypeHandleAsMethodTable ||
                        child == HS::TypeHandleCtor;
                    if (mutates_struct && !is_new &&
                        (cargs[0].role == W::ArgRef || cargs[0].role == W::LocalRef)) {
                        if (child == HS::SvcSpanClear || child == HS::SvcSpanSlice || child == HS::SvcSpanLength ||
                            child == HS::SvcSpanItem || child == HS::SvcRoSpanLength || child == HS::SvcRoSpanItem ||
                            child == HS::TypeHandleIsTypeDesc || child == HS::TypeHandleAsMethodTable) {
                            cargs[0] = resolve_slot(cargs[0]);
                        }
                    }

                    // For callvirt (without constrained.) check non-null receiver
                    if (ins.op == 0x6f && !ins.constraint) {
                        if (cargs[0].role == W::Null || !cargs[0].bits)
                            site.error(6, "System.NullReferenceException");
                    }

                    // Special case: EqualityComparer<string>.get_Default vs EqualityComparer<T>.get_Default
                    if (child == HS::EqDefault) {
                        const bool force_str = (meta.flags & 2u) != 0;
                        cargs[0] = {W::I32, (force_str || session.is_string) ? 1u : 0u};
                    }

                    const bool is_svc = child >= HS::FirstService;
                    if (!is_svc && depth <= 1) site.error(7, "HashSet nested call depth");
#ifdef NOVACLR_BCL_AUDIT
                    const auto& parent = *body.fn.method;
                    const auto& callee = *cbody.fn.method;
                    const auto* digest = graph.module->image.sha256.data();
                    const auto emit = [&](const char* action) {
                        priority_linked(digest, parent.token, ins.il, ins.operand, digest, callee.token,
                                        callee.type.c_str(), callee.name.c_str(), action);
                    };
                    trace_site(graph.module->image, parent, ins.il, ins.op, ins.operand);
                    emit(is_svc ? "service" : "enter");
#endif
                    if (is_svc) {
                        W* svc_ctor_dst = nullptr;
                        if (!is_new && (child == HS::SvcSpanCtor || child == HS::SvcTupleCtor) &&
                            (cargs[0].role == W::ArgRef || cargs[0].role == W::LocalRef)) {
                            svc_ctor_dst = &resolve_slot(cargs[0]);
                        }
                        const auto res = hash_set_service(graph, child, session, cargs, site);
                        if (svc_ctor_dst) *svc_ctor_dst = res;
                        else if (is_new || cbody.returns) push(res);
                        break;
                    }
                    // Resolve receiver slot byref for Enumerator/BitHelper/TypeHandle/Int32 calls
                    W* ref_receiver = nullptr;
                    const bool is_val_ctor =
                        child == HS::EnumCtor || child == HS::BitHelperCtor || child == HS::TypeHandleCtor;
                    if (!is_new && (cargs[0].role == W::ArgRef || cargs[0].role == W::LocalRef) &&
                        (is_val_ctor || child == HS::EnumMoveNext || child == HS::EnumCurrent ||
                         child == HS::EnumDispose || child == HS::BitHelperMarkBit ||
                         child == HS::BitHelperIsMarked)) {
                        ref_receiver = &resolve_slot(cargs[0]);
                        if (!is_val_ctor) cargs[0] = *ref_receiver;
                    }
                    // Resolve value-type `ref int` receiver for IntEquals / IntCompareTo / IntGetHashCode
                    if (!is_new && (child == HS::IntEquals || child == HS::IntGetHashCode ||
                                    child == HS::IntCompareTo) &&
                        (cargs[0].role == W::ArgRef || cargs[0].role == W::LocalRef)) {
                        const auto& val = resolve_slot(cargs[0]);
                        cargs[0] = {W::I32, val.low()};
                    }
                    bool pushed_out = false;
                    if (child == HS::AddIfNotPresent &&
                        (cargs[2].role == W::LocalRef || cargs[2].role == W::ArgRef)) {
                        session.out_slots.push_back(&resolve_slot(cargs[2]));
                        cargs[2] = {W::OutIntRef, static_cast<uint32_t>(session.out_slots.size())};
                        pushed_out = true;
                    }
#ifdef NOVACLR_BCL_AUDIT
                    try {
#endif
                        const auto res = hash_set_body(graph, child, session, cargs, depth - 1, site);
                        if (pushed_out) session.out_slots.pop_back();
                        if (ref_receiver) *ref_receiver = is_val_ctor ? res : cargs[0];
                        if (is_new || cbody.returns) push(res);
#ifdef NOVACLR_BCL_AUDIT
                    } catch (...) {
                        if (pushed_out) session.out_slots.pop_back();
                        emit("unwind");
                        throw;
                    }
                    emit("return");
#endif
                    break;
                }
                case 0x2a: {
                    if (body.is_ctor) {
                        if (sp) site.error(3, "non-empty HashSet ctor return");
                        if (target == HS::EnumCtor || target == HS::BitHelperCtor || target == HS::TypeHandleCtor)
                            return constructed;
                        return {};
                    }
                    if (!body.returns) {
                        if (sp) site.error(3, "unexpected HashSet void return value");
                        return {};
                    }
                    if (sp != 1) site.error(3, "invalid HashSet return stack depth");
                    return pop();
                }
                case 0x2b: case 0x38:
                    pc = ins.target;
                    break;
                case 0x2c: case 0x39:
                    if (!truth(pop())) pc = ins.target;
                    break;
                case 0x2d: case 0x3a:
                    if (truth(pop())) pc = ins.target;
                    break;
                case 0x2e: case 0x3b: { // beq
                    const auto r = pop(), l = pop();
                    if (l.bits == r.bits) pc = ins.target;
                    break;
                }
                case 0x2f: case 0x3c: { // bge
                    const auto r = pop().i32(), l = pop().i32();
                    if (l >= r) pc = ins.target;
                    break;
                }
                case 0x30: case 0x3d: { // bgt
                    const auto r = pop().i32(), l = pop().i32();
                    if (l > r) pc = ins.target;
                    break;
                }
                case 0x31: case 0x3e: { // ble
                    const auto r = pop().i32(), l = pop().i32();
                    if (l <= r) pc = ins.target;
                    break;
                }
                case 0x32: case 0x3f: { // blt
                    const auto r = pop().i32(), l = pop().i32();
                    if (l < r) pc = ins.target;
                    break;
                }
                case 0x33: case 0x40: { // bne.un
                    const auto r = pop(), l = pop();
                    if (l.bits != r.bits) pc = ins.target;
                    break;
                }
                case 0x34: case 0x41: { // bge.un
                    const auto r = pop().low(), l = pop().low();
                    if (l >= r) pc = ins.target;
                    break;
                }
                case 0x35: case 0x42: { // bgt.un
                    const auto r = pop().low(), l = pop().low();
                    if (l > r) pc = ins.target;
                    break;
                }
                case 0x36: case 0x43: { // ble.un
                    const auto r = pop().low(), l = pop().low();
                    if (l <= r) pc = ins.target;
                    break;
                }
                case 0x37: case 0x44: { // blt.un
                    const auto r = pop().low(), l = pop().low();
                    if (l < r) pc = ins.target;
                    break;
                }
                case 0x45: { // switch
                    const auto idx = pop().low();
                    if (idx < ins.targets.size()) pc = ins.targets[idx];
                    break;
                }
                case 0x4a: case 0x4b: { // ldind.i4, ldind.u4
                    const auto ref = pop();
                    if (ref.role == W::BucketRef) {
                        if (!ref.bits) site.error(6, "System.NullReferenceException");
                        const auto& v = *session.int_arrays.at(ref.low() - 1);
                        push({W::I32, static_cast<uint32_t>(v.at(ref.aux))});
                    } else if (ref.role == W::SpanElemRef) {
                        const int32_t val = ref.bits == 0
                            ? graph.primes.at(ref.aux)
                            : session.int_arrays.at(ref.low() - 1)->at(ref.aux);
                        push({W::I32, static_cast<uint32_t>(val)});
                    } else if (ref.role == W::CharPtr) {
                        const auto& text = strings_.text(ref.low());
                        const size_t cidx = ref.aux / 2u;
                        const uint32_t c0 = cidx < text.size() ? static_cast<uint32_t>(text[cidx]) : 0u;
                        const uint32_t c1 = cidx + 1u < text.size() ? static_cast<uint32_t>(text[cidx + 1u]) : 0u;
                        push({W::I32, c0 | (c1 << 16)});
                    } else if (ref.role == W::I32) {
                        // Int32.GetHashCode/Equals/CompareTo direct value receiver
                        push(ref);
                    } else {
                        site.error(3, "invalid HashSet ldind.i4/u4");
                    }
                    break;
                }
                case 0x54: { // stind.i4
                    const auto val = pop().low();
                    const auto ref = pop();
                    if (ref.role == W::BucketRef) {
                        if (!ref.bits) site.error(6, "System.NullReferenceException");
                        session.int_arrays.at(ref.low() - 1)->at(ref.aux) = interp::signed_bits(val);
                    } else if (ref.role == W::SpanElemRef) {
                        if (!ref.bits) site.error(3, "write to readonly primes span");
                        session.int_arrays.at(ref.low() - 1)->at(ref.aux) = interp::signed_bits(val);
                    } else if (ref.role == W::OutIntRef) {
                        *session.out_slots.at(ref.low() - 1) = {W::I32, val};
                    } else if (ref.role == W::ArgRef) {
                        args.at(ref.low()) = {W::I32, val};
                    } else if (ref.role == W::LocalRef) {
                        locals.at(ref.low()) = {W::I32, val};
                    } else {
                        site.error(3, "invalid HashSet stind.i4");
                    }
                    break;
                }
                case 0x58: { // add
                    const auto r = pop(), l = pop();
                    if (l.role == W::CharPtr && r.role == W::I32) {
                        push({W::CharPtr, l.bits, l.aux + r.low()});
                    } else if (l.role == W::I64 || r.role == W::I64) {
                        push({W::I64, l.bits + r.bits});
                    } else {
                        push({W::I32, l.low() + r.low()});
                    }
                    break;
                }
                case 0x59: { // sub
                    const auto r = pop(), l = pop();
                    if (l.role == W::I64 || r.role == W::I64) push({W::I64, l.bits - r.bits});
                    else push({W::I32, l.low() - r.low()});
                    break;
                }
                case 0x5a: { // mul
                    const auto r = pop(), l = pop();
                    if (l.role == W::I64 || r.role == W::I64) push({W::I64, l.bits * r.bits});
                    else push({W::I32, l.low() * r.low()});
                    break;
                }
                case 0x5b: { // div (signed)
                    const auto r = pop().i32(), l = pop().i32();
                    if (r == 0) site.error(6, "System.DivideByZeroException");
                    if (l == INT32_MIN && r == -1) site.error(6, "System.OverflowException");
                    push({W::I32, static_cast<uint32_t>(l / r)});
                    break;
                }
                case 0x5c: { // div.un
                    const auto r = pop(), l = pop();
                    if (l.role == W::I64 || r.role == W::I64) {
                        if (!r.bits) site.error(6, "System.DivideByZeroException");
                        push({W::I64, l.bits / r.bits});
                    } else {
                        if (!r.low()) site.error(6, "System.DivideByZeroException");
                        push({W::I32, l.low() / r.low()});
                    }
                    break;
                }
                case 0x5d: { // rem (signed)
                    const auto r = pop().i32(), l = pop().i32();
                    if (r == 0) site.error(6, "System.DivideByZeroException");
                    if (l == INT32_MIN && r == -1) site.error(6, "System.OverflowException");
                    push({W::I32, static_cast<uint32_t>(l % r)});
                    break;
                }
                case 0x5e: { // rem.un
                    const auto r = pop().low(), l = pop().low();
                    if (!r) site.error(6, "System.DivideByZeroException");
                    push({W::I32, l % r});
                    break;
                }
                case 0x5f: { // and
                    const auto r = pop().low();
                    const auto l = pop().low();
                    push({W::I32, l & r});
                    break;
                }
                case 0x60: { // or
                    const auto r = pop().low(), l = pop().low();
                    push({W::I32, l | r});
                    break;
                }
                case 0x61: { // xor
                    const auto r = pop().low(), l = pop().low();
                    push({W::I32, l ^ r});
                    break;
                }
                case 0x62: { // shl
                    const auto s = pop().low() & 31u, l = pop().low();
                    push({W::I32, l << s});
                    break;
                }
                case 0x63: { // shr
                    const auto s = pop().low() & 31u;
                    const auto l = pop().i32();
                    push({W::I32, static_cast<uint32_t>(l >> s)});
                    break;
                }
                case 0x64: { // shr.un
                    const auto s = pop().low();
                    const auto l = pop();
                    if (l.role == W::I64) push({W::I64, l.bits >> (s & 63u)});
                    else push({W::I32, l.low() >> (s & 31u)});
                    break;
                }
                case 0x69: { // conv.i4
                    const auto v = pop();
                    if (v.role == W::F64) {
                        double d = 0.0;
                        std::memcpy(&d, &v.bits, sizeof(double));
                        push({W::I32, static_cast<uint32_t>(static_cast<int32_t>(d))});
                    } else {
                        push({W::I32, v.low()});
                    }
                    break;
                }
                case 0x6a: { // conv.i8
                    const auto v = pop();
                    const int64_t s = v.role == W::I64 ? static_cast<int64_t>(v.bits) : static_cast<int64_t>(v.i32());
                    push({W::I64, static_cast<uint64_t>(s)});
                    break;
                }
                case 0x6c: { // conv.r8
                    const double d = static_cast<double>(pop().i32());
                    uint64_t b = 0;
                    std::memcpy(&b, &d, sizeof(double));
                    push({W::F64, b});
                    break;
                }
                case 0x6d: // conv.u4
                    push({W::I32, pop().low()});
                    break;
                case 0x6e: // conv.u8
                    push({W::I64, pop().low()});
                    break;
                case 0xd3: // conv.i
                    push(pop());
                    break;
                case 0xe0: { // conv.u
                    const auto v = pop();
                    if (v.role == W::CharPtr) push(v);
                    else if (v.role == W::I32 && v.bits == 0) push({W::Pointer, 0});
                    else push({W::I32, v.low()});
                    break;
                }
                case 0x72: { // ldstr
                    const auto it = body.literals.find(cur_pc);
                    if (it == body.literals.end()) site.error(3, "missing HashSet string literal");
                    push({W::String, strings_.symbol(it->second)});
                    break;
                }
                case 0x74: { // castclass
                    const auto v = pop();
                    if (v.role == W::Null || !v.bits) {
                        push(v);
                    } else if (meta.type == HS::TagIntArray && v.role == W::BucketsArr) {
                        push(v);
                    } else if (meta.type == HS::TagEntryArray && v.role == W::EntriesArr) {
                        push(v);
                    } else if (meta.type == HS::TagIEqualityComparer && v.role == W::Comparer) {
                        push(v);
                    } else if (meta.type == HS::TagNonRandComparer && v.role == W::Comparer && v.bits == 3u) {
                        push(v);
                    } else {
                        site.error(6, "System.InvalidCastException");
                    }
                    break;
                }
                case 0x75: { // isinst
                    const auto v = pop();
                    if (meta.type == HS::TagHashSet) {
                        push(v.role == HSWord::Set && v.bits ? v : W{W::Null, 0});
                    } else if (meta.type == HS::TagICollection) {
                        push(hs_is_icollection(v) ? v : W{W::Null, 0});
                    } else if (meta.type == HS::TagNonRandComparer) {
                        push(v.role == W::Comparer && v.bits == 3u ? v : W{W::Null, 0});
                    } else if (meta.type == HS::TagInternalStringComparer) {
                        push(v.role == W::Comparer && v.bits == 3u ? v : W{W::Null, 0});
                    } else if (meta.type == HS::TagRuntimeType) {
                        push(v.role == W::RuntimeType && v.bits ? v : W{W::Null, 0});
                    } else {
                        site.error(3, "unsupported HashSet isinst");
                    }
                    break;
                }
                case 0x7a: { // throw
                    const auto ex = pop();
                    if (ex.role != W::Exception || !ex.bits) site.error(3, "invalid HashSet exception");
                    const auto& m = *body.fn.method;
#ifdef NOVACLR_BCL_AUDIT
                    const auto* digest = graph.module->image.sha256.data();
                    priority_linked(digest, m.token, ins.il, 0, digest, m.token,
                                    m.type.c_str(), m.name.c_str(), "throw");
#endif
                    throw Raised{{6, m.token, ins.il, exception_types_.at(ex.low() - 1).reason,
                                  &graph.module->image}, ex.low()};
                }
                case 0x7b: { // ldfld
                    const auto obj = pop();
                    switch (meta.field) {
                    case HS::Buckets: {
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        const auto& h = int_lists_.hash_table(obj.low());
                        const auto id = session.track_int_array(h.buckets);
                        push(id ? W{W::BucketsArr, id} : W{W::Null, 0});
                        break;
                    }
                    case HS::Entries: {
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        const auto& h = int_lists_.hash_table(obj.low());
                        const auto id = session.track_entry_array(h.entries);
                        push(id ? W{W::EntriesArr, id} : W{W::Null, 0});
                        break;
                    }
                    case HS::FastModMultiplier:
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        push({W::I64, int_lists_.hash_table(obj.low()).fast_mod_multiplier});
                        break;
                    case HS::SetCount:
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        push({W::I32, static_cast<uint32_t>(int_lists_.hash_table(obj.low()).entry_count)});
                        break;
                    case HS::FreeList:
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        push({W::I32, static_cast<uint32_t>(int_lists_.hash_table(obj.low()).free_list)});
                        break;
                    case HS::FreeCount:
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        push({W::I32, static_cast<uint32_t>(int_lists_.hash_table(obj.low()).free_count)});
                        break;
                    case HS::SetVersion:
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        push({W::I32, int_lists_.hash_version(obj.low())});
                        break;
                    case HS::ComparerField: {
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        const auto cmp = int_lists_.hash_table(obj.low()).comparer;
                        push(cmp ? W{W::Comparer, cmp} : W{W::Null, 0});
                        break;
                    }
                    case HS::EntryHash: {
                        const auto& e = session.entry_arrays.at(obj.low() - 1)->at(obj.aux);
                        push({W::I32, static_cast<uint32_t>(e.hash_code)});
                        break;
                    }
                    case HS::EntryNext: {
                        const auto& e = session.entry_arrays.at(obj.low() - 1)->at(obj.aux);
                        push({W::I32, static_cast<uint32_t>(e.next)});
                        break;
                    }
                    case HS::EntryValue: {
                        const auto& e = session.entry_arrays.at(obj.low() - 1)->at(obj.aux);
                        push(make_t(e.value));
                        break;
                    }
                    case HS::EnumSet:
                        push(obj.bits ? W{W::Set, obj.bits} : W{W::Null, 0});
                        break;
                    case HS::EnumVersion:
                        push({W::I32, obj.aux});
                        break;
                    case HS::EnumIndex:
                        push({W::I32, obj.aux2});
                        break;
                    case HS::EnumCurrentField:
                        push(make_t(obj.aux3));
                        break;
                    case HS::BitSpan:
                        if (obj.role != W::BitHelperVal) site.error(3, "invalid BitHelper._span load");
                        push({W::SpanVal, obj.bits, obj.aux, obj.aux2});
                        break;
                    case HS::TupleItem1:
                        if (obj.role != W::TupleVal) site.error(3, "invalid ValueTuple.Item1");
                        push({W::I32, obj.low()});
                        break;
                    case HS::TupleItem2:
                        if (obj.role != W::TupleVal) site.error(3, "invalid ValueTuple.Item2");
                        push({W::I32, obj.aux});
                        break;
                    case HS::NonRandUnderlyingField:
                        if (obj.role != W::Comparer || obj.bits != 3u) site.error(3, "invalid string comparer");
                        push({W::Comparer, 2u});
                        break;
                    case HS::RuntimeClass: {
                        const auto& h = resolve_slot(obj);
                        if (h.role != W::TypeHandle) site.error(3, "invalid RuntimeTypeHandle.m_type");
                        push({W::RuntimeType, h.bits});
                        break;
                    }
                    case HS::NativeHandle:
                        if (obj.role != W::RuntimeType) site.error(3, "invalid RuntimeType.m_handle");
                        push({W::NativeHandle, obj.bits << 2});
                        break;
                    case HS::HandleAddress:
                        if (obj.role != W::NativeHandle) site.error(3, "invalid TypeHandle.m_asTAddr");
                        push(obj);
                        break;
                    case HS::MethodTableFlags: {
                        if (obj.role != W::NativeHandle) site.error(3, "invalid MethodTable.Flags");
                        const auto td = obj.low() >> 2;
                        const auto& cls = graph.module->classes.at(td);
                        push({W::I32, cls.base == graph.value_type ? HS::value_category : 0u});
                        break;
                    }
                    default:
                        site.error(3, "unsupported HashSet ldfld");
                    }
                    break;
                }
                case 0x7c: { // ldflda
                    const auto obj = pop();
                    if (meta.field == HS::EntryValue) {
                        if (obj.role != W::EntryRef) site.error(3, "invalid Entry.Value address");
                        push({W::EntryValRef, obj.bits, obj.aux});
                    } else if (meta.field == HS::EnumCurrentField) {
                        push({W::EnumCurRef, 0});
                    } else if (meta.field == HS::StringFirstChar) {
                        if (obj.role != W::String || !obj.bits) site.error(6, "System.NullReferenceException");
                        push({W::CharPtr, obj.bits, 0u});
                    } else {
                        site.error(3, "unsupported HashSet ldflda");
                    }
                    break;
                }
                case 0x7d: { // stfld
                    const auto val = pop();
                    const auto obj = pop();
                    switch (meta.field) {
                    case HS::Buckets: {
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        auto& h = int_lists_.hash_table(obj.low());
                        const uint32_t old_sz = h.buckets ? static_cast<uint32_t>(h.buckets->size()) : 0u;
                        auto next = (val.role == W::BucketsArr && val.bits)
                            ? session.int_arrays.at(val.low() - 1) : nullptr;
                        const uint32_t new_sz = next ? static_cast<uint32_t>(next->size()) : 0u;
                        int_lists_.hash_charge(old_sz, new_sz);
                        h.buckets = std::move(next);
                        break;
                    }
                    case HS::Entries: {
                        if (obj.role != W::Set || !obj.bits) site.error(6, "System.NullReferenceException");
                        auto& h = int_lists_.hash_table(obj.low());
                        const uint32_t old_sz = h.entries ? static_cast<uint32_t>(h.entries->size()) : 0u;
                        auto next = (val.role == W::EntriesArr && val.bits)
                            ? session.entry_arrays.at(val.low() - 1) : nullptr;
                        const uint32_t new_sz = next ? static_cast<uint32_t>(next->size()) : 0u;
                        int_lists_.hash_charge(old_sz, new_sz);
                        h.entries = std::move(next);
                        break;
                    }
                    case HS::FastModMultiplier:
                        int_lists_.hash_table(obj.low()).fast_mod_multiplier = val.bits;
                        break;
                    case HS::SetCount:
                        int_lists_.hash_table(obj.low()).entry_count = val.i32();
                        break;
                    case HS::FreeList:
                        int_lists_.hash_table(obj.low()).free_list = val.i32();
                        break;
                    case HS::FreeCount:
                        int_lists_.hash_table(obj.low()).free_count = val.i32();
                        break;
                    case HS::SetVersion:
                        int_lists_.hash_version(obj.low()) = val.low();
                        break;
                    case HS::ComparerField:
                        int_lists_.hash_table(obj.low()).comparer = val.role == W::Comparer ? val.low() : 0u;
                        break;
                    case HS::EntryHash:
                        session.entry_arrays.at(obj.low() - 1)->at(obj.aux).hash_code = val.i32();
                        break;
                    case HS::EntryNext:
                        session.entry_arrays.at(obj.low() - 1)->at(obj.aux).next = val.i32();
                        break;
                    case HS::EntryValue:
                        session.entry_arrays.at(obj.low() - 1)->at(obj.aux).value = read_t(val);
                        break;
                    case HS::EnumSet:
                        if (target == HS::EnumCtor) {
                            constructed.role = W::SetEnum;
                            constructed.bits = val.bits;
                        } else {
                            args[0].bits = val.bits;
                        }
                        break;
                    case HS::EnumVersion:
                        if (target == HS::EnumCtor) constructed.aux = val.low();
                        else args[0].aux = val.low();
                        break;
                    case HS::EnumIndex:
                        if (target == HS::EnumCtor) constructed.aux2 = val.low();
                        else args[0].aux2 = val.low();
                        break;
                    case HS::EnumCurrentField:
                        if (target == HS::EnumCtor) constructed.aux3 = read_t(val);
                        else args[0].aux3 = read_t(val);
                        break;
                    case HS::BitSpan:
                        if (val.role != W::SpanVal) site.error(3, "invalid BitHelper._span store");
                        constructed = {W::BitHelperVal, val.bits, val.aux, val.aux2};
                        break;
                    case HS::HandleAddress:
                        constructed = val;
                        break;
                    default:
                        site.error(3, "unsupported HashSet stfld");
                    }
                    break;
                }
                case 0x7e: { // ldsfld
                    switch (meta.field) {
                    case HS::EqDefaultField:
                        push({W::Comparer, args[0].low() ? 2u : 1u});
                        break;
                    case HS::NonRandWrappedDefault:
                        push({W::Comparer, 3u});
                        break;
                    case HS::NonRandWrappedOrdinal:
                        push({W::Comparer, 4u});
                        break;
                    case HS::NonRandWrappedOrdinalIgnoreCase:
                        push({W::Comparer, 5u});
                        break;
                    default:
                        site.error(3, "unsupported HashSet ldsfld");
                    }
                    break;
                }
                case 0x81: { // stobj
                    const auto val = pop();
                    const auto dst = pop();
                    if (dst.role == W::OutRef) {
                        const uint32_t raw = read_t(val);
                        write(session.out_slot, session.is_string ? Value{raw, Kind::String} : Value::number(raw), site);
                    } else if (dst.role == W::EntryRef && val.role == W::EntryVal) {
                        session.entry_arrays.at(dst.low() - 1)->at(dst.aux) =
                            {val.i32(), interp::signed_bits(val.aux), val.aux2};
                    } else {
                        site.error(3, "invalid HashSet stobj");
                    }
                    break;
                }
                case 0x8c: { // box
                    const auto v = pop();
                    if (v.role == W::String) {
                        push({W::Box, v.bits, 1u});
                    } else if (v.role == W::Null) {
                        push({W::Box, 0u, 1u});
                    } else {
                        // Value type boxed is always non-null; keep bits for formatting/truth check!
                        push({W::Box, v.low(), 0u});
                    }
                    break;
                }
                case 0x8d: { // newarr
                    const auto len = pop().i32();
                    if (len < 0) site.error(6, "System.OverflowException");
                    const auto count = static_cast<uint32_t>(len);
                    int_lists_.hash_charge(0, count);
                    int_lists_.hash_charge(count, 0);
                    if (meta.type == HS::TagInt32) {
                        auto arr = std::make_shared<std::vector<int32_t>>(count, 0);
                        push({W::BucketsArr, session.track_int_array(std::move(arr))});
                    } else if (meta.type == HS::TagEntry) {
                        auto arr = std::make_shared<std::vector<IntLists::HashEntry>>(count);
                        push({W::EntriesArr, session.track_entry_array(std::move(arr))});
                    } else {
                        site.error(3, "unsupported HashSet newarr element");
                    }
                    break;
                }
                case 0x8e: { // ldlen
                    const auto arr = pop();
                    if (arr.role == W::BucketsArr && arr.bits) {
                        push({W::I32, static_cast<uint32_t>(session.int_arrays.at(arr.low() - 1)->size())});
                    } else if (arr.role == W::EntriesArr && arr.bits) {
                        push({W::I32, static_cast<uint32_t>(session.entry_arrays.at(arr.low() - 1)->size())});
                    } else if (arr.role == W::CallerArr && arr.bits) {
                        const auto n = session.is_string ? strings_.array_length(arr.low())
                                                         : storage_.length(arr.low());
                        push({W::I32, static_cast<uint32_t>(n)});
                    } else {
                        site.error(6, "System.NullReferenceException");
                    }
                    break;
                }
                case 0x8f: { // ldelema
                    const auto idx = pop().i32();
                    const auto arr = pop();
                    if (idx < 0) site.error(6, "System.IndexOutOfRangeException");
                    const auto u = static_cast<uint32_t>(idx);
                    if (arr.role == W::BucketsArr && arr.bits) {
                        if (u >= session.int_arrays.at(arr.low() - 1)->size())
                            site.error(6, "System.IndexOutOfRangeException");
                        push({W::BucketRef, arr.bits, u});
                    } else if (arr.role == W::EntriesArr && arr.bits) {
                        if (u >= session.entry_arrays.at(arr.low() - 1)->size())
                            site.error(6, "System.IndexOutOfRangeException");
                        push({W::EntryRef, arr.bits, u});
                    } else {
                        site.error(6, "System.NullReferenceException");
                    }
                    break;
                }
                case 0xa3: { // ldelem
                    const auto idx = pop().i32();
                    const auto arr = pop();
                    if (arr.role != W::EntriesArr || !arr.bits) site.error(6, "System.NullReferenceException");
                    const auto& v = *session.entry_arrays.at(arr.low() - 1);
                    if (idx < 0 || static_cast<uint32_t>(idx) >= v.size())
                        site.error(6, "System.IndexOutOfRangeException");
                    const auto& e = v[static_cast<size_t>(idx)];
                    push({W::EntryVal, static_cast<uint32_t>(e.hash_code), static_cast<uint32_t>(e.next), e.value});
                    break;
                }
                case 0xa4: { // stelem
                    const auto val = pop();
                    const auto idx = pop().i32();
                    const auto arr = pop();
                    if (arr.role != W::CallerArr || !arr.bits) site.error(6, "System.NullReferenceException");
                    if (session.is_string) {
                        strings_.set_element(arr.low(), idx, read_t(val));
                    } else {
                        storage_.set_element(arr.low(), idx, interp::signed_bits(read_t(val)));
                    }
                    break;
                }
                case 0xd0: { // ldtoken
                    if (meta.field == HS::PrimesData) {
                        push({W::FieldHandle, 1u});
                    } else if (meta.type == HS::TagT) {
                        push({W::TypeHandle, session.is_string ? graph.string_type : graph.integer_type});
                    } else if (meta.type == HS::TagString) {
                        push({W::TypeHandle, graph.string_type});
                    } else if (meta.type == HS::TagValueType) {
                        push({W::TypeHandle, graph.value_type});
                    } else {
                        site.error(3, "unsupported HashSet ldtoken");
                    }
                    break;
                }
                case 0xdc: { // endfinally
                    if (!in_finally) site.error(3, "unexpected HashSet endfinally");
                    in_finally = false;
                    sp = 0;
                    if (pending_exc) {
                        auto ex = pending_exc;
                        pending_exc = nullptr;
                        std::rethrow_exception(ex);
                    }
                    pc = leave_target;
                    break;
                }
                case 0xdd: case 0xde: { // leave / leave.s
                    sp = 0;
                    const auto* h = find_finally(cur_pc);
                    if (h && (ins.target < h->begin || ins.target >= h->end)) {
                        in_finally = true;
                        leave_target = ins.target;
                        pc = h->handler;
                    } else {
                        pc = ins.target;
                    }
                    break;
                }
                case 0xfe01: { // ceq
                    const auto r = pop(), l = pop();
                    push({W::I32, l.bits == r.bits ? 1u : 0u});
                    break;
                }
                case 0xfe02: { // cgt
                    const auto r = pop().i32(), l = pop().i32();
                    push({W::I32, l > r ? 1u : 0u});
                    break;
                }
                case 0xfe03: { // cgt.un
                    const auto r = pop().low(), l = pop().low();
                    push({W::I32, l > r ? 1u : 0u});
                    break;
                }
                case 0xfe04: { // clt
                    const auto r = pop().i32(), l = pop().i32();
                    push({W::I32, l < r ? 1u : 0u});
                    break;
                }
                case 0xfe05: { // clt.un
                    const auto r = pop().low(), l = pop().low();
                    push({W::I32, l < r ? 1u : 0u});
                    break;
                }
                case 0xfe0f: { // localloc
                    const auto bytes = pop().low();
                    if (bytes == 0 || (bytes & 3u) != 0 || bytes > 4096u)
                        site.error(3, "invalid HashSet localloc size");
                    // Fill with nonzero pattern so BitHelper.ctor(clear=true) Span.Clear is genuinely exercised.
                    auto buf = std::make_shared<std::vector<int32_t>>(bytes / 4u, 0x5A5A5A5A);
                    const auto id = session.track_int_array(std::move(buf));
                    push({W::Pointer, id, bytes});
                    break;
                }
                case 0xfe15: { // initobj
                    const auto dst = pop();
                    if (dst.role == W::OutRef) {
                        write(session.out_slot, session.is_string ? Value{0, Kind::String} : Value::number(0), site);
                    } else if (dst.role == W::EntryValRef) {
                        session.entry_arrays.at(dst.low() - 1)->at(dst.aux).value = 0u;
                    } else if (dst.role == W::EnumCurRef) {
                        if (target == HS::EnumCtor) constructed.aux3 = 0u;
                        else args[0].aux3 = 0u;
                    } else {
                        site.error(3, "invalid HashSet initobj target");
                    }
                    break;
                }
                default:
                    site.error(3, "unexpected HashSet CoreLib instruction");
                }
            } catch (...) {
                if (!in_finally) {
                    if (const auto* h = find_finally(cur_pc)) {
                        in_finally = true;
                        pending_exc = std::current_exception();
                        sp = 0;
                        pc = h->handler;
                        continue;
                    }
                }
                throw;
            }
        }
        site.error(3, "missing HashSet CoreLib return");
    }

    void hash_set_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                       const LinkedHashSet& graph, LinkedHashSet::Target target) {
        using HS = LinkedHashSet;
        using W = HSWord;
        const bool is_string = HS::is_string_call(bound);
        const bool is_new = ins.op == 0x73;
        const bool is_iter = HS::is_hash_iterator_owner(bound.owner);
        const auto param_n = bound.signature.parameters.size();
        const size_t stack_n = param_n + (is_new ? 0u : 1u);
        if (frame.stack.size() < stack_n || (ins.constraint ? target != HS::EnumDispose : bound.method != ins.operand))
            site.error(3, "invalid HashSet call stack");
        if (frames_.size() >= depth_) site.error(7, "HashSet call depth exhausted");

        const size_t base = frame.stack.size() - stack_n;
        HSSession session;
        session.is_string = is_string;

        std::array<W, 4> args{};
        Value iter_addr{};
        uint32_t new_id = 0;
        if (is_new) {
            new_id = int_lists_.create_hash_table(is_string);
            args[0] = {W::Set, new_id};
        } else if (is_iter) {
            iter_addr = frame.stack[base];
            const auto cur = slot(iter_addr, site);
            args[0] = {W::SetEnum, cur.bits, cur.high, cur.index, cur.count};
            if (cur.bits) int_lists_.ensure_hash_table(cur.bits);
        } else {
            const auto recv = frame.stack[base];
            if (ins.op == 0x6f) site.nonnull(recv);
            if (!recv.bits) site.error(6, "System.NullReferenceException");
            int_lists_.ensure_hash_table(recv.bits);
            args[0] = {W::Set, recv.bits};
        }

        // Convert call arguments into checked HSWord roles
        const auto arg_at = [&](size_t i) -> const Value& {
            return frame.stack[base + (is_new ? 0u : 1u) + i];
        };
        const auto elem_word = [&](const Value& v) -> W {
            if (is_string) return (v.kind == Kind::String && v.bits) ? W{W::String, v.bits} : W{W::Null, 0};
            return {W::I32, v.bits};
        };
        constexpr uint32_t hash_equality_identity = 2u;
        const auto cmp_word = [&](const Value& v) -> W {
            if (v.kind == Kind::Null || !v.bits) return {W::Null, 0};
            if (v.kind == Kind::IntComparer && v.bits == hash_equality_identity) return {W::Comparer, 1u};
            site.error(5, "unsupported HashSet comparer argument");
        };

        switch (target) {
        case HS::Ctor:
        case HS::Clear:
        case HS::Count:
        case HS::Capacity:
        case HS::ICollectionIsReadOnly:
        case HS::GetEnumerator:
        case HS::Comparer:
        case HS::TrimExcess:
        case HS::EnumMoveNext:
        case HS::EnumCurrent:
        case HS::EnumDispose:
            break;
        case HS::CtorComparer:
            args[1] = cmp_word(arg_at(0));
            break;
        case HS::CtorCapacity:
        case HS::EnsureCapacity:
        case HS::TrimExcessCapacity:
            args[1] = {W::I32, arg_at(0).bits};
            break;
        case HS::CtorCapacityComparer:
            args[1] = {W::I32, arg_at(0).bits};
            args[2] = cmp_word(arg_at(1));
            break;
        case HS::CtorSource:
        case HS::UnionWith:
        case HS::IntersectWith:
        case HS::ExceptWith:
        case HS::SymmetricExceptWith:
        case HS::IsSubsetOf:
        case HS::IsProperSubsetOf:
        case HS::IsSupersetOf:
        case HS::IsProperSupersetOf:
        case HS::Overlaps:
        case HS::SetEquals:
            if (arg_at(0).kind == Kind::IntHashSet && arg_at(0).bits)
                int_lists_.ensure_hash_table(arg_at(0).bits);
            args[1] = hs_enumerable_word(arg_at(0), is_string, site);
            break;
        case HS::CtorSourceComparer:
            if (arg_at(0).kind == Kind::IntHashSet && arg_at(0).bits)
                int_lists_.ensure_hash_table(arg_at(0).bits);
            args[1] = hs_enumerable_word(arg_at(0), is_string, site);
            args[2] = cmp_word(arg_at(1));
            break;
        case HS::Add:
        case HS::ICollectionAdd:
        case HS::Contains:
        case HS::Remove:
            args[1] = elem_word(arg_at(0));
            break;
        case HS::TryGetValue:
            args[1] = elem_word(arg_at(0));
            session.out_slot = arg_at(1);
            args[2] = {W::OutRef, 0};
            break;
        case HS::CopyToArray:
            args[1] = arg_at(0).bits ? W{W::CallerArr, arg_at(0).bits} : W{W::Null, 0};
            break;
        case HS::CopyToIndex:
            args[1] = arg_at(0).bits ? W{W::CallerArr, arg_at(0).bits} : W{W::Null, 0};
            args[2] = {W::I32, arg_at(1).bits};
            break;
        case HS::CopyToCount:
            args[1] = arg_at(0).bits ? W{W::CallerArr, arg_at(0).bits} : W{W::Null, 0};
            args[2] = {W::I32, arg_at(1).bits};
            args[3] = {W::I32, arg_at(2).bits};
            break;
        default:
            site.error(3, "unsupported HashSet entry target");
        }

#ifdef NOVACLR_BCL_AUDIT
        const auto& method = *graph.bodies[target].fn.method;
        Instruction physical{};
        physical.il = ins.il;
        physical.operand = bound.method;
        linked_event(frame, physical, graph.module->image, method, "enter");
        const auto leave = [&](bool failed) {
            linked_event(frame, physical, graph.module->image, method, failed ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, method.token);
        };
        try {
#endif
            const auto result = hash_set_body(graph, target, session, args,
                                              depth_ - static_cast<uint32_t>(frames_.size()), site);
            if (is_iter && target == HS::EnumMoveNext) {
                Value updated{args[0].low(), Kind::IntListEnumerator};
                updated.high = args[0].aux;
                updated.index = args[0].aux2;
                updated.count = args[0].aux3;
                write(iter_addr, updated, site);
            }
            frame.stack.resize(base);
            if (is_new) {
                Value created{new_id, is_string ? Kind::StringList : Kind::IntHashSet};
                if (is_string) created.index = string_hash_set_tag;
                frame.stack.push_back(created);
            } else if (bound.signature.result.kind != Kind::Void) {
                if (target == HS::GetEnumerator) {
                    Value ev{result.low(), Kind::IntListEnumerator};
                    ev.high = result.aux;
                    ev.index = result.aux2;
                    ev.count = result.aux3;
                    frame.stack.push_back(ev);
                } else if (target == HS::Comparer) {
                    frame.stack.push_back({hash_equality_identity, Kind::IntComparer});
                } else if (target == HS::EnumCurrent && is_string) {
                    frame.stack.push_back({result.role == W::String ? result.low() : 0u, Kind::String});
                } else {
                    frame.stack.push_back({result.low()});
                }
            }
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
