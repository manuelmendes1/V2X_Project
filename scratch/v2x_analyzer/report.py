"""
Relatório do v2x_analyzer para a taxonomia operacional atual.
"""

from __future__ import annotations

import json
from dataclasses import asdict, dataclass, is_dataclass
from typing import Any

from .parser import LogEntry, ParseStats
from .identity import IdentityMap, build_identity_map
from .metrics import (
    connectivity,
    cpm,
    denm,
    duplicates,
    errors,
    exit_criteria,
    rx_pipeline,
    srem,
    ssem,
    timing,
    trigger_reasons,
    tx_pipeline,
    vam,
    vehicles,
)


@dataclass
class FullReport:
    parse_stats: ParseStats
    identity: IdentityMap
    denm: denm.DenmReport
    tx: tx_pipeline.TxPipelineMetrics
    triggers: trigger_reasons.TriggerReasonMetrics
    rx: rx_pipeline.RxPipelineMetrics
    cpm: cpm.CpmMetrics
    vam: vam.VamMetrics
    srem: srem.SremMetrics
    ssem: ssem.SsemMetrics
    err: errors.ErrorMetrics
    conn: connectivity.ConnectivityMetrics
    veh: vehicles.VehicleMetrics
    time_: timing.TimingMetrics
    dup: duplicates.DuplicateMetrics
    exit_: exit_criteria.ExitCriteriaResult


def build_report(
    entries: list[LogEntry],
    stats: ParseStats,
) -> FullReport:

    identity = build_identity_map(entries)
    denm_report = denm.DenmReport(
        lifecycle=denm.compute_lifecycle(entries),
        credentials=denm.compute_credentials(
            entries,
            getattr(stats, "denm_provisioning", ()),
        ),
    )
    tx = tx_pipeline.compute(entries)
    triggers = trigger_reasons.compute(entries)
    rx = rx_pipeline.compute(entries)
    cpm_metrics = cpm.compute(entries)
    vam_metrics = vam.compute(entries)
    srem_metrics = srem.compute(entries)
    ssem_metrics = ssem.compute(entries)
    err = errors.compute(entries)
    conn = connectivity.compute(
        entries,
        identity,
        tx_complete=tx.tx_complete,
    )
    veh = vehicles.compute(entries, identity)
    time_ = timing.compute(entries)
    dup = duplicates.compute(entries, identity)
    exit_ = exit_criteria.compute(conn, tx, rx, dup, vam_metrics)

    return FullReport(
        parse_stats=stats,
        identity=identity,
        denm=denm_report,
        tx=tx,
        triggers=triggers,
        rx=rx,
        cpm=cpm_metrics,
        vam=vam_metrics,
        srem=srem_metrics,
        ssem=ssem_metrics,
        err=err,
        conn=conn,
        veh=veh,
        time_=time_,
        dup=dup,
        exit_=exit_,
    )


def _pct(n: int, d: int) -> str:
    if d == 0:
        return "N/A"
    return f"{100.0 * n / d:.2f}%"


