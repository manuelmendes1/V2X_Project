"""
Métricas VAM baseadas nos eventos concretos do logger e na evidência
auxiliar [VAM_GENERATION].

Princípio central: mensagens, pacotes físicos, entidades VRU, clusters e
membros de cluster são contagens distintas. Um VAM de cluster com
cardinalidade N continua a ser uma mensagem e um pacote, não N pacotes.
"""

from __future__ import annotations

from collections import Counter, defaultdict
from dataclasses import dataclass, field

from ..parser import LogEntry


_RX_STAGE_EVENTS = frozenset(
    {
        "VAM_GEONET_RX_OK",
        "VAM_BTP_RX_OK",
        "VAM_BTP_RX_FAIL",
        "VAM_PROFILE_CHECK_OK",
        "VAM_PROFILE_CHECK_FAIL",
        "VAM_CRYPTO_VERIFY_FAIL",
        "VAM_IDENTITY_BINDING_FAIL",
        "VAM_DECODE_OK",
        "VAM_DECODE_FAIL",
        "VAM_SEMANTIC_VALIDATION_FAIL",
        "VAM_FRESHNESS_DROP",
        "VAM_SENDER_IDENTITY_FAIL",
        "VAM_SELF_RECEPTION_DROP",
        "VAM_REPLAY_OK",
        "VAM_REPLAY_DROP",
        "VAM_REPLAY_CACHE_FULL",
        "VAM_APPLICATION_QUEUE_FULL",
        "VAM_RECEPTION_OK",
        "VAM_DELIVER_OK",
    }
)

_GENERATION_REASONS = {
    0: "initial_activation",
    1: "position_changed",
    2: "ground_speed_changed",
    3: "ground_velocity_orientation_changed",
    4: "maximum_generation_interval",
    5: "trajectory_interception_probability_changed",
    6: "cluster_operation_changed",
    7: "cluster_information_changed",
    8: "new_participant_within_safe_distance",
}

_GENERATION_COUNTERS = frozenset(
    {
        "CANDIDATE_ABORTED",
        "CANDIDATE_ABORT_FAILED",
        "CANDIDATE_COMPLETED",
        "CANDIDATE_COMPLETE_FAILED",
        "CANDIDATE_COMPLETE_SKIPPED",
        "CANDIDATE_EVALUATED",
        "CANDIDATE_HANDLE_MISSING",
        "CANDIDATE_SUBMIT_REJECTED",
        "CANDIDATE_SUBMITTED",
        "CANDIDATE_TRANSPORT_FAILED",
        "CANDIDATE_TRANSPORT_UNAVAILABLE",
        "CONFIGURATION_REJECTED",
        "STEP_EVALUATED",
        "STEP_REJECTED",
    }
)


def _integer(value: str | None) -> int | None:
    if value is None:
        return None

    try:
        number = int(value, 10)
    except (TypeError, ValueError):
        return None

    return number


def _value(entry: LogEntry, key: str) -> int | None:
    return _integer(entry.kv().get(key))


def _cluster_information_present(entry: LogEntry) -> bool:
    values = entry.kv()
    return "cluster_cardinality" in values or "cluster_info_id" in values


def _cluster_operation_present(entry: LogEntry) -> bool:
    return any(
        key in entry.kv()
        for key in (
            "cluster_join_id",
            "cluster_leave_id",
            "cluster_breakup_reason",
            "cluster_id_change",
            "cluster_id_change_time_ms",
        )
    )


