#pragma once

#include <QObject>

class BatchCrossStationTest final : public QObject {
    Q_OBJECT

private slots:
    void parse_batch_sn_lines_splits_multiline_input();
    void parse_batch_sn_lines_uses_first_tab_column();
    void parse_batch_sn_lines_skips_empty_lines();
    void flat_index_maps_two_sns_and_two_tasks();
    void runner_start_skips_empty_sns();
    void runner_start_requires_tasks();
    void row_updated_index_matches_flat_mapping();
    void cross_station_wide_prefix_contains_line_and_wip_group();
    void cross_station_wide_pivot_one_row_per_sn();
    void cross_station_wide_row_matches_full_pivot();
    void cross_station_wide_long_toggle_hundred_by_ten();
};
