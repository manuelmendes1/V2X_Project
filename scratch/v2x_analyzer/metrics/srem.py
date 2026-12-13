"""Métricas SREM derivadas dos eventos do logger e do payload SREM."""

from __future__ import annotations

from collections import Counter
from dataclasses import dataclass, field

from ..parser import LogEntry


@dataclass
class SremMetrics:
    """Contagens observables do serviço SREM (porta BTP 2007 / AID 140)."""

    events: dict[str, int] = field(default_factory=dict)
    payload_packets: int = 0
    messages: int = 0
    requests: int = 0
    delivered: int = 0
    rejected: int = 0


def compute(entries: list[LogEntry]) -> SremMetrics:
    result = SremMetrics()
    events: Counter[str] = Counter()

    for entry in entries:
        is_srem = (
            entry.module == "SREM"
            or (entry.event or "").startswith("SREM_")
            or entry.payload_type == "SREM"
        )
        if not is_srem:
            continue

        if entry.event:
            events[entry.event] += 1

        if entry.payload_type == "SREM":
            result.payload_packets += 1
            result.messages += entry.msg.count("SREM") or 1

        reason = (entry.reason_field or "").lower()
        if "request" in entry.msg.lower() or "request" in reason:
            result.requests += 1

        if entry.result == "OK" and "DELIVER" in (entry.event or ""):
            result.delivered += 1

        if (
            entry.result == "FAIL"
            or "FAIL" in (entry.event or "")
            or "DENIED" in (entry.event or "")
        ):
            result.rejected += 1

    result.events = dict(sorted(events.items()))
    return result
