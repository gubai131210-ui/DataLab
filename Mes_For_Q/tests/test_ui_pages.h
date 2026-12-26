#pragma once

#include "../mes/mes_types.h"
#include "mock_mes_server.h"

#include <QObject>

// Covers the usability features of the batch pages: SN de-duplication, retrying only the
// failed rows, progress reporting and multi-cell copy. The pages are real widgets, the
// MES behind them is MockMesServer on 127.0.0.1.
class UiPagesTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void dedupe_keeps_first_occurrence_in_order();
    void selection_text_is_a_tab_separated_grid();
    void selection_text_handles_gaps_headers_and_tabs();
    void batch_cross_runner_queries_only_selected_rows();
    void time_range_retry_skips_the_route_filter();
    void plain_retry_finishes_interrupted_route_once();
    void plain_retry_synchronizes_the_whole_sn_in_long_and_wide_results();
    void merging_does_not_redirect_profile_saves();
    void three_pages_can_query_and_stop_independently();
    void batch_cross_page_dedupes_reports_and_retries();
    void batch_cross_page_keeps_failures_when_retry_is_stopped();
    void retry_stop_keeps_new_measurements_awaiting_route();
    void unsuccessful_retry_marks_the_last_reading_and_success_replaces_it();
    void slashes_in_item_and_spec_do_not_conflate_values();
    void duplicate_profile_tasks_keep_distinct_wide_columns();
    void batch_query_page_dedupes_and_retries_failed_rows();
    void stopping_shows_the_final_status_not_stopping();

    void flexible_columns_stay_aligned_when_growing_and_shrinking();
    void flexible_import_keeps_original_schema_when_input_changes();
    void one_sided_limits_and_size_boundaries();

    void xlsx_keeps_text_alignment_and_snapshot_after_reset();
    void stopped_cross_export_skips_unstarted_sns_in_both_views();
    void xlsx_rejects_invalid_output_without_replacing_existing_file();
    void xlsx_stream_preserves_all_rows_and_cell_flags();

    void large_clipboard_ranges_are_bounded_before_reading_cells();

    void long_and_wide_views_preserve_all_measurement_positions();

    void long_diagnostics_and_labels_share_storage();
    void virtual_task_table_preserves_identity_order_and_removal();
    void profile_roundtrip_and_merge_are_linear_in_task_count();

    void simultaneous_exports_lock_only_the_same_file();

private:
    MockMesServer server_;
    MesConfig config_;
};
