#pragma once

#include "mes_batch_types.h"

// Indexes into the runner's task snapshot. A leader owns exactly one read;
// its duplicates still have independent row numbers and completion signals.
class MesBatchPlan {
public:
    void build(const QVector<BatchTask>& tasks, bool by_item);
    int group_count() const { return static_cast<int>(groups_.size()); }
    int first(int group) const { return groups_.at(group).first; }
    int next(int index) const { return links_.at(index).next; }
    int duplicate(int index) const { return links_.at(index).duplicate; }

private:
    struct Group { int first; int last; };
    struct Link { int next = -1; int duplicate = -1; };
    void group_by_sn(const QVector<BatchTask>& tasks);
    void link_duplicates(const QVector<BatchTask>& tasks, int first, bool by_item);

    QVector<Group> groups_;
    QVector<Link> links_;
};
