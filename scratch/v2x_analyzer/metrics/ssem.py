"""Métricas SSEM derivadas de eventos estruturados e identidade PacketContext.

Uma mensagem SSEM com N interseções e M respostas continua a ser uma
mensagem e um pacote físico. As contagens de mensagens, interseções,
respostas, estados, versão e motivos de rejeição são mantidas separadas.
"""

from __future__ import annotations

import re
from collections import Counter
from dataclasses import dataclass, field

from ..parser import LogEntry


_ENUM_STATUS_NAMES = {
    0: "unknown",
    1: "requested",
    2: "processing",
    3: "watch_other_traffic",
    4: "granted",
    5: "rejected",
    6: "max_presence",
    7: "reservice_locked",
}

_CANONICAL_STATUS_NAMES = frozenset(_ENUM_STATUS_NAMES.values())

_COMPACT_STATUS_NAMES = {
    "watchothertraffic": "watch_other_traffic",
    "maxpresence": "max_presence",
    "reservelocked": "reservice_locked",
    "reservicelocked": "reservice_locked",
}

_TEXT_STATUS_PATTERNS = {
    "requested": re.compile(r"\brequested\b"),
    "processing": re.compile(r"\bprocessing\b"),
    "watch_other_traffic": re.compile(
        r"\bwatch[\s_]?other[\s_]?traffic\b"
    ),
    "granted": re.compile(r"\bgranted\b"),
    "rejected": re.compile(r"\brejected\b"),
    "max_presence": re.compile(r"\bmax[\s_]?presence\b"),
    "reservice_locked": re.compile(r"\breservice[\s_]?locked\b"),
}

_FAILURE_EVENT_FIELDS = {
    "SSEM_GENERATE_FAIL": "tx_generate_fail",
    "SSEM_ENCODE_FAIL": "tx_encode_fail",
    "SSEM_TRANSPORT_FAIL": "tx_transport_fail",
    "SSEM_BTP_TX_FAIL": "tx_transport_fail",
    "SSEM_SECURITY_VERIFY_FAIL": "verify_fail",
    "SSEM_SSP_DENIED": "ssp_denied",
    "SSEM_DECODE_FAIL": "decode_fail",
    "SSEM_SEMANTIC_REJECTED": "semantic_validation_fail",
    "SSEM_SEMANTIC_VALIDATION_FAIL": "semantic_validation_fail",
    "SSEM_FRESHNESS_REJECTED": "freshness_reject",
    "SSEM_REPLAY_REJECTED": "replay_drop",
    "SSEM_REPLAY_DROP": "replay_drop",
    "SSEM_RX_DELIVER_FAIL": "consumer_rejected",
    "SSEM_CONSUMER_REJECTED": "consumer_rejected",
    "SSEM_RX_REJECTED": "rejected_events",
    "SSEM_REJECTED": "rejected_events",
}

_SREM_REQUEST_EVENTS = {
    "SREM_DECODE_OK",
    "SREM_REQUEST_RECEIVED",
    "SREM_RX_DELIVER_OK",
    "SREM_RX_DELIVERY_OK",
    "SREM_DELIVER_OK",
}

_UPDATE_EVENTS = {"SSEM_UPDATE", "SSEM_REQUEST_UPDATE"}
_REPEAT_EVENTS = {"SSEM_REPEAT", "SSEM_REPETITION"}
_OMISSION_EVENTS = {
    "SSEM_OMISSION",
    "SSEM_OMITTED",
    "SSEM_OMISSION_COUNTED",
}

_MESSAGE_EVENTS = {"SSEM_ENCODE_OK", "SSEM_DECODE_OK"}