def render_text(r: FullReport) -> str:
    lines: list[str] = []
    w = lines.append

    total = r.parse_stats.total_lines
    ratio = (
        r.parse_stats.unparsed_lines / total
        if total
        else 0.0
    )

    w("=" * 72)
    w("     V2X PIPELINE AUDIT REPORT — CURRENT TAXONOMY")
    w("=" * 72)
    w("")
    w(f"Ficheiros: {', '.join(r.parse_stats.files)}")
    w(
        f"Linhas lidas: {total}  "
        f"parseadas: {r.parse_stats.parsed_lines}  "
        f"não reconhecidas: {r.parse_stats.unparsed_lines} "
        f"({ratio * 100:.2f}%)"
    )

    if r.parse_stats.unparsed_samples:
        w("Amostras de linhas não reconhecidas:")
        for sample in r.parse_stats.unparsed_samples:
            w(f"  {sample}")

    w("")
    w("-" * 72)
    w("PIPELINE TX")
    w("-" * 72)

    tx_rows = [
        ("Generate OK", r.tx.generate_ok),
        ("Generate Fail", r.tx.generate_fail),
        ("Encode Begin", r.tx.encode_begin),
        ("Encode OK", r.tx.encode_ok),
        ("Encode Fail", r.tx.encode_fail),
        ("Sign Begin", r.tx.sign_begin),
        ("Sign OK", r.tx.sign_ok),
        ("Sign Fail", r.tx.sign_fail),
        ("BTP TX Begin", r.tx.btp_tx_begin),
        ("BTP TX OK", r.tx.btp_tx_ok),
        ("BTP TX Fail", r.tx.btp_tx_fail),
        ("GeoNet TX Begin", r.tx.geonet_tx_begin),
        ("GeoNet TX OK", r.tx.geonet_tx_ok),
        ("Access TX Begin", r.tx.access_tx_begin),
        ("Access TX OK", r.tx.access_tx_ok),
        ("Send Begin", r.tx.send_begin),
        ("Send OK", r.tx.send_ok),
        ("Send Fail", r.tx.send_fail),
        ("TX Complete", r.tx.tx_complete),
    ]

    for label, value in tx_rows:
        w(f"  {label:<24}{value:>7}")

    w("")
    w("-" * 72)
    w("MOTIVOS DE GERAÇÃO")
    w("-" * 72)
    w(f"  {'Distance':<24}{r.triggers.distance:>7}")
    w(f"  {'Speed':<24}{r.triggers.speed:>7}")
    w(f"  {'Heading':<24}{r.triggers.heading:>7}")
    w(f"  {'Max Time':<24}{r.triggers.maxtime:>7}")
    w(f"  {'First CAM':<24}{r.triggers.first_cam:>7}")
    w(f"  {'Total':<24}{r.triggers.total:>7}")

    w("")
    w("-" * 72)
    w("PIPELINE RX")
    w("-" * 72)

    rx_rows = [
        ("Raw RX", r.rx.raw_rx),
        ("Access RX Begin", r.rx.access_rx_begin),
        ("Access RX OK", r.rx.access_rx_ok),
        ("GeoNet RX Begin", r.rx.geonet_rx_begin),
        ("GeoNet RX OK", r.rx.geonet_rx_ok),
        ("BTP RX Begin", r.rx.btp_rx_begin),
        ("BTP RX OK", r.rx.btp_rx_ok),
        ("BTP RX Fail", r.rx.btp_rx_fail),
        ("Verify Begin", r.rx.verify_begin),
        ("Verify OK", r.rx.verify_ok),
        ("Verify Fail", r.rx.verify_fail),
        ("Profile Check Fail", r.rx.profile_check_fail),
        ("Semantic Validation Fail",
         r.rx.semantic_validation_fail),
        ("Sender Identity Fail", r.rx.sender_identity_fail),
        ("Application Queue Full",
         r.rx.application_queue_full),
        ("Decode OK", r.rx.decode_ok),
        ("Decode Fail", r.rx.decode_fail),
        ("Replay OK", r.rx.replay_ok),
        ("Replay Drop", r.rx.replay_drop),
        ("Reception Begin", r.rx.reception_begin),
        ("Reception OK", r.rx.reception_ok),
        ("Deliver Begin", r.rx.deliver_begin),
        ("Deliver OK", r.rx.deliver_ok),
    ]

    for label, value in rx_rows:
        w(f"  {label:<24}{value:>7}")

    w("")
    w("-" * 72)
    w("CPM")
    w("-" * 72)
    w("  RX counts CPM_RX_DISPATCH events.")
    w("  Object totals are sums per message.")
    w("  Encoded sizes are UPER bytes,")
    w("  not total ns-3 packet bytes.")

    cpm_rows = [
        ("Generate OK", r.cpm.generate_ok),
        ("Generate Fail", r.cpm.generate_fail),
        ("Encode OK", r.cpm.encode_ok),
        ("Encode Fail", r.cpm.encode_fail),
        ("BTP TX Begin", r.cpm.btp_tx_begin),
        ("TX Complete", r.cpm.tx_complete),
        ("Physical RX packets", r.cpm.physical_rx_packets),
        ("GeoNet RX OK", r.cpm.geonet_rx_ok),
        ("BTP RX OK", r.cpm.btp_rx_ok),
        ("Profile Check OK", r.cpm.profile_check_ok),
        ("Decode OK", r.cpm.decode_ok),
        ("Replay OK", r.cpm.replay_ok),
        ("Reception OK", r.cpm.reception_ok),
        ("Deliver OK", r.cpm.deliver_ok),
        ("Known objects (sum)", r.cpm.known_objects_total),
        ("Known object samples", r.cpm.known_objects_samples),
        ("Included objects (sum)", r.cpm.included_objects_total),
        ("Included object samples", r.cpm.included_objects_samples),
        ("Delivered objects (sum)", r.cpm.delivered_objects_total),
        ("Delivered object samples", r.cpm.delivered_objects_samples),
        ("Encoded size samples", r.cpm.encoded_size_samples),
    ]

    for label, value in cpm_rows:
        w(f"  {label:<30}{value:>8}")

    mean = r.cpm.known_objects_mean
    w(
        f"  {'Known objects mean':<30}{mean:>8.2f}"
        if mean is not None
        else f"  {'Known objects mean':<30}{'N/A':>8}"
    )

    maximum = r.cpm.encoded_size_max
    w(
        f"  {'Max encoded size (bytes)':<30}{maximum:>8}"
        if maximum is not None
        else f"  {'Max encoded size (bytes)':<30}{'N/A':>8}"
    )

    sizes = ", ".join(
        f"{size}B:{count}"
        for size, count in sorted(
            r.cpm.encoded_size_distribution.items()
        )
    )
    w(f"  Encoded size distribution: {sizes or 'none'}")

    interval_count = r.cpm.generation_interval_samples
    if interval_count:
        w(
            "  Generation interval (ms): "
            f"n={interval_count} "
            f"min={r.cpm.generation_interval_min_ms} "
            f"mean={r.cpm.generation_interval_mean_ms:.2f} "
            f"max={r.cpm.generation_interval_max_ms}"
        )
    else:
        w("  Generation interval (ms): sem amostras")

    w("  Falhas e rejeições:")
    failure_rows = [
        ("BTP TX fail", r.cpm.btp_tx_fail),
        ("BTP RX fail", r.cpm.btp_rx_fail),
        ("Profile check fail", r.cpm.profile_check_fail),
        ("Security fail", r.cpm.security_fail),
        ("Decode fail", r.cpm.decode_fail),
        (
            "Semantic validation fail",
            r.cpm.semantic_validation_fail,
        ),
        ("Sender identity fail", r.cpm.sender_identity_fail),
        ("Self reception drop", r.cpm.self_reception_drop),
        ("Application queue full", r.cpm.application_queue_full),
        ("Replay drop", r.cpm.replay_drop),
    ]

    for label, value in failure_rows:
        w(f"    {label:<28}{value:>8}")

    w("")
    w("-" * 72)
    w("VAM")
    w("-" * 72)
    w("  Mensagens, pacotes, VRUs, clusters e membros são")
    w("  contagens distintas; a cardinalidade não multiplica pacotes.")
    w("  A idade da referência na receção é a medida ITS")
    w("  disponível do atraso ponta-a-ponta.")

    vam_identity_rows = [
        ("Mensagens VAM (encode OK)", r.vam.vam_messages),
        ("Pacotes físicos RX", r.vam.physical_packets),
        ("Entidades VRU", r.vam.vru_entities),
        ("Clusters", r.vam.clusters),
        ("Membros do cluster (máx.)", r.vam.cluster_members),
    ]

    for label, value in vam_identity_rows:
        w(f"  {label:<32}{value:>8}")

    w("  TX:")
    vam_tx_rows = [
        ("Generate OK", r.vam.generate_ok),
        ("Generate Fail", r.vam.generate_fail),
        ("Encode OK", r.vam.encode_ok),
        ("Encode Fail", r.vam.encode_fail),
        ("BTP TX OK", r.vam.btp_tx_ok),
        ("BTP TX Fail", r.vam.btp_tx_fail),
        ("TX Complete", r.vam.tx_complete),
        ("V3 signatures", r.vam.vam_v3_signatures),
        ("V3 certificate attach", r.vam.vam_v3_certificate_attachments),
        ("V3 digest only", r.vam.vam_v3_digest_only),
    ]

    for label, value in vam_tx_rows:
        w(f"    {label:<30}{value:>8}")

    w("  RX:")
    vam_rx_rows = [
        ("GeoNet RX OK", r.vam.geonet_rx_ok),
        ("BTP RX OK", r.vam.btp_rx_ok),
        ("BTP RX Fail", r.vam.btp_rx_fail),
        ("Profile Check OK", r.vam.profile_check_ok),
        ("Profile Check Fail", r.vam.profile_check_fail),
        ("Security Verify Fail", r.vam.crypto_verify_fail),
        ("Identity Binding Fail", r.vam.identity_binding_fail),
        ("Decode OK", r.vam.decode_ok),
        ("Decode Fail", r.vam.decode_fail),
        ("Semantic Validation Fail", r.vam.semantic_validation_fail),
        ("Freshness Drop", r.vam.freshness_drop),
        ("Sender Identity Fail", r.vam.sender_identity_fail),
        ("Self Reception Drop", r.vam.self_reception_drop),
        ("Replay OK", r.vam.replay_ok),
        ("Replay Drop", r.vam.replay_drop),
        ("Replay Cache Full", r.vam.replay_cache_full),
        ("Application Queue Full", r.vam.application_queue_full),
        ("Reception OK", r.vam.reception_ok),
        ("Deliver OK", r.vam.deliver_ok),
        ("VRU pipeline delivered", r.vam.vru_pipeline_delivered),
        ("VRU pipeline rejected", r.vam.vru_pipeline_rejected),
    ]

    for label, value in vam_rx_rows:
        w(f"    {label:<30}{value:>8}")

    w("  Classificação:")
    vam_class_rows = [
        ("Individual TX", r.vam.individual_tx_messages),
        ("Cluster TX", r.vam.cluster_tx_messages),
        ("Cluster operation TX", r.vam.cluster_operation_tx_messages),
        ("Individual RX", r.vam.individual_rx_messages),
        ("Cluster RX", r.vam.cluster_rx_messages),
    ]

    for label, value in vam_class_rows:
        w(f"    {label:<30}{value:>8}")

    w("  Operações e transições de cluster:")
    vam_cluster_rows = [
        ("Join operations", r.vam.cluster_join_operations),
        ("Leave operations", r.vam.cluster_leave_operations),
        ("Breakup operations", r.vam.cluster_breakup_operations),
        ("ID change operations", r.vam.cluster_id_change_operations),
        ("Transitions applied", r.vam.cluster_transition_applied),
        ("Transitions no change", r.vam.cluster_transition_no_change),
        ("Transitions rejected", r.vam.cluster_transition_rejected),
        ("Transition operations", r.vam.cluster_transition_operations),
    ]

    for label, value in vam_cluster_rows:
        w(f"    {label:<30}{value:>8}")

    transition_events = ", ".join(
        f"{name}:{count}"
        for name, count in sorted(
            r.vam.cluster_transition_events.items()
        )
    )
    w(f"    Transition events: {transition_events or 'none'}")

    w("  Geração (evidência VAM_GENERATION):")
    vam_generation_rows = [
        ("STEP_EVALUATED", r.vam.generation_steps),
        ("STEP_REJECTED", r.vam.generation_steps_rejected),
        ("Evaluated subjects", r.vam.evaluated_subjects),
        ("Candidates", r.vam.generation_candidates),
        ("Blocked by policy", r.vam.blocked_by_policy),
        ("Not due", r.vam.not_due),
        ("No trigger", r.vam.no_trigger),
        ("Suppressed by redundancy", r.vam.suppressed_by_redundancy),
        ("Missing identity", r.vam.missing_identity),
        ("Missing subject", r.vam.missing_subject),
        ("Pending transactions", r.vam.pending_transactions),
    ]

    for label, value in vam_generation_rows:
        w(f"    {label:<30}{value:>8}")

    reasons = ", ".join(
        f"{name}:{count}"
        for name, count in sorted(r.vam.generation_reasons.items())
    )
    w(f"    Candidate reasons: {reasons or 'none'}")

    counters = ", ".join(
        f"{name}:{count}"
        for name, count in sorted(r.vam.generation_counters.items())
    )
    w(f"    Generation counters: {counters or 'none'}")

    if r.vam.encoded_size_samples:
        w(
            "  Encoded size (bytes): "
            f"n={r.vam.encoded_size_samples} "
            f"min={r.vam.encoded_size_min} "
            f"mean={r.vam.encoded_size_mean:.2f} "
            f"max={r.vam.encoded_size_max}"
        )
        sizes = ", ".join(
            f"{size}B:{count}"
            for size, count in sorted(
                r.vam.encoded_size_distribution.items()
            )
        )
        w(f"  Encoded size distribution: {sizes}")
    else:
        w("  Encoded size (bytes): sem amostras")

    if r.vam.generation_interval_samples:
        w(
            "  Generation interval (ms): "
            f"n={r.vam.generation_interval_samples} "
            f"min={r.vam.generation_interval_min_ms} "
            f"mean={r.vam.generation_interval_mean_ms:.2f} "
            f"max={r.vam.generation_interval_max_ms}"
        )
    else:
        w("  Generation interval (ms): sem amostras")

    if r.vam.reference_time_age_samples:
        w(
            "  Reference age / E2E delay (ms): "
            f"n={r.vam.reference_time_age_samples} "
            f"min={r.vam.reference_time_age_min_ms} "
            f"mean={r.vam.reference_time_age_mean_ms:.2f} "
            f"max={r.vam.reference_time_age_max_ms}"
        )
    else:
        w("  Reference age / E2E delay (ms): sem amostras")

    w("")
    w("-" * 72)
    w("SREM")
    w("-" * 72)
    srem_rows = [
        ("Payload packets", r.srem.payload_packets),
        ("Messages", r.srem.messages),
        ("Requests", r.srem.requests),
        ("Delivered", r.srem.delivered),
        ("Rejected", r.srem.rejected),
        ("TX packets", r.srem.tx_packets),
        ("TX messages", r.srem.tx_messages),
        ("TX requests", r.srem.tx_requests),
        ("TX new requests", r.srem.tx_new_requests),
        ("TX updates", r.srem.tx_updates),
        ("TX cancellations", r.srem.tx_cancellations),
        ("TX UPER bytes", r.srem.tx_encoded_bytes_total),
        ("TX UPER size samples", r.srem.tx_encoded_size_samples),
        ("RX dispatches", r.srem.rx_dispatches),
        ("RX unique packet IDs", r.srem.rx_unique_packet_ids),
        ("RX messages", r.srem.rx_messages),
        ("RX requests", r.srem.rx_requests),
        ("Verify OK", r.srem.verify_ok),
        ("Verify fail", r.srem.verify_fail),
        ("SSP denied", r.srem.ssp_denied),
        ("Decode OK", r.srem.decode_ok),
        ("Decode fail", r.srem.decode_fail),
        ("Semantic validation fail", r.srem.semantic_validation_fail),
        ("Replay OK", r.srem.replay_ok),
        ("Replay drop", r.srem.replay_drop),
        ("Replay duplicate", r.srem.replay_duplicate),
        ("Replay out of order", r.srem.replay_out_of_order),
        ("Replay conflict", r.srem.replay_conflict),
        ("Consumer rejected", r.srem.consumer_rejected),
    ]
    for label, value in srem_rows:
        w(f"  {label:<24}{value:>7}")
    srem_events = ", ".join(
        f"{name}:{count}"
        for name, count in sorted(r.srem.events.items())
    )
    w(f"  Eventos: {srem_events or 'none'}")

    w("")
    w("-" * 72)
    w("SSEM")
    w("-" * 72)
    ssem_rows = [
        ("Payload packets", r.ssem.payload_packets),
        ("Messages", r.ssem.messages),
        ("Intersections", r.ssem.intersections),
        ("Responses", r.ssem.responses),
        ("Statuses", r.ssem.statuses),
        ("Granted", r.ssem.granted),
        ("Rejected statuses", r.ssem.rejected_statuses),
        ("Rejected", r.ssem.rejected),
        ("TX packets", r.ssem.tx_packets),
        ("TX messages", r.ssem.tx_messages),
        ("TX intersections", r.ssem.tx_intersections),
        ("TX responses", r.ssem.tx_responses),
        ("TX UPER bytes", r.ssem.tx_encoded_bytes_total),
        ("TX UPER size samples", r.ssem.tx_encoded_size_samples),
        ("RX dispatches", r.ssem.rx_dispatches),
        ("RX unique packet IDs", r.ssem.rx_unique_packet_ids),
        ("RX messages", r.ssem.rx_messages),
        ("RX intersections", r.ssem.rx_intersections),
        ("RX responses", r.ssem.rx_responses),
        ("RX payload bytes", r.ssem.rx_payload_bytes_total),
        ("Verify OK", r.ssem.verify_ok),
        ("Verify fail", r.ssem.verify_fail),
        ("SSP denied", r.ssem.ssp_denied),
        ("Decode OK", r.ssem.decode_ok),
        ("Decode fail", r.ssem.decode_fail),
        ("Semantic validation fail", r.ssem.semantic_validation_fail),
        ("Freshness reject", r.ssem.freshness_reject),
        ("Freshness stale", r.ssem.freshness_stale),
        ("Freshness future", r.ssem.freshness_future),
        ("Freshness invalid", r.ssem.freshness_invalid),
        ("Replay OK", r.ssem.replay_ok),
        ("Replay drop", r.ssem.replay_drop),
        ("Replay duplicate", r.ssem.replay_duplicate),
        ("Replay out of order", r.ssem.replay_out_of_order),
        ("Replay conflict", r.ssem.replay_conflict),
        ("Consumer rejected", r.ssem.consumer_rejected),
        ("Updates", r.ssem.updates),
        ("Repeats", r.ssem.repeats),
        ("Omissions", r.ssem.omissions),
    ]
    for label, value in ssem_rows:
        w(f"  {label:<24}{value:>7}")
    if r.ssem.tx_encoded_size_samples:
        w(
            "  TX UPER size (bytes): "
            f"n={r.ssem.tx_encoded_size_samples} "
            f"min={r.ssem.tx_encoded_size_min} "
            f"mean={r.ssem.tx_encoded_size_mean:.2f} "
            f"max={r.ssem.tx_encoded_size_max}"
        )
        sizes = ", ".join(
            f"{size}B:{count}"
            for size, count in sorted(
                r.ssem.tx_encoded_size_distribution.items()
            )
        )
        w(f"  TX UPER size distribution: {sizes}")
    else:
        w("  TX UPER size (bytes): sem amostras")
    if r.ssem.rx_payload_size_samples:
        w(
            "  RX payload size (bytes): "
            f"n={r.ssem.rx_payload_size_samples} "
            f"min={r.ssem.rx_payload_size_min} "
            f"mean={r.ssem.rx_payload_size_mean:.2f} "
            f"max={r.ssem.rx_payload_size_max}"
        )
    else:
        w("  RX payload size (bytes): sem amostras")
    ssem_versions = ", ".join(
        f"{name}:{count}"
        for name, count in sorted(r.ssem.protocol_versions.items())
    )
    w(f"  Protocol versions: {ssem_versions or 'none'}")
    ssem_histogram = ", ".join(
        f"{name}:{count}"
        for name, count in sorted(r.ssem.status_histogram.items())
    )
    w(f"  Status histogram: {ssem_histogram or 'none'}")
    ssem_reasons = ", ".join(
        f"{name}:{count}"
        for name, count in sorted(r.ssem.rejection_reasons.items())
    )
    w(f"  Rejection reasons: {ssem_reasons or 'none'}")
    if r.ssem.srem_response_latency_samples:
        w(
            "  SREM response latency (ms): "
            f"n={r.ssem.srem_response_latency_samples} "
            f"min={r.ssem.srem_response_latency_min_ms:.2f} "
            f"mean={r.ssem.srem_response_latency_mean_ms:.2f} "
            f"max={r.ssem.srem_response_latency_max_ms:.2f}"
        )
    else:
        w("  SREM response latency (ms): sem amostras")
    ssem_events = ", ".join(
        f"{name}:{count}"
        for name, count in sorted(r.ssem.events.items())
    )
    w(f"  Eventos: {ssem_events or 'none'}")

    w("")
    w("-" * 72)
    w("DENM")
    w("-" * 72)
    w(f"  {'NEW':<24}{r.denm.lifecycle.new:>7}")
    w(f"  {'UPDATE':<24}{r.denm.lifecycle.update:>7}")
    w(f"  {'CANCELLATION':<24}{r.denm.lifecycle.cancellation:>7}")
    w(f"  {'Logical Events':<24}{len(r.denm.lifecycle.logical_events):>7}")
    w(
        f"  {'DENM V3 Signatures':<24}"
        f"{r.denm.credentials.denm_v3_signatures:>7}"
    )
    w(
        f"  {'DENM V3 AIDs':<24}"
        f"{', '.join(str(aid) for aid in sorted(r.denm.credentials.denm_v3_aids)) or 'none'}"
    )
    w(
        f"  {'DENM V3 Signers':<24}"
        f"{', '.join(sorted(r.denm.credentials.signers)) or 'none'}"
    )
    w(
        f"  {'DENM V3 Real Signers':<24}"
        f"{', '.join(sorted(r.denm.credentials.real_signers)) or 'none'}"
    )
    w("  DENM V3 Certificate Paths:")
    for vehicle, cert_path in sorted(
        r.denm.credentials.certificate_paths.items()
    ):
        w(f"    {vehicle}={cert_path}")

    w("")
    w("-" * 72)
    w("ERROS")
    w("-" * 72)
    w(f"  {'Encode Fail':<24}{r.err.encode_fail:>7}")
    w(f"  {'Sign Fail':<24}{r.err.sign_fail:>7}")
    w(f"  {'Send Fail':<24}{r.err.send_fail:>7}")
    w(f"  {'Verify Fail':<24}{r.err.verify_fail:>7}")
    w(f"  {'Decode Fail':<24}{r.err.decode_fail:>7}")
    w(f"  {'Replay Drop':<24}{r.err.replay_drop:>7}")
    w(f"  {'Total':<24}{r.err.total:>7}")

    w("")
    w("-" * 72)
    w("CONECTIVIDADE")
    w("-" * 72)
    w(f"  Veículos: {r.conn.n_vehicles}")
    w(f"  Pares ativos: {r.conn.n_active_pairs}/{r.conn.max_pairs}")
    w(f"  TX Complete: {r.conn.tx_complete}")
    w(f"  Deliver OK: {r.conn.deliver_ok}")

    delivery = r.conn.effective_delivery_pct
    fanout = r.conn.avg_fanout

    w(
        f"  Entrega efetiva: "
        f"{delivery:.2f}%"
        if delivery is not None
        else "  Entrega efetiva: N/A"
    )
    w(
        f"  Fan-out médio: "
        f"{fanout:.2f}"
        if fanout is not None
        else "  Fan-out médio: N/A"
    )

    w("")
    w("-" * 72)
    w("POR VEÍCULO")
    w("-" * 72)

    w("  TX Complete:")
    for veh, count in r.veh.tx_by_vehicle.most_common():
        w(f"    {veh:<12}{count:>7}")

    w("  Receções:")
    for veh, count in r.veh.rx_by_vehicle.most_common():
        w(f"    {veh:<12}{count:>7}")

    ghosts = r.veh.ghost_senders()
    w(
        "  Ghost check: limpo"
        if not ghosts
        else f"  Ghost check: {', '.join(ghosts)}"
    )

    w("")
    w("-" * 72)
    w("DUPLICADOS")
    w("-" * 72)
    w(f"  Receções com packetId válido: {r.dup.total_valid_receptions}")
    w(f"  Chaves duplicadas: {r.dup.duplicated_keys}")
    w(f"  Receções duplicadas: {r.dup.duplicate_count}")
    w(f"  packetId inválido ignorado: {r.dup.skipped_invalid_pkt}")
    w(f"  Emissor não resolvido: {r.dup.skipped_unresolved_sender}")

    w("")
    w("-" * 72)
    w("DURAÇÕES (us)")
    w("-" * 72)

    for label, op in r.time_.operations.items():
        if op.n == 0:
            w(f"  {label:<12} sem amostras")
            continue

        w(
            f"  {label:<12}"
            f"n={op.n:<5} "
            f"min={op.min_us} "
            f"mediana={op.median_us:.1f} "
            f"media={op.mean_us:.1f} "
            f"p95={op.p95_us:.1f} "
            f"max={op.max_us}"
        )

    w("")
    w("-" * 72)
    w("CRITÉRIOS DE SAÍDA")
    w("-" * 72)

    for criterion in r.exit_.criteria:
        status = "PASS" if criterion.passed else "FAIL"
        w(
            f"  [{status}] "
            f"{criterion.name}: {criterion.detail}"
        )

    verdict = "PASS" if r.exit_.all_pass else "FAIL"
    w("")
    w(f"RESULTADO P3: {verdict}")
    w("")
    w("=" * 72)

    return "\n".join(lines)


