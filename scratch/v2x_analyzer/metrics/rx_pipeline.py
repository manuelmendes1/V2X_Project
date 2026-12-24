"""
Métricas RX segundo a taxonomia operacional atual.
"""

from __future__ import annotations

from dataclasses import dataclass

from ..parser import LogEntry


@dataclass
class RxPipelineMetrics:
    raw_rx: int = 0

    access_rx_begin: int = 0
    access_rx_ok: int = 0

    geonet_rx_begin: int = 0
    geonet_rx_ok: int = 0

    btp_rx_begin: int = 0
    btp_rx_ok: int = 0
    btp_rx_fail: int = 0

    verify_begin: int = 0
    verify_ok: int = 0
    verify_fail: int = 0
    verify_fail: int = 0
    profile_check_fail: int = 0
    semantic_validation_fail: int = 0
    sender_identity_fail: int = 0
    application_queue_full: int = 0

    decode_ok: int = 0
    decode_fail: int = 0

    replay_ok: int = 0
    replay_drop: int = 0

    reception_begin: int = 0
    reception_ok: int = 0

    deliver_begin: int = 0
    deliver_ok: int = 0


_MAP = {
    ("RX", "RAW_RX"): "raw_rx",

    ("ACCESS", "ACCESS_RX_BEGIN"): "access_rx_begin",
    ("ACCESS", "ACCESS_RX_OK"): "access_rx_ok",

    ("GEONET", "GEONET_RX_BEGIN"): "geonet_rx_begin",
    ("GEONET", "GEONET_RX_OK"): "geonet_rx_ok",
    ("CPM", "CPM_GEONET_RX_OK"): "geonet_rx_ok",

    ("SPATEM", "SPATEM_GEONET_RX_OK"): "geonet_rx_ok",
    ("VAM", "VAM_GEONET_RX_OK"): "geonet_rx_ok",
    ("SSEM", "SSEM_RX_DISPATCH"): "btp_rx_ok",
    ("BTP", "BTP_RX_BEGIN"): "btp_rx_begin",
    ("BTP", "BTP_RX_OK"): "btp_rx_ok",
    ("CPM", "CPM_BTP_RX_OK"): "btp_rx_ok",
    ("CPM", "CPM_BTP_RX_FAIL"): "btp_rx_fail",

    ("SPATEM", "SPATEM_BTP_RX_OK"): "btp_rx_ok",
    ("VAM", "VAM_BTP_RX_OK"): "btp_rx_ok",
    ("VAM", "VAM_BTP_RX_FAIL"): "btp_rx_fail",
    ("SECURITY", "VERIFY_BEGIN"): "verify_begin",
    ("SECURITY", "VERIFY_OK"): "verify_ok",
    ("SPATEM", "SPATEM_VERIFY_OK"): "verify_ok",
    ("SSEM", "SSEM_SECURITY_VERIFY_OK"): "verify_ok",
    ("SSEM", "SSEM_SECURITY_VERIFY_FAIL"): "verify_fail",
    ("SSEM", "SSEM_SSP_DENIED"): "profile_check_fail",
    ("SECURITY", "VERIFY_FAIL"): "verify_fail",
    ("CPM", "CPM_PROFILE_CHECK_OK"): "verify_ok",
    ("CPM", "CPM_CRYPTO_VERIFY_FAIL"): "verify_fail",
    ("CPM", "CPM_PROFILE_CHECK_FAIL"):
        "profile_check_fail",
    ("VAM", "VAM_PROFILE_CHECK_OK"): "verify_ok",
    ("VAM", "VAM_PROFILE_CHECK_FAIL"): "profile_check_fail",
    ("VAM", "VAM_CRYPTO_VERIFY_FAIL"): "verify_fail",
    ("VAM", "VAM_IDENTITY_BINDING_FAIL"):
        "sender_identity_fail",

    ("CAM", "DECODE_OK"): "decode_ok",

    ("SPATEM", "SPATEM_DECODE_OK"): "decode_ok",
    ("SSEM", "SSEM_DECODE_OK"): "decode_ok",
    ("SSEM", "SSEM_DECODE_FAIL"): "decode_fail",
    ("SSEM", "SSEM_SEMANTIC_REJECTED"):
        "semantic_validation_fail",
    ("SSEM", "SSEM_SEMANTIC_VALIDATION_FAIL"):
        "semantic_validation_fail",
    ("DENM", "DENM_DECODE_OK"): "decode_ok",
    ("CPM", "CPM_DECODE_OK"): "decode_ok",
    ("VAM", "VAM_DECODE_OK"): "decode_ok",
    ("VAM", "VAM_DECODE_FAIL"): "decode_fail",
    ("VAM", "VAM_SEMANTIC_VALIDATION_FAIL"):
        "semantic_validation_fail",
    ("VAM", "VAM_APPLICATION_QUEUE_FULL"):
        "application_queue_full",
    ("CAM", "DECODE_FAIL"): "decode_fail",
    ("CPM", "CPM_DECODE_FAIL"): "decode_fail",
    ("CPM", "CPM_SEMANTIC_VALIDATION_FAIL"):
        "semantic_validation_fail",
    ("CPM", "CPM_SENDER_IDENTITY_FAIL"):
        "sender_identity_fail",
    ("CPM", "CPM_APPLICATION_QUEUE_FULL"):
        "application_queue_full",

    ("REPLAY", "REPLAY_OK"): "replay_ok",

    ("SPATEM", "SPATEM_REPLAY_OK"): "replay_ok",
    ("SSEM", "SSEM_REPLAY_OK"): "replay_ok",
    ("SSEM", "SSEM_REPLAY_REJECTED"): "replay_drop",
    ("SSEM", "SSEM_REPLAY_DROP"): "replay_drop",
    ("DENM", "DENM_REPLAY_OK"): "replay_ok",
    ("CPM", "CPM_REPLAY_OK"): "replay_ok",
    ("VAM", "VAM_REPLAY_OK"): "replay_ok",
    ("VAM", "VAM_REPLAY_DROP"): "replay_drop",
    ("VAM", "VAM_REPLAY_CACHE_FULL"): "replay_drop",
    ("REPLAY", "REPLAY_DROP"): "replay_drop",
    ("SPATEM", "SPATEM_REPLAY_DROP"): "replay_drop",
    ("DENM", "DENM_REPLAY_DROP"): "replay_drop",
    ("CPM", "CPM_REPLAY_DROP"): "replay_drop",

    ("CAM_RX", "RECEPTION_BEGIN"): "reception_begin",
    ("CAM_RX", "RECEPTION_OK"): "reception_ok",
    ("SPATEM", "SPATEM_RECEPTION_OK"): "reception_ok",
    ("DENM", "DENM_RECEPTION_OK"): "reception_ok",
    ("CPM", "CPM_RECEPTION_OK"): "reception_ok",
    ("VAM", "VAM_RECEPTION_OK"): "reception_ok",

    ("RX", "DELIVER_BEGIN"): "deliver_begin",
    ("RX", "DELIVER_OK"): "deliver_ok",
    ("SPATEM", "SPATEM_DELIVER_OK"): "deliver_ok",
    ("SSEM", "SSEM_RX_DELIVER_OK"): "deliver_ok",
    ("DENM", "DENM_DELIVER_OK"): "deliver_ok",
    ("CPM", "CPM_DELIVER_OK"): "deliver_ok",
    ("VAM", "VAM_DELIVER_OK"): "deliver_ok",
}


def compute(entries: list[LogEntry]) -> RxPipelineMetrics:
    metrics = RxPipelineMetrics()

    for entry in entries:
        field = _MAP.get((entry.module, entry.event))
        if field is not None:
            setattr(metrics, field, getattr(metrics, field) + 1)

        # O pipeline VAM só loga a receção a partir de GEONET_RX_OK.
        # Esse evento é, por construção, posterior à receção no acesso
        # e ao encaminhamento GeoNetworking; contá-lo também nas duas
        # etapas anteriores mantém a cadeia física observável sem
        # inventar eventos que o emissor VAM não produz.
        if entry.module == "VAM" and entry.event == "VAM_GEONET_RX_OK":
            metrics.raw_rx += 1
            metrics.access_rx_ok += 1

    return metrics