@dataclass
class SsemMetrics:
    """Métricas do serviço SSEM (BTP 2008 / ITS-AID 637)."""

    events: dict[str, int] = field(default_factory=dict)

    # Agregados compatíveis com o relatório anterior.
    payload_packets: int = 0
    messages: int = 0
    statuses: int = 0
    granted: int = 0
    rejected: int = 0
    delivered: int = 0

    # Pacote físico, mensagem, interseções e respostas.
    tx_packets: int = 0
    tx_messages: int = 0
    tx_intersections: int = 0
    tx_responses: int = 0
    intersections: int = 0
    responses: int = 0

    # TX: UPER e falhas.
    tx_encoded_bytes_total: int = 0
    tx_encoded_size_samples: int = 0
    tx_encoded_size_min: int | None = None
    tx_encoded_size_max: int | None = None
    tx_encoded_size_mean: float | None = None
    tx_encoded_size_distribution: dict[int, int] = field(
        default_factory=dict
    )
    tx_generate_fail: int = 0
    tx_encode_fail: int = 0
    tx_transport_fail: int = 0
    response_sent: int = 0
    response_failed: int = 0

    # RX: receções, IDs observados e mensagens descodificadas.
    rx_dispatches: int = 0
    rx_unique_packet_ids: int = 0
    rx_messages: int = 0
    rx_intersections: int = 0
    rx_responses: int = 0
    rx_payload_bytes_total: int = 0
    rx_payload_size_samples: int = 0
    rx_payload_size_min: int | None = None
    rx_payload_size_max: int | None = None
    rx_payload_size_mean: float | None = None

    # Etapas e causas RX.
    verify_ok: int = 0
    verify_fail: int = 0
    ssp_denied: int = 0
    decode_ok: int = 0
    decode_fail: int = 0
    semantic_validation_fail: int = 0
    freshness_reject: int = 0
    freshness_stale: int = 0
    freshness_future: int = 0
    freshness_invalid: int = 0
    replay_ok: int = 0
    replay_drop: int = 0
    replay_duplicate: int = 0
    replay_out_of_order: int = 0
    replay_conflict: int = 0
    consumer_rejected: int = 0
    rejected_events: int = 0

    # Versão, histograma de estados e motivos de rejeição.
    protocol_versions: dict[str, int] = field(default_factory=dict)
    status_histogram: dict[str, int] = field(default_factory=dict)
    tx_status_histogram: dict[str, int] = field(default_factory=dict)
    rx_status_histogram: dict[str, int] = field(default_factory=dict)
    rejected_statuses: int = 0
    rejection_reasons: dict[str, int] = field(default_factory=dict)

    # Lifecycle do pedido no controlador.
    updates: int = 0
    repeats: int = 0
    omissions: int = 0

    # Latência SREM recebido -> resposta SSEM codificada.
    srem_response_latency_samples: int = 0
    srem_response_latency_min_ms: float | None = None
    srem_response_latency_mean_ms: float | None = None
    srem_response_latency_max_ms: float | None = None


def _packet_key(entry: LogEntry) -> tuple[int, int, int] | None:
    """Identidade local de pacote: node, station (endpoint do log), packetId."""
    if entry.pkt is None or entry.pkt <= 0:
        return None
    return (entry.node, entry.station, entry.pkt)


def _first_int(entry: LogEntry, *names: str) -> int | None:
    kv = entry.kv()
    for name in names:
        raw = kv.get(name)
        if raw is None:
            continue
        try:
            value = int(raw, 10)
        except (TypeError, ValueError):
            continue
        if value >= 0:
            return value
    return None


def _normalize_status_name(raw: str) -> str:
    value = (raw or "").strip().lower()
    if value.isdigit():
        number = int(value, 10)
        return _ENUM_STATUS_NAMES.get(number, f"extension_{number}")

    key = value.replace("-", "_").replace(" ", "_")
    compact = key.replace("_", "")
    if compact in _COMPACT_STATUS_NAMES:
        return _COMPACT_STATUS_NAMES[compact]
    if key in _CANONICAL_STATUS_NAMES:
        return key
    return key or "unknown"


