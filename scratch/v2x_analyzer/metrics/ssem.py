"""Métricas SSEM derivadas dos eventos do logger e do payload SSEM."""

from __future__ import annotations

from collections import Counter
from dataclasses import dataclass, field

from ..parser import LogEntry


@dataclass
class SsemMetrics:
    """Contagens observables do serviço SSEM (porta BTP 2008 / AID 637)."""

    events: dict[str, int] = field(default_factory=dict)
    payload_packets: int = 0
    messages: int = 0
    statuses: int = 0
    granted: int = 0
    rejected: int = 0


def compute(entries: list[LogEntry]) -> SsemMetrics:
    result = SsemMetrics()
    events: Counter[str] = Counter()

    for entry in entries:
        is_ssem = (
            entry.module == "SSEM"
            or (entry.event or "").startswith("SSEM_")
            or entry.payload_type == "SSEM"
        )
        if not is_ssem:
            continue

        if entry.event:
            events[entry.event] += 1

        if entry.payload_type == "SSEM":
            result.payload_packets += 1
            result.messages += 1

        text = (entry.event or "") + " " + entry.msg.lower()
        if "status" in text or "ssem_status" in text:
            result.statuses += 1
        if "granted" in text:
            result.granted += 1
        if "rejected" in text or "fail" in text:
            result.rejected += 1

    result.events = dict(sorted(events.items()))
    return result
