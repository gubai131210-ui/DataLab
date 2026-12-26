#pragma once

#include "../mes/mes_types.h"
#include "mock_mes_server.h"

#include <QObject>

// Drives the real network layer and runners against MockMesServer on 127.0.0.1.
// Nothing here can reach a real MES server.
class OfflineMesTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void dropped_connection_is_reported_and_retried();
    void timeout_is_reported_and_retried();
    void timeout_after_headers_is_retried();
    void refused_connection_is_flagged_as_network_error();
    void http_500_is_retried_and_shows_status();
    void business_failure_is_not_retried();
    void batch_cross_asks_route_once_per_sn();
    void batch_cross_queries_multiple_sns_concurrently();
    void batch_cross_fallback_has_no_duplicate_requests();
    void route_lookup_survives_one_dropped_connection();
    void runners_given_one_service_do_not_cancel_each_other();
    void stop_then_restart_finishes();
    void retry_timer_of_stopped_job_leaves_next_job_alone();
    void zero_concurrency_still_finishes();
    void preset_repository_releases_its_connection();

    void pool_reuses_connections_and_honours_new_limit();
    void retry_wait_allows_unrelated_reads();
    void identical_reads_preserve_row_order_and_times();
    void reentrant_stop_and_restart_do_not_mix_rows();
    void oversized_and_malformed_success_are_not_retried();
    void route_filter_tracks_missing_requests_and_preserves_duplicates();
    void fallback_uses_only_the_measurement_source_time();
    void large_invalid_cross_job_is_iterative();
    void filtered_restart_does_not_dispatch_old_queries();

    void chunked_limit_rejects_only_the_oversized_row();
    void cross_stop_from_first_receiver_preserves_second_receivers_snapshot();
    void cross_link_communication_failure_never_switches_measurement_source();
    void cross_transient_reads_retry_same_alias_only();

    void response_budget_stops_batch_and_resets_for_next_generation();
    void response_budget_is_shared_by_all_cross_station_workers();
    void route_cache_exhaustion_keeps_the_measurement();
    void shared_link_diagnostics_preserve_distinct_direct_failures();
    void mixed_link_failures_describe_only_existing_values();

    void nested_event_loop_cannot_finish_before_duplicate_rows();
    void failed_lookup_yields_between_duplicate_and_distinct_test_rows();
    void shared_measurement_storage_survives_slice_boundaries();
    void stop_during_shared_reply_can_restart_without_stale_delivery();
    void route_transport_failure_never_substitutes_another_sn_time();

    void partial_retry_keeps_the_original_pass_time_snapshot();

    void route_parser_matches_qt_and_ignores_corrupt_entries();
    void batch_link_and_route_payload_validation();

    void large_stop_yields_events_and_finishes_once_before_restart();

    void ambiguous_route_resolution_data();
    void ambiguous_route_resolution();

    void stopping_during_route_lookup_preserves_the_measurement();
    void large_cross_stop_waits_for_both_workers_and_restarts_cleanly();

private:
    struct SingleQueryOutcome {
        bool finished = false;
        int requests_seen = 0;
        QString error_shown;
    };
    SingleQueryOutcome run_single_get_sn_info(const MockMesReply& reply, int timeout_ms);

    MockMesServer server_;
    MesConfig config_;
};