def _merge_status_histogram(entry: LogEntry, target: Counter[str]) -> None:
    kv = entry.kv()
    raw = kv.get("status_histogram") or kv.get("statuses_histogram")

    if raw:
        for token in raw.replace(";", ",").split(","):
            token = token.strip()
            if not token:
                continue
            separator = ":" if ":" in token else "="
            if separator not in token:
                continue
            name, raw_count = token.split(separator, 1)
            try:
                count = int(raw_count, 10)
            except ValueError:
                continue
            if count > 0:
                target[_normalize_status_name(name)] += count
        return

    for name in tuple(_ENUM_STATUS_NAMES.values()) + ("extension",):
        raw_count = kv.get(f"status_{name}")
        if raw_count is None:
            continue
        try:
            count = int(raw_count, 10)
        except (TypeError, ValueError):
            continue
        if count > 0:
            target[name] += count


def _merge_text_statuses(entry: LogEntry, target: Counter[str]) -> None:
    """Compatibilidade com o primeiro formato livre (ex.: 'status granted')."""
    text = entry.msg.lower()
    for name, pattern in _TEXT_STATUS_PATTERNS.items():
        matches = len(pattern.findall(text))
        if matches > 0:
            target[name] += matches


def _message_counts(
    entry: LogEntry,
    entry_histogram: Counter[str],
) -> tuple[int, int]:
    intersections = _first_int(
        entry,
        "intersection_count",
        "intersections",
        "status_count",
    )
    if intersections is None and entry.event in _MESSAGE_EVENTS:
        # Compatibilidade com o primeiro log SSEM, onde "statuses" era o
        # número de SignalStatus (interseções) da mensagem.
        intersections = _first_int(entry, "statuses")

    responses = _first_int(
        entry,
        "response_count",
        "responses",
        "package_count",
        "packages",
    )
    if responses is None and entry_histogram:
        responses = sum(entry_histogram.values())

    return intersections or 0, responses or 0


def _request_key(entry: LogEntry) -> tuple[int, int, int] | None:
    kv = entry.kv()

    station_raw = None
    for name in (
        "requester_station",
        "requestor_station",
        "requester_station_id",
        "requestor_station_id",
        "station",
    ):
        if name in kv:
            station_raw = kv.get(name)
            break

    request_id_raw = kv.get("request_id")
    sequence_raw = kv.get("request_sequence")

    if (
        station_raw is None
        or request_id_raw is None
        or sequence_raw is None
    ):
        return None

    try:
        station = int(station_raw, 10)
        request_id = int(request_id_raw, 10)
        sequence = int(sequence_raw, 10)
    except (TypeError, ValueError):
        return None

    if station < 0 or request_id < 0 or sequence < 0:
        return None

    return (station, request_id, sequence)


def _rejection_reason(entry: LogEntry) -> str:
    reason = entry.reason()
    if not reason:
        reason = entry.kv().get("reason")
    if not reason:
        reason = entry.event or "unknown"
    normalized = reason.strip().lower().replace(" ", "_")
    return normalized or "unknown"