@dataclass
class VamMetrics:
    # ------------------------------------------------------------------
    # TX
    # ------------------------------------------------------------------

    generate_ok: int = 0
    generate_fail: int = 0
    encode_ok: int = 0
    encode_fail: int = 0
    btp_tx_ok: int = 0
    btp_tx_fail: int = 0
    tx_complete: int = 0

    # ------------------------------------------------------------------
    # Segurança V3
    # ------------------------------------------------------------------

    vam_v3_signatures: int = 0
    vam_v3_certificate_attachments: int = 0
    vam_v3_digest_only: int = 0

    # ------------------------------------------------------------------
    # RX
    # ------------------------------------------------------------------

    physical_packets: int = 0
    geonet_rx_ok: int = 0
    btp_rx_ok: int = 0
    btp_rx_fail: int = 0
    profile_check_ok: int = 0
    profile_check_fail: int = 0
    crypto_verify_fail: int = 0
    identity_binding_fail: int = 0
    decode_ok: int = 0
    decode_fail: int = 0
    semantic_validation_fail: int = 0
    freshness_drop: int = 0
    sender_identity_fail: int = 0
    self_reception_drop: int = 0
    replay_ok: int = 0
    replay_drop: int = 0
    replay_cache_full: int = 0
    application_queue_full: int = 0
    reception_ok: int = 0
    deliver_ok: int = 0
    vru_pipeline_delivered: int = 0
    vru_pipeline_rejected: int = 0

    # ------------------------------------------------------------------
    # Mensagens, entidades e clusters
    # ------------------------------------------------------------------

    vam_messages: int = 0
    vru_entities: int = 0
    clusters: int = 0
    cluster_members: int = 0
    individual_tx_messages: int = 0
    cluster_tx_messages: int = 0
    cluster_operation_tx_messages: int = 0
    individual_rx_messages: int = 0
    cluster_rx_messages: int = 0
    vru_stations: set[int] = field(default_factory=set)
    cluster_ids: set[int] = field(default_factory=set)
    cluster_cardinality_samples: list[int] = field(default_factory=list)
    cluster_cardinality_max: int = 0
    cluster_cardinality_last: int = 0

    cluster_join_operations: int = 0
    cluster_leave_operations: int = 0
    cluster_breakup_operations: int = 0
    cluster_id_change_operations: int = 0

    # ------------------------------------------------------------------
    # Transições de ciclo de vida do cluster
    # ------------------------------------------------------------------

    cluster_transition_applied: int = 0
    cluster_transition_no_change: int = 0
    cluster_transition_rejected: int = 0
    cluster_transition_events: Counter[str] = field(
        default_factory=Counter
    )
    cluster_transition_operations: int = 0

    # ------------------------------------------------------------------
    # Evidência [VAM_GENERATION]
    # ------------------------------------------------------------------

    generation_steps: int = 0
    generation_steps_rejected: int = 0
    evaluated_subjects: int = 0
    generation_candidates: int = 0
    blocked_by_policy: int = 0
    not_due: int = 0
    no_trigger: int = 0
    suppressed_by_redundancy: int = 0
    missing_identity: int = 0
    missing_subject: int = 0
    pending_transactions: int = 0
    generation_counters: Counter[str] = field(default_factory=Counter)
    generation_reasons: Counter[str] = field(default_factory=Counter)

    # ------------------------------------------------------------------
    # Distribuições
    # ------------------------------------------------------------------

    encoded_size_samples: int = 0
    encoded_size_min: int | None = None
    encoded_size_mean: float | None = None
    encoded_size_max: int | None = None
    encoded_size_distribution: Counter[int] = field(
        default_factory=Counter
    )

    generation_interval_samples: int = 0
    generation_interval_min_ms: int | None = None
    generation_interval_mean_ms: float | None = None
    generation_interval_max_ms: int | None = None

    reference_time_age_samples: int = 0
    reference_time_age_min_ms: int | None = None
    reference_time_age_mean_ms: float | None = None
    reference_time_age_max_ms: int | None = None

    end_to_end_delay_samples: int = 0
    end_to_end_delay_min_ms: int | None = None
    end_to_end_delay_mean_ms: float | None = None
    end_to_end_delay_max_ms: int | None = None

    # ------------------------------------------------------------------
    # Propriedades de classificação
    # ------------------------------------------------------------------

    @property
    def has_vam_traffic(self) -> bool:
        counters = (
            self.generate_ok,
            self.generate_fail,
            self.encode_ok,
            self.encode_fail,
            self.btp_tx_ok,
            self.btp_tx_fail,
            self.tx_complete,
            self.vam_v3_signatures,
            self.geonet_rx_ok,
            self.btp_rx_ok,
            self.btp_rx_fail,
            self.profile_check_ok,
            self.profile_check_fail,
            self.crypto_verify_fail,
            self.identity_binding_fail,
            self.decode_ok,
            self.decode_fail,
            self.semantic_validation_fail,
            self.freshness_drop,
            self.sender_identity_fail,
            self.self_reception_drop,
            self.replay_ok,
            self.replay_drop,
            self.replay_cache_full,
            self.application_queue_full,
            self.reception_ok,
            self.deliver_ok,
            self.vru_pipeline_delivered,
            self.vru_pipeline_rejected,
            self.generation_steps,
            self.generation_steps_rejected,
        )
        return any(counters)


