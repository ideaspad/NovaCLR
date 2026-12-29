// An attached task delays its parent after the parent's delegate returns.
// Completion events may traverse arbitrarily deep chains. Drain them in
// resume_tasks rather than recursively calling back into a completed parent.
struct AttachedGroup {
    uint32_t pending = 0;
    std::vector<uint32_t> failures;
    bool returned = false;
    uint32_t value = 0;
    uint32_t fault = 0;
    bool canceled = false;
};
std::map<uint32_t, AttachedGroup> attached_groups_;
std::map<uint32_t, uint32_t> attached_parents_;
std::set<uint32_t> observed_children_;

void attach_task(uint32_t child, uint32_t flags, Location site) {
    if (!(flags & 4u) || !current_task_) return;
    const auto parent = task_work_.find(current_task_);
    if (parent == task_work_.end()) site.error(3, "unknown attaching parent");
    if (parent->second.options & 8u || parent->second.flatten) return;
    if (parent->second.apm) site.error(5, "APM attachment context");
    if (!attached_parents_.emplace(child, current_task_).second)
        site.error(3, "duplicate task attachment");
    ++attached_groups_[current_task_].pending;
}

void observe_child(uint32_t child) {
    const auto parent = attached_parents_.find(child);
    if (parent != attached_parents_.end() && parent->second == current_task_)
        observed_children_.insert(child);
}

void finish_attached(uint32_t id, Location site) {
    const auto& group = attached_groups_.at(id);
    std::vector<uint32_t> failures;
    if (group.fault && !group.canceled) failures.push_back(group.fault);
    for (const auto child : group.failures) {
        if (!remaining_) site.error(7, "instruction limit");
        --remaining_;
        if (!observed_children_.count(child))
            failures.push_back(aggregate(0, task_values_.errors(child), site).bits);
    }
    const bool completed = failures.empty() ?
        task_values_.complete(id, group.value, group.fault, group.canceled,
                              group.canceled ? cancellation_token(group.fault) : 0u) :
        task_values_.fail(id, failures);
    if (!completed) site.error(3, "duplicate attached parent completion");
    attached_groups_.erase(id);
}

uint32_t notify_attached(uint32_t child, Location site) {
    const auto found = attached_parents_.find(child);
    if (found == attached_parents_.end()) return 0;
    const auto parent = found->second;
    auto& group = attached_groups_.at(parent);
    if (!group.pending) site.error(3, "invalid attachment count");
    const auto& state = task_values_.get(child);
    if (state.fault && !state.canceled) group.failures.push_back(child);
    if (--group.pending || !group.returned) return 0;
    finish_attached(parent, site);
    return parent;
}
