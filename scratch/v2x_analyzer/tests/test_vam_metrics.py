import json
import unittest

from v2x_analyzer.parser import LogEntry, ParseStats, parse_line
from v2x_analyzer.metrics.vam import compute
from v2x_analyzer.report import build_report, render_json, render_text


def event(
    module,
    name,
    *,
    pkt=1,
    node=1,
    station=9001,
    payload_type=None,
    payload_size=None,
    msg="",
    t=None,
):
    return LogEntry(
        step=1,
        t=t,
        level="INFO",
        module=module,
        event=name,
        veh="",
        node=node,
        station=station,
        seq=1,
        pkt=pkt,
        veh_pkt=None,
        pipe_step=None,
        pipe_stage=None,
        result=None,
        duration=None,
        payload_type=payload_type,
        payload_size=payload_size,
        msg=msg,
        line_no=1,
        source_file="fixture.log",
    )


class TestVamMetrics(unittest.TestCase):
    def test_tx_rx_and_identity_counts_remain_distinct(self):
        entries = [
            event(
                "VAM", "VAM_GENERATE_OK",
                station=100,
                msg=(
                    "station=100 generation_time_its_us=1000000 "
                    "vbs=active_standalone"
                ),
            ),
            event(
                "VAM", "VAM_ENCODE_OK",
                station=100,
                msg=(
                    "station=100 generation_time_its_us=1000000 "
                    "vbs=active_standalone "
                    "encoded_bytes=40"
                ),
            ),
            event(
                "VAM", "VAM_BTP_TX_OK",
                station=100,
                msg=(
                    "station=100 vbs=active_standalone "
                    "encoded_bytes=40"
                ),
            ),
            event(
                "TX", "TX_COMPLETE",
                pkt=10, station=100, payload_type="VAM",
            ),
            # O leader de um cluster com 12 membros continua a produzir
            # uma mensagem e um pacote, não 12.
            event(
                "VAM", "VAM_GENERATE_OK",
                station=200,
                msg=(
                    "station=200 generation_time_its_us=2000000 "
                    "vbs=active_cluster_leader "
                    "cluster_info_id=7 cluster_cardinality=12 "
                    "cluster_profiles=0,1"
                ),
            ),
            event(
                "VAM", "VAM_ENCODE_OK",
                station=200,
                msg=(
                    "station=200 generation_time_its_us=2000000 "
                    "vbs=active_cluster_leader "
                    "cluster_info_id=7 cluster_cardinality=12 "
                    "encoded_bytes=55"
                ),
            ),
            event(
                "VAM", "VAM_BTP_TX_OK",
                station=200,
                msg=(
                    "station=200 vbs=active_cluster_leader "
                    "cluster_info_id=7 cluster_cardinality=12 "
                    "cluster_join_id=none cluster_leave_id=none "
                    "cluster_breakup_reason=none "
                    "cluster_id_change_time_ms=none"
                ),
            ),
            event(
                "TX", "TX_COMPLETE",
                pkt=11, station=200, payload_type="VAM",
            ),
            # Intervalo de geração por estação: 500 ms.
            event(
                "VAM", "VAM_ENCODE_OK",
                station=100,
                msg=(
                    "station=100 generation_time_its_us=1500000 "
                    "vbs=active_standalone encoded_bytes=41"
                ),
            ),
            # RX do VAM individual.
            event("VAM", "VAM_GEONET_RX_OK", pkt=1, station=101),
            event("VAM", "VAM_BTP_RX_OK", pkt=1, station=101),
            event("VAM", "VAM_PROFILE_CHECK_OK", pkt=1, station=101),
            event(
                "VAM", "VAM_DECODE_OK",
                pkt=1, station=101,
                msg=(
                    "station=100 generation_time_its_us=1000000 "
                    "reception_time_its_ms=1000005 "
                    "reference_time_age_ms=5"
                ),
            ),
            event(
                "VAM", "VAM_REPLAY_OK",
                pkt=1, station=101,
                msg="station=100 generation_time_its_us=1000000",
            ),
            event(
                "VAM", "VAM_RECEPTION_OK",
                pkt=1, station=101,
                msg=(
                    "station=100 generation_time_its_us=1000000 "
                    "reference_time_age_ms=5"
                ),
            ),
            event(
                "VAM", "VAM_DELIVER_OK",
                pkt=1, station=101,
                msg=(
                    "station=100 generation_time_its_us=1000000 "
                    "reference_time_age_ms=5"
                ),
            ),
            event(
                "VAM", "VAM_VRU_RX_PIPELINE_RESULT",
                pkt=1, station=101, msg="delivered",
            ),
            # RX do VAM de cluster: vários estágios do mesmo pacote.
            event("VAM", "VAM_GEONET_RX_OK", pkt=2, station=101),
            event("VAM", "VAM_BTP_RX_OK", pkt=2, station=101),
            event("VAM", "VAM_PROFILE_CHECK_OK", pkt=2, station=101),
            event(
                "VAM", "VAM_DECODE_OK",
                pkt=2, station=101,
                msg=(
                    "station=200 generation_time_its_us=2000000 "
                    "cluster_info_id=7 cluster_cardinality=12 "
                    "reference_time_age_ms=20"
                ),
            ),
            event(
                "VAM", "VAM_REPLAY_OK",
                pkt=2, station=101,
                msg=(
                    "station=200 generation_time_its_us=2000000 "
                    "cluster_info_id=7 cluster_cardinality=12"
                ),
            ),
            event(
                "VAM", "VAM_RECEPTION_OK",
                pkt=2, station=101,
                msg=(
                    "station=200 generation_time_its_us=2000000 "
                    "cluster_info_id=7 cluster_cardinality=12 "
                    "reference_time_age_ms=20"
                ),
            ),
            event(
                "VAM", "VAM_DELIVER_OK",
                pkt=2, station=101,
                msg=(
                    "station=200 generation_time_its_us=2000000 "
                    "cluster_info_id=7 cluster_cardinality=12 "
                    "reference_time_age_ms=20"
                ),
            ),
            event(
                "VAM", "VAM_VRU_RX_PIPELINE_RESULT",
                pkt=2, station=101, msg="delivered",
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.generate_ok, 2)
        self.assertEqual(metrics.encode_ok, 3)
        self.assertEqual(metrics.vam_messages, 3)
        self.assertEqual(metrics.btp_tx_ok, 2)
        self.assertEqual(metrics.tx_complete, 2)

        self.assertEqual(metrics.individual_tx_messages, 1)
        self.assertEqual(metrics.cluster_tx_messages, 1)
        self.assertEqual(metrics.individual_rx_messages, 1)
        self.assertEqual(metrics.cluster_rx_messages, 1)

        self.assertEqual(metrics.vru_entities, 2)
        self.assertEqual(metrics.clusters, 1)
        self.assertEqual(metrics.cluster_cardinality_max, 12)
        self.assertEqual(metrics.cluster_members, 12)

        # Dois pacotes físicos distintos apesar de vários eventos RX.
        self.assertEqual(metrics.physical_packets, 2)
        self.assertEqual(metrics.decode_ok, 2)
        self.assertEqual(metrics.reception_ok, 2)
        self.assertEqual(metrics.deliver_ok, 2)
        self.assertEqual(metrics.vru_pipeline_delivered, 2)

        self.assertEqual(metrics.encoded_size_samples, 3)
        self.assertEqual(metrics.encoded_size_min, 40)
        self.assertEqual(metrics.encoded_size_max, 55)
        self.assertEqual(
            metrics.encoded_size_distribution,
            {40: 1, 41: 1, 55: 1},
        )
        self.assertEqual(metrics.generation_interval_samples, 1)
        self.assertEqual(metrics.generation_interval_min_ms, 500)

        self.assertEqual(metrics.reference_time_age_samples, 2)
        self.assertEqual(metrics.reference_time_age_min_ms, 5)
        self.assertEqual(metrics.reference_time_age_max_ms, 20)
        self.assertEqual(metrics.end_to_end_delay_samples, 2)

    def test_failure_causes_and_filtered_drops_are_separate(self):
        entries = [
            event("VAM", "VAM_CRYPTO_VERIFY_FAIL", pkt=1),
            event("VAM", "VAM_IDENTITY_BINDING_FAIL", pkt=2),
            event("VAM", "VAM_PROFILE_CHECK_FAIL", pkt=3),
            event("VAM", "VAM_BTP_RX_FAIL", pkt=4),
            event("VAM", "VAM_DECODE_FAIL", pkt=5),
            event("VAM", "VAM_SEMANTIC_VALIDATION_FAIL", pkt=6),
            event("VAM", "VAM_FRESHNESS_DROP", pkt=7),
            event("VAM", "VAM_SENDER_IDENTITY_FAIL", pkt=8),
            event("VAM", "VAM_SELF_RECEPTION_DROP", pkt=9),
            event("VAM", "VAM_REPLAY_DROP", pkt=10),
            event("VAM", "VAM_REPLAY_CACHE_FULL", pkt=11),
            event("VAM", "VAM_APPLICATION_QUEUE_FULL", pkt=12),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.crypto_verify_fail, 1)
        self.assertEqual(metrics.identity_binding_fail, 1)
        self.assertEqual(metrics.profile_check_fail, 1)
        self.assertEqual(metrics.btp_rx_fail, 1)
        self.assertEqual(metrics.decode_fail, 1)
        self.assertEqual(metrics.semantic_validation_fail, 1)
        self.assertEqual(metrics.freshness_drop, 1)
        self.assertEqual(metrics.sender_identity_fail, 1)
        self.assertEqual(metrics.self_reception_drop, 1)
        self.assertEqual(metrics.replay_drop, 1)
        self.assertEqual(metrics.replay_cache_full, 1)
        self.assertEqual(metrics.application_queue_full, 1)

        report = build_report(entries, ParseStats())
        criteria = {
            criterion.name: criterion
            for criterion in report.exit_.criteria
        }
        self.assertIn("VAM sem falhas TX/RX", criteria)
        self.assertFalse(criteria["VAM sem falhas TX/RX"].passed)
        self.assertIn("freshness_drop_filtered=1",
                      criteria["VAM sem falhas TX/RX"].detail)
        self.assertIn("replay_drop_filtered=1",
                      criteria["VAM sem falhas TX/RX"].detail)

    def test_generation_evidence_and_cluster_transitions(self):
        lines = [
            (
                "[VAM_GENERATION] STEP_EVALUATED "
                "reference_sumo_us=100000 evaluated=2 candidates=1 "
                "blocked_by_policy=1 not_due=0 no_trigger=0 "
                "suppressed_by_redundancy=2 generation_candidates=1 "
                "missing_identity=0 missing_subject=0 pending=0"
            ),
            (
                "[VAM_GENERATION] CANDIDATE_EVALUATED "
                "person_id=ped-0 station_id=100 transaction_id=1 "
                "reason=7 generation_time_its_us=100000000"
            ),
            (
                "[VAM_GENERATION] CANDIDATE_SUBMITTED "
                "person_id=ped-0 station_id=100 transaction_id=1 "
                "packet_id=1 sequence_id=1 btp_port=2018 its_aid=638"
            ),
            "[VAM_GENERATION] invalid configuration; startup aborted",
        ]

        entries = [
            parse_line(line, number, "fixture.log")
            for number, line in enumerate(lines, start=1)
        ]

        self.assertIsNotNone(entries[0])
        self.assertIsNotNone(entries[1])
        self.assertIsNone(entries[3])

        entries.extend(
            [
                event(
                    "VAM", "VAM_CLUSTER_TRANSITION",
                    msg=(
                        "event=begin_join result=applied "
                        "phase=joining cluster_id=7 cardinality=none "
                        "has_operation=1 operation_join=1"
                    ),
                ),
                event(
                    "VAM", "VAM_CLUSTER_TRANSITION",
                    msg=(
                        "event=complete_join result=no_change "
                        "phase=member cluster_id=7 cardinality=3 "
                        "has_operation=0"
                    ),
                ),
                event(
                    "VAM", "VAM_CLUSTER_TRANSITION",
                    msg=(
                        "event=update_cluster_information result=rejected "
                        "phase=leader cluster_id=7 cardinality=4 "
                        "has_operation=0"
                    ),
                ),
            ]
        )

        metrics = compute([entry for entry in entries if entry is not None])

        self.assertEqual(metrics.generation_steps, 1)
        self.assertEqual(metrics.evaluated_subjects, 2)
        self.assertEqual(metrics.generation_candidates, 1)
        self.assertEqual(metrics.blocked_by_policy, 1)
        self.assertEqual(metrics.suppressed_by_redundancy, 2)
        self.assertEqual(metrics.generation_steps_rejected, 0)
        self.assertEqual(
            metrics.generation_reasons,
            {"cluster_information_changed": 1},
        )
        self.assertEqual(
            metrics.generation_counters["CANDIDATE_SUBMITTED"],
            1,
        )

        self.assertEqual(metrics.cluster_transition_applied, 1)
        self.assertEqual(metrics.cluster_transition_no_change, 1)
        self.assertEqual(metrics.cluster_transition_rejected, 1)
        self.assertEqual(metrics.cluster_transition_operations, 1)
        self.assertEqual(
            metrics.cluster_transition_events,
            {
                "begin_join": 1,
                "complete_join": 1,
                "update_cluster_information": 1,
            },
        )
        self.assertEqual(metrics.clusters, 1)
        self.assertEqual(metrics.cluster_members, 4)

    def test_v3_signature_certificate_attachment_is_counted(self):
        entries = [
            event(
                "SECURITY", "SIGN_OK",
                msg=(
                    "VAM_V3 signed protocol_version=3 aid=638 "
                    "signed=1 contains_certificate=1"
                ),
            ),
            event(
                "SECURITY", "SIGN_OK",
                msg=(
                    "VAM_V3 signed protocol_version=3 aid=638 "
                    "signed=1 contains_certificate=1"
                ),
            ),
            event(
                "SECURITY", "SIGN_OK",
                msg=(
                    "VAM_V3 signed protocol_version=3 aid=638 "
                    "signed=1 contains_certificate=0"
                ),
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.vam_v3_signatures, 3)
        self.assertEqual(metrics.vam_v3_certificate_attachments, 2)
        self.assertEqual(metrics.vam_v3_digest_only, 1)

    def test_vam_pipeline_satisfies_shared_exit_criteria(self):
        entries = []

        for station, pkt in ((100, 1), (200, 2)):
            entries.extend(
                [
                    event(
                        "VAM", "VAM_GENERATE_OK",
                        pkt=pkt, station=station,
                        msg=(
                            f"station={station} "
                            f"generation_time_its_us={pkt}000000 "
                            "vbs=active_standalone"
                        ),
                    ),
                    event(
                        "VAM", "VAM_ENCODE_OK",
                        pkt=pkt, station=station,
                        msg=(
                            f"station={station} "
                            f"generation_time_its_us={pkt}000000 "
                            "vbs=active_standalone encoded_bytes=35"
                        ),
                    ),
                    event(
                        "BTP", "BTP_TX_BEGIN",
                        pkt=pkt, station=station,
                    ),
                    event("BTP", "BTP_TX_OK", pkt=pkt, station=station),
                    event(
                        "GEONET", "GEONET_TX_BEGIN",
                        pkt=pkt, station=station,
                    ),
                    event(
                        "GEONET", "GEONET_TX_OK",
                        pkt=pkt, station=station,
                    ),
                    event(
                        "ACCESS", "ACCESS_TX_BEGIN",
                        pkt=pkt, station=station,
                    ),
                    event(
                        "ACCESS", "ACCESS_TX_OK",
                        pkt=pkt, station=station,
                    ),
                    event(
                        "ACCESS", "SEND_BEGIN",
                        pkt=pkt, station=station,
                    ),
                    event("ACCESS", "SEND_OK", pkt=pkt, station=station),
                    event(
                        "TX", "TX_COMPLETE",
                        pkt=pkt, station=station,
                        payload_type="VAM", payload_size=35,
                    ),
                ]
            )

        entries.extend(
            [
                event("VAM", "VAM_GEONET_RX_OK", pkt=10, station=101),
                event("VAM", "VAM_BTP_RX_OK", pkt=10, station=101),
                event(
                    "VAM", "VAM_PROFILE_CHECK_OK",
                    pkt=10, station=101,
                ),
                event(
                    "VAM", "VAM_DECODE_OK",
                    pkt=10, station=101,
                    msg=(
                        "station=100 generation_time_its_us=1000000 "
                        "reference_position_time_its_us=1000000 "
                        "reception_time_its_ms=1000002 "
                        "reference_time_age_ms=2"
                    ),
                ),
                event("VAM", "VAM_REPLAY_OK", pkt=10, station=101),
                event(
                    "VAM", "VAM_RECEPTION_OK",
                    pkt=10, station=101,
                    msg=(
                        "station=100 generation_time_its_us=1000000 "
                        "reference_time_age_ms=2"
                    ),
                ),
                event(
                    "VAM", "VAM_DELIVER_OK",
                    pkt=10, station=101,
                    msg=(
                        "station=100 generation_time_its_us=1000000 "
                        "reference_time_age_ms=2"
                    ),
                ),
            ]
        )

        report = build_report(entries, ParseStats())
        criteria = {
            criterion.name: criterion
            for criterion in report.exit_.criteria
        }

        self.assertEqual(report.tx.generate_ok, 2)
        self.assertEqual(report.tx.encode_ok, 2)
        self.assertEqual(report.rx.raw_rx, 1)
        self.assertEqual(report.rx.geonet_rx_ok, 1)
        self.assertEqual(report.rx.verify_ok, 1)
        self.assertEqual(report.rx.replay_ok, 1)
        self.assertEqual(report.rx.deliver_ok, 1)
        self.assertEqual(report.vam.vru_entities, 2)
        self.assertEqual(report.vam.physical_packets, 1)

        self.assertTrue(criteria["Cadeia TX consistente"].passed)
        self.assertTrue(criteria["Cadeia RX consistente"].passed)
        self.assertTrue(criteria["Veículos identificados"].passed)
        self.assertTrue(
            criteria["VAM mensagens, pacotes e membros distintos"].passed
        )
        self.assertTrue(report.exit_.all_pass)

    def test_report_serialization_and_text_distinguish_vam_classes(self):
        entries = [
            event(
                "VAM", "VAM_GENERATE_OK",
                station=100,
                msg="station=100 generation_time_its_us=1000000",
            ),
            event(
                "VAM", "VAM_ENCODE_OK",
                station=100,
                msg=(
                    "station=100 generation_time_its_us=1000000 "
                    "encoded_bytes=40"
                ),
            ),
            event(
                "VAM", "VAM_BTP_TX_OK",
                station=100,
                msg="station=100 vbs=active_standalone",
            ),
            event(
                "VAM", "VAM_BTP_TX_OK",
                station=200,
                msg=(
                    "station=200 vbs=active_cluster_leader "
                    "cluster_info_id=7 cluster_cardinality=5"
                ),
            ),
            event("CAM", "GENERATE_OK", pkt=99, station=1),
        ]

        report = build_report(entries, ParseStats())
        payload = json.loads(render_json(report))

        self.assertEqual(payload["vam"]["vam_messages"], 1)
        self.assertEqual(payload["vam"]["individual_tx_messages"], 1)
        self.assertEqual(payload["vam"]["cluster_tx_messages"], 1)
        self.assertEqual(payload["vam"]["clusters"], 1)
        self.assertEqual(payload["vam"]["cluster_members"], 5)
        self.assertEqual(payload["tx"]["generate_ok"], 2)

        text = render_text(report)

        self.assertIn("VAM", text)
        self.assertIn("Membros do cluster (máx.)", text)
        self.assertIn("Individual TX", text)
        self.assertIn("Cluster TX", text)
        self.assertIn("Reference age / E2E delay", text)


if __name__ == "__main__":
    unittest.main()