def _update_stats(
    result: SsemMetrics,
    entries: list[LogEntry],
) -> None:
    tx_packet_ids: set[tuple[int, int, int]] = set()
    rx_packet_ids: set[tuple[int, int, int]] = set()

    tx_status: Counter[str] = Counter()
    rx_status: Counter[str] = Counter()
    events: Counter[str] = Counter()
    rejection_reasons: Counter[str] = Counter()
    protocol_versions: Counter[str] = Counter()

    tx_sizes: Counter[int] = Counter()
    rx_sizes: list[int] = []

    # 1) Recolher a receção dos pedidos SREM para medir latência.
    srem_request_times: dict[tuple[int, int, int], list[float]] = {}
    for entry in entries:
        event = entry.event or ""
        module = entry.module or ""
        if not (module == "SREM" or event.startswith("SREM_")):
            continue
        if event not in _SREM_REQUEST_EVENTS or entry.t is None:
            continue
        request_key = _request_key(entry)
        if request_key is None:
            continue
        srem_request_times.setdefault(request_key, []).append(entry.t)

    latency_samples: list[float] = []

    # 2) Processar eventos SSEM.
    for entry in entries:
        event = entry.event or ""
        payload_type = (entry.payload_type or "").upper()
        is_ssem = (
            entry.module == "SSEM"
            or event.startswith("SSEM_")
            or payload_type == "SSEM"
        )
        if not is_ssem:
            continue

        if event:
            events[event] += 1

        key = _packet_key(entry)

        # TX packet completion is counted once per PacketContext identity.
        if (
            entry.module == "TX"
            and event == "TX_COMPLETE"
            and payload_type == "SSEM"
            and entry.result in {"OK", "SUCCESS"}
            and key is not None
        ):
            tx_packet_ids.add(key)

        # RX packet identity is established only at the BTP dispatch
        # boundary. Later pipeline events must not create new packet IDs.
        if event == "SSEM_RX_DISPATCH":
            result.rx_dispatches += 1
            if key is not None:
                rx_packet_ids.add(key)

        if event == "SSEM_SECURITY_VERIFY_OK":
            result.verify_ok += 1

        if event == "SSEM_REPLAY_OK":
            result.replay_ok += 1

        if event == "SSEM_RX_DELIVER_OK":
            result.delivered += 1

        if event == "SSEM_RESPONSE_SENT":
            result.response_sent += 1
        elif event == "SSEM_RESPONSE_FAILED":
            result.response_failed += 1

        failure_field = _FAILURE_EVENT_FIELDS.get(event)
        if failure_field is not None:
            setattr(
                result,
                failure_field,
                getattr(result, failure_field) + 1,
            )
            reason = _rejection_reason(entry)
            rejection_reasons[reason] += 1

            if event == "SSEM_FRESHNESS_REJECTED":
                if "stale" in reason:
                    result.freshness_stale += 1
                elif "future" in reason:
                    result.freshness_future += 1
                else:
                    result.freshness_invalid += 1

            if event in {"SSEM_REPLAY_REJECTED", "SSEM_REPLAY_DROP"}:
                if "duplicate" in reason:
                    result.replay_duplicate += 1
                elif "out_of_order" in reason or "out-of-order" in reason:
                    result.replay_out_of_order += 1
                elif "conflict" in reason:
                    result.replay_conflict += 1

        if event in _MESSAGE_EVENTS:
            entry_histogram: Counter[str] = Counter()
            _merge_status_histogram(entry, entry_histogram)
            if not entry_histogram:
                _merge_text_statuses(entry, entry_histogram)
            intersections, responses = _message_counts(
                entry,
                entry_histogram,
            )

            kv = entry.kv()
            raw_version = (
                kv.get("protocol_version")
                or kv.get("ssem_protocol_version")
            )
            if raw_version:
                try:
                    version = str(int(raw_version, 10))
                except ValueError:
                    version = raw_version.strip().lower()
                if version:
                    protocol_versions[version] += 1

            if event == "SSEM_ENCODE_OK":
                result.tx_messages += 1
                result.tx_intersections += intersections
                result.tx_responses += responses
                tx_status.update(entry_histogram)

                encoded_bytes = _first_int(
                    entry,
                    "encoded_bytes",
                    "bytes",
                )
                if encoded_bytes is None:
                    encoded_bytes = entry.payload_size
                if encoded_bytes is not None and encoded_bytes > 0:
                    result.tx_encoded_bytes_total += encoded_bytes
                    result.tx_encoded_size_samples += 1
                    tx_sizes[encoded_bytes] += 1

                if entry.t is not None:
                    response_key = _request_key(entry)
                    if response_key is not None:
                        candidates = [
                            timestamp
                            for timestamp in srem_request_times.get(
                                response_key,
                                (),
                            )
                            if timestamp <= entry.t + 1e-9
                        ]
                        if candidates:
                            latency_ms = (
                                entry.t - max(candidates)
                            ) * 1000.0
                            if latency_ms >= 0:
                                latency_samples.append(latency_ms)
            else:
                result.decode_ok += 1
                result.rx_messages += 1
                result.rx_intersections += intersections
                result.rx_responses += responses
                rx_status.update(entry_histogram)

                payload_bytes = _first_int(
                    entry,
                    "payload_bytes",
                    "bytes",
                )
                if payload_bytes is None:
                    payload_bytes = entry.payload_size
                if payload_bytes is not None and payload_bytes > 0:
                    result.rx_payload_bytes_total += payload_bytes
                    result.rx_payload_size_samples += 1
                    rx_sizes.append(payload_bytes)

        updates = _first_int(entry, "update_count", "updates")
        if updates is not None:
            result.updates += updates
        elif event in _UPDATE_EVENTS:
            result.updates += 1

        repeats = _first_int(entry, "repeat_count", "repeats")
        if repeats is not None:
            result.repeats += repeats
        elif event in _REPEAT_EVENTS:
            result.repeats += 1

        omissions = _first_int(
            entry,
            "omission_count",
            "omissions",
            "omitted_count",
            "omitted",
        )
        if omissions is not None:
            result.omissions += omissions
        elif event in _OMISSION_EVENTS:
            result.omissions += 1

    result.events = dict(sorted(events.items()))
    result.rejection_reasons = dict(sorted(rejection_reasons.items()))
    result.protocol_versions = dict(sorted(protocol_versions.items()))

    result.tx_packets = len(tx_packet_ids)
    result.rx_unique_packet_ids = len(rx_packet_ids)
    result.payload_packets = (
        result.tx_packets + result.rx_unique_packet_ids
    )

    result.messages = result.tx_messages + result.rx_messages
    result.intersections = (
        result.tx_intersections + result.rx_intersections
    )
    result.responses = result.tx_responses + result.rx_responses

    result.tx_status_histogram = dict(sorted(tx_status.items()))
    result.rx_status_histogram = dict(sorted(rx_status.items()))
    combined_status = tx_status + rx_status
    result.status_histogram = dict(sorted(combined_status.items()))
    result.statuses = (
        sum(combined_status.values())
        if combined_status
        else result.responses
    )
    result.granted = combined_status.get("granted", 0)
    result.rejected_statuses = combined_status.get("rejected", 0)

    if tx_sizes:
        sizes = list(tx_sizes.elements())
        result.tx_encoded_size_distribution = dict(sorted(tx_sizes.items()))
        result.tx_encoded_size_min = min(sizes)
        result.tx_encoded_size_max = max(sizes)
        result.tx_encoded_size_mean = sum(sizes) / len(sizes)

    if rx_sizes:
        result.rx_payload_size_min = min(rx_sizes)
        result.rx_payload_size_max = max(rx_sizes)
        result.rx_payload_size_mean = sum(rx_sizes) / len(rx_sizes)

    result.rejected = (
        result.tx_generate_fail
        + result.tx_encode_fail
        + result.tx_transport_fail
        + result.verify_fail
        + result.ssp_denied
        + result.decode_fail
        + result.semantic_validation_fail
        + result.freshness_reject
        + result.replay_drop
        + result.consumer_rejected
        + result.rejected_events
    )

    if latency_samples:
        result.srem_response_latency_samples = len(latency_samples)
        result.srem_response_latency_min_ms = min(latency_samples)
        result.srem_response_latency_mean_ms = (
            sum(latency_samples) / len(latency_samples)
        )
        result.srem_response_latency_max_ms = max(latency_samples)


def compute(entries: list[LogEntry]) -> SsemMetrics:
    result = SsemMetrics()
    _update_stats(result, entries)
    return result