def _to_jsonable(obj: Any) -> Any:
    if is_dataclass(obj) and not isinstance(obj, type):
        return {
            k: _to_jsonable(v)
            for k, v in asdict(obj).items()
        }

    if isinstance(obj, set):
        return sorted(obj)

    if isinstance(obj, dict):
        return {
            str(k): _to_jsonable(v)
            for k, v in obj.items()
        }

    if isinstance(obj, (list, tuple)):
        return [_to_jsonable(v) for v in obj]

    return obj


def render_json(r: FullReport) -> str:
    data = _to_jsonable(r)

    data["conn"]["n_active_pairs"] = r.conn.n_active_pairs
    data["conn"]["theoretical_max_receptions"] = (
        r.conn.theoretical_max_receptions
    )
    data["conn"]["effective_delivery_pct"] = (
        r.conn.effective_delivery_pct
    )
    data["conn"]["avg_fanout"] = r.conn.avg_fanout

    data["veh"]["ghost_senders"] = r.veh.ghost_senders()

    data["dup"]["top_duplicates"] = [
        [list(key), count]
        for key, count in r.dup.top_duplicates()
    ]

    data["exit_criteria_all_pass"] = r.exit_.all_pass

    return json.dumps(
        data,
        indent=2,
        ensure_ascii=False,
    )
