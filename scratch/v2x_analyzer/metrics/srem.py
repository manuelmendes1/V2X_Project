"""Métricas SREM derivadas de eventos estruturados e identidade PacketContext."""

from __future__ import annotations

from collections import Counter
from dataclasses import dataclass, field

from ..parser import LogEntry


@dataclass
class SremMetrics:
    """Métricas do serviço SREM (BTP 2007 / ITS-AID 140)."""

    events: dict[str, int] = field(default_factory=dict)

    # Agregados compatíveis com o relatório anterior.
    payload_packets: int = 0
    messages: int = 0
    requests: int = 0
    delivered: int = 0
    rejected: int = 0

    # TX: pacote físico concluído, mensagem codificada e pedidos.
    tx_packets: int = 0
    tx_messages: int = 0
    tx_requests: int = 0
    tx_new_requests: int = 0
    tx_updates: int = 0
    tx_cancellations: int = 0
    tx_encoded_bytes_total: int = 0
    tx_encoded_size_samples: int = 0
    tx_encode_fail: int = 0
    tx_transport_fail: int = 0

    # RX: receções, IDs observados, mensagens descodificadas e pedidos.
    rx_dispatches: int = 0
    rx_unique_packet_ids: int = 0
    rx_messages: int = 0
    rx_requests: int = 0
    rx_new_requests: int = 0
    rx_updates: int = 0
    rx_cancellations: int = 0

    # Etapas e causas RX.
    verify_ok: int = 0
    verify_fail: int = 0
    ssp_denied: int = 0
    decode_ok: int = 0
    decode_fail: int = 0
    semantic_validation_fail: int = 0
    replay_ok: int = 0
    replay_drop: int = 0
    replay_duplicate: int = 0
    replay_out_of_order: int = 0
    replay_conflict: int = 0
    consumer_rejected: int = 0


def _packet_key(entry: LogEntry) -> tuple[int, int, int] | None:
    """Identidade local de pacote: node, station (endpoint do log), packetId."""
    if entry.pkt is None or entry.pkt <= 0:
        return None
    return (entry.node, entry.station, entry.pkt)


def _integer_field(entry: LogEntry, name: str) -> int:
    raw = entry.kv().get(name)
    if raw is None:
        return 0
    try:
        value = int(raw, 10)
    except (TypeError, ValueError):
        return 0
    return value if value >= 0 else 0


def _reason(entry: LogEntry) -> str:
    value = entry.reason()
    return (value or "").strip().lower()


def compute(entries: list[LogEntry]) -> SremMetrics:
    result = SremMetrics()
    events: Counter[str] = Counter()

    tx_packet_ids: set[tuple[int, int, int]] = set()
    rx_packet_ids: set[tuple[int, int, int]] = set()

    rx_decode_count = 0

    failure_events = {
        "SREM_ENCODE_FAIL",
        "SREM_BTP_TX_FAIL",
        "SREM_SECURITY_VERIFY_FAIL",
        "SREM_SSP_DENIED",
        "SREM_DECODE_FAIL",
        "SREM_SEMANTIC_VALIDATION_FAIL",
        "SREM_REPLAY_DROP",
        "SREM_RX_DELIVER_FAIL",
    }

    for entry in entries:
        event = entry.event or ""
        is_srem = (
            entry.module == "SREM"
            or event.startswith("SREM_")
            or entry.payload_type == "SREM"
        )
        if not is_srem:
            continue

        if event:
            events[event] += 1

        key = _packet_key(entry)

        # TX packet completion is counted once per PacketContext identity.
        if (
            entry.module == "TX"
            and event == "TX_COMPLETE"
            and entry.payload_type == "SREM"
            and entry.result in {"OK", "SUCCESS"}
            and key is not None
        ):
            tx_packet_ids.add(key)

        # RX packet identity is established only at the BTP dispatch
        # boundary. Later pipeline events must not create new packet IDs.
        if event == "SREM_RX_DISPATCH" and key is not None:
            rx_packet_ids.add(key)

        if event == "SREM_RX_DISPATCH":
            result.rx_dispatches += 1

        if event == "SREM_ENCODE_OK":
            result.tx_messages += 1
            result.tx_requests += _integer_field(entry, "request_count")
            result.tx_new_requests += _integer_field(
                entry, "new_request_count"
            )
            result.tx_updates += _integer_field(entry, "update_count")
            result.tx_cancellations += _integer_field(
                entry, "cancellation_count"
            )

            encoded_bytes = _integer_field(entry, "encoded_bytes")
            if encoded_bytes == 0:
                # Compatibility with the first SREM logger spelling.
                encoded_bytes = _integer_field(entry, "bytes")
            if encoded_bytes > 0:
                result.tx_encoded_bytes_total += encoded_bytes
                result.tx_encoded_size_samples += 1

        if event == "SREM_ENCODE_FAIL":
            result.tx_encode_fail += 1

        if event == "SREM_BTP_TX_FAIL":
            result.tx_transport_fail += 1

        if event == "SREM_SECURITY_VERIFY_OK":
            result.verify_ok += 1
        elif event == "SREM_SECURITY_VERIFY_FAIL":
            result.verify_fail += 1

        if event == "SREM_SSP_DENIED":
            result.ssp_denied += 1

        if event == "SREM_DECODE_OK":
            result.decode_ok += 1
            rx_decode_count += 1
            result.rx_requests += _integer_field(entry, "request_count")
            result.rx_new_requests += _integer_field(
                entry, "new_request_count"
            )
            result.rx_updates += _integer_field(entry, "update_count")
            result.rx_cancellations += _integer_field(
                entry, "cancellation_count"
            )

        if event == "SREM_DECODE_FAIL":
            result.decode_fail += 1

        if event == "SREM_SEMANTIC_VALIDATION_FAIL":
            result.semantic_validation_fail += 1

        if event == "SREM_REPLAY_OK":
            result.replay_ok += 1

        if event == "SREM_REPLAY_DROP":
            result.replay_drop += 1
            reason = _reason(entry)
            if "duplicate" in reason:
                result.replay_duplicate += 1
            elif "out_of_order" in reason:
                result.replay_out_of_order += 1
            elif "conflict" in reason:
                result.replay_conflict += 1

        if event == "SREM_RX_DELIVER_OK":
            result.delivered += 1

        if event == "SREM_RX_DELIVER_FAIL":
            result.consumer_rejected += 1

    result.events = dict(sorted(events.items()))

    result.tx_packets = len(tx_packet_ids)
    result.rx_unique_packet_ids = len(rx_packet_ids)
    result.payload_packets = (
        result.tx_packets + result.rx_unique_packet_ids
    )

    # A decoded SREM message exists only when SREM_DECODE_OK is observed.
    # Delivery is a separate lifecycle event and is not a decode substitute.
    result.rx_messages = rx_decode_count

    result.messages = result.tx_messages + result.rx_messages
    result.requests = result.tx_requests + result.rx_requests

    result.rejected = (
        result.tx_encode_fail
        + result.tx_transport_fail
        + result.verify_fail
        + result.ssp_denied
        + result.decode_fail
        + result.semantic_validation_fail
        + result.replay_drop
        + result.consumer_rejected
    )

    return result