def _compute_intervals(
    metrics: VamMetrics,
    generation_times_by_station: dict[int, list[int]],
) -> None:
    intervals: list[int] = []

    for times in generation_times_by_station.values():
        ordered = sorted(times)

        for previous, current in zip(ordered, ordered[1:]):
            delta = current - previous
            if delta > 0:
                intervals.append(delta // 1000)

    if not intervals:
        return

    metrics.generation_interval_samples = len(intervals)
    metrics.generation_interval_min_ms = min(intervals)
    metrics.generation_interval_mean_ms = (
        sum(intervals) / len(intervals)
    )
    metrics.generation_interval_max_ms = max(intervals)


def _compute_encoded_sizes(metrics: VamMetrics, sizes: list[int]) -> None:
    if not sizes:
        return

    metrics.encoded_size_samples = len(sizes)
    metrics.encoded_size_min = min(sizes)
    metrics.encoded_size_mean = sum(sizes) / len(sizes)
    metrics.encoded_size_max = max(sizes)
    metrics.encoded_size_distribution = Counter(sizes)


def _compute_age(
    metrics: VamMetrics,
    ages: list[int],
) -> None:
    if not ages:
        return

    metrics.reference_time_age_samples = len(ages)
    metrics.reference_time_age_min_ms = min(ages)
    metrics.reference_time_age_mean_ms = sum(ages) / len(ages)
    metrics.reference_time_age_max_ms = max(ages)

    # No domínio de simulação ITS, a idade da referência na receção é a
    # medida disponível do atraso ponta-a-ponta. Não é uma segunda medição.
    metrics.end_to_end_delay_samples = metrics.reference_time_age_samples
    metrics.end_to_end_delay_min_ms = metrics.reference_time_age_min_ms
    metrics.end_to_end_delay_mean_ms = metrics.reference_time_age_mean_ms
    metrics.end_to_end_delay_max_ms = metrics.reference_time_age_max_ms


def _count_cluster_payload(
    entry: LogEntry,
    metrics: VamMetrics,
    *,
    rx: bool,
) -> None:
    values = entry.kv()

    has_information = _cluster_information_present(entry)
    has_operation = _cluster_operation_present(entry)

    if rx:
        if has_information or has_operation:
            metrics.cluster_rx_messages += 1
        else:
            metrics.individual_rx_messages += 1
    else:
        if has_information or has_operation:
            metrics.cluster_tx_messages += 1
        else:
            metrics.individual_tx_messages += 1

        if has_operation:
            metrics.cluster_operation_tx_messages += 1

    if has_information:
        cluster_id = _integer(values.get("cluster_info_id"))
        if cluster_id is not None:
            metrics.cluster_ids.add(cluster_id)

        cardinality = _integer(values.get("cluster_cardinality"))
        if cardinality is not None and cardinality > 0:
            metrics.cluster_cardinality_samples.append(cardinality)
            metrics.cluster_cardinality_max = max(
                metrics.cluster_cardinality_max,
                cardinality,
            )
            metrics.cluster_cardinality_last = cardinality

    if has_operation:
        join_id = values.get("cluster_join_id")
        leave_id = values.get("cluster_leave_id")
        breakup_reason = values.get("cluster_breakup_reason")
        id_change = values.get("cluster_id_change")
        id_change_time = values.get("cluster_id_change_time_ms")

        if join_id not in (None, "none"):
            metrics.cluster_join_operations += 1
        if leave_id not in (None, "none"):
            metrics.cluster_leave_operations += 1
        if breakup_reason not in (None, "none"):
            metrics.cluster_breakup_operations += 1
        if id_change == "1" or id_change_time not in (
            None,
            "none",
            "unavailable",
        ):
            metrics.cluster_id_change_operations += 1


def _count_cluster_transition(
    entry: LogEntry,
    metrics: VamMetrics,
) -> None:
    values = entry.kv()
    result = values.get("result", "unknown")

    if result == "applied":
        metrics.cluster_transition_applied += 1
    elif result == "no_change":
        metrics.cluster_transition_no_change += 1
    else:
        metrics.cluster_transition_rejected += 1

    event = values.get("event")
    if event:
        metrics.cluster_transition_events[event] += 1

    cluster_id = _integer(values.get("cluster_id"))
    if cluster_id is not None:
        metrics.cluster_ids.add(cluster_id)

    cardinality = _integer(values.get("cardinality"))
    if cardinality is not None and cardinality > 0:
        metrics.cluster_cardinality_samples.append(cardinality)
        metrics.cluster_cardinality_max = max(
            metrics.cluster_cardinality_max,
            cardinality,
        )
        metrics.cluster_cardinality_last = cardinality

    if values.get("has_operation") == "1":
        metrics.cluster_transition_operations += 1


def _count_generation_evidence(
    entry: LogEntry,
    metrics: VamMetrics,
) -> None:
    values = entry.kv()

    if entry.event == "STEP_EVALUATED":
        metrics.generation_steps += 1
        metrics.evaluated_subjects += _value(entry, "evaluated") or 0
        metrics.generation_candidates += _value(entry, "candidates") or 0
        metrics.blocked_by_policy += (
            _value(entry, "blocked_by_policy") or 0
        )
        metrics.not_due += _value(entry, "not_due") or 0
        metrics.no_trigger += _value(entry, "no_trigger") or 0
        metrics.suppressed_by_redundancy += (
            _value(entry, "suppressed_by_redundancy") or 0
        )
        metrics.missing_identity += (
            _value(entry, "missing_identity") or 0
        )
        metrics.missing_subject += _value(entry, "missing_subject") or 0
        metrics.pending_transactions += _value(entry, "pending") or 0
        return

    if entry.event == "STEP_REJECTED":
        metrics.generation_steps_rejected += 1
        return

    if entry.event == "CANDIDATE_EVALUATED":
        reason = _value(entry, "reason")
        metrics.generation_reasons[
            _GENERATION_REASONS.get(reason, "unknown")
        ] += 1

    if entry.event in _GENERATION_COUNTERS:
        metrics.generation_counters[entry.event] += 1

    station = _value(entry, "station_id")
    if station is not None and station > 0:
        metrics.vru_stations.add(station)


def compute(entries: list[LogEntry]) -> VamMetrics:
    metrics = VamMetrics()

    generation_times_by_station: dict[int, list[int]] = defaultdict(list)
    encoded_sizes: list[int] = []
    reference_ages: list[int] = []
    physical_rx_packets: set[int] = set()

    for entry in entries:
        module = entry.module
        event = entry.event

        if module == "VAM_GENERATION":
            _count_generation_evidence(entry, metrics)
            continue

        if module == "TX" and event == "TX_COMPLETE":
            if entry.payload_type == "VAM":
                metrics.tx_complete += 1
            continue

        if module == "SECURITY" and event == "SIGN_OK":
            if "VAM_V3" not in entry.msg:
                continue

            aid = _value(entry, "aid")
            if aid is not None and aid != 638:
                continue

            metrics.vam_v3_signatures += 1
            contains_certificate = _value(
                entry, "contains_certificate"
            )

            if contains_certificate == 1:
                metrics.vam_v3_certificate_attachments += 1
            elif contains_certificate == 0:
                metrics.vam_v3_digest_only += 1
            continue

        if module != "VAM":
            continue

        if event in _RX_STAGE_EVENTS and entry.pkt is not None:
            physical_rx_packets.add(entry.pkt)

        if event == "VAM_GENERATE_OK":
            metrics.generate_ok += 1
            station = _value(entry, "station")
            if station is not None and station > 0:
                metrics.vru_stations.add(station)
        elif event == "VAM_GENERATE_FAIL":
            metrics.generate_fail += 1
        elif event == "VAM_ENCODE_OK":
            metrics.encode_ok += 1
            station = _value(entry, "station")
            if station is not None and station > 0:
                metrics.vru_stations.add(station)

            generation_time = _value(
                entry, "generation_time_its_us"
            )
            if generation_time is not None and station is not None:
                generation_times_by_station[station].append(
                    generation_time
                )

            encoded_bytes = _value(entry, "encoded_bytes")
            if encoded_bytes is not None and encoded_bytes > 0:
                encoded_sizes.append(encoded_bytes)
        elif event == "VAM_ENCODE_FAIL":
            metrics.encode_fail += 1
        elif event == "VAM_BTP_TX_OK":
            metrics.btp_tx_ok += 1
            _count_cluster_payload(entry, metrics, rx=False)
        elif event == "VAM_BTP_TX_FAIL":
            metrics.btp_tx_fail += 1
        elif event == "VAM_GEONET_RX_OK":
            metrics.geonet_rx_ok += 1
        elif event == "VAM_BTP_RX_OK":
            metrics.btp_rx_ok += 1
        elif event == "VAM_BTP_RX_FAIL":
            metrics.btp_rx_fail += 1
        elif event == "VAM_PROFILE_CHECK_OK":
            metrics.profile_check_ok += 1
        elif event == "VAM_PROFILE_CHECK_FAIL":
            metrics.profile_check_fail += 1
        elif event == "VAM_CRYPTO_VERIFY_FAIL":
            metrics.crypto_verify_fail += 1
        elif event == "VAM_IDENTITY_BINDING_FAIL":
            metrics.identity_binding_fail += 1
        elif event == "VAM_DECODE_OK":
            metrics.decode_ok += 1
            station = _value(entry, "station")
            if station is not None and station > 0:
                metrics.vru_stations.add(station)
            _count_cluster_payload(entry, metrics, rx=True)
        elif event == "VAM_DECODE_FAIL":
            metrics.decode_fail += 1
        elif event == "VAM_SEMANTIC_VALIDATION_FAIL":
            metrics.semantic_validation_fail += 1
        elif event == "VAM_FRESHNESS_DROP":
            metrics.freshness_drop += 1
        elif event == "VAM_SENDER_IDENTITY_FAIL":
            metrics.sender_identity_fail += 1
        elif event == "VAM_SELF_RECEPTION_DROP":
            metrics.self_reception_drop += 1
        elif event == "VAM_REPLAY_OK":
            metrics.replay_ok += 1
        elif event == "VAM_REPLAY_DROP":
            metrics.replay_drop += 1
        elif event == "VAM_REPLAY_CACHE_FULL":
            metrics.replay_cache_full += 1
        elif event == "VAM_APPLICATION_QUEUE_FULL":
            metrics.application_queue_full += 1
        elif event == "VAM_RECEPTION_OK":
            metrics.reception_ok += 1
            age = _value(entry, "reference_time_age_ms")
            if age is not None:
                reference_ages.append(age)
        elif event == "VAM_DELIVER_OK":
            metrics.deliver_ok += 1
        elif event == "VAM_VRU_RX_PIPELINE_RESULT":
            if entry.msg.startswith("delivered"):
                metrics.vru_pipeline_delivered += 1
            else:
                metrics.vru_pipeline_rejected += 1
        elif event == "VAM_CLUSTER_TRANSITION":
            _count_cluster_transition(entry, metrics)

    metrics.physical_packets = len(physical_rx_packets)
    metrics.vam_messages = metrics.encode_ok
    metrics.vru_entities = len(metrics.vru_stations)
    metrics.clusters = len(metrics.cluster_ids)
    metrics.cluster_members = metrics.cluster_cardinality_max

    _compute_intervals(metrics, generation_times_by_station)
    _compute_encoded_sizes(metrics, encoded_sizes)
    _compute_age(metrics, reference_ages)

    return metrics
