#include "mes_batch_plan.h"

#include <QHash>

void MesBatchPlan::build(const QVector<BatchTask>& tasks, bool by_item) {
    groups_.clear();
    links_.clear();
    links_.resize(tasks.size());
    group_by_sn(tasks);
    for (const Group& group : groups_) {
        if (group.first != group.last)
            link_duplicates(tasks, group.first, by_item);
    }
}

void MesBatchPlan::group_by_sn(const QVector<BatchTask>& tasks) {
    QHash<QString, int> group_ids;
    for (int i = 0; i < tasks.size(); ++i) {
        const QString& sn = tasks.at(i).input_sn;
        const auto found = group_ids.constFind(sn);
        if (found == group_ids.cend()) {
            group_ids.insert(sn, static_cast<int>(groups_.size()));
            groups_.append(Group{i, i});
            continue;
        }
        Group& group = groups_[found.value()];
        links_[group.last].next = i;
        group.last = i;
    }
}

void MesBatchPlan::link_duplicates(const QVector<BatchTask>& tasks, int first, bool by_item) {
    // No delimiter-based key: item and spec are independent, case-sensitive fields.
    QHash<QPair<QString, QString>, int> last;
    int leader = -1;
    for (int index = first; index != -1;) {
        const auto& item = tasks.at(index).test_item;
        const auto key = by_item ? qMakePair(item.test_item, item.test_spec)
                                 : QPair<QString, QString>{};
        const int next_index = links_.at(index).next;
        links_[index].next = -1;
        auto previous = last.find(key);
        if (previous == last.end()) {
            if (leader >= 0)
                links_[leader].next = index;
            leader = index;
            last.insert(key, index);
        } else {
            links_[previous.value()].duplicate = index;
            previous.value() = index;
        }
        index = next_index;
    }
}
