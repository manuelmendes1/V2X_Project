"""
Critérios de saída do analyzer alinhados ao checkout atual.

A pipeline é heterogénea: CAM e DENM partilham as camadas inferiores,
mas não são obrigados a produzir exatamente os mesmos eventos em cada
sub-etapa. Os critérios verificam portanto continuidade monotónica e
consistência entre aceitação/rejeição, em vez de igualdade artificial
entre todos os contadores.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from .connectivity import ConnectivityMetrics
from .duplicates import DuplicateMetrics
from .rx_pipeline import RxPipelineMetrics
from .tx_pipeline import TxPipelineMetrics
from .vam import VamMetrics


@dataclass
class Criterion:
    name: str
    passed: bool
    detail: str


@dataclass
class ExitCriteriaResult:
    criteria: list[Criterion] = field(default_factory=list)

    @property
    def all_pass(self) -> bool:
        return all(c.passed for c in self.criteria)


def _monotonic_non_increasing(values: list[int]) -> bool:
    return all(a >= b for a, b in zip(values, values[1:]))


def compute(
    conn: ConnectivityMetrics,
    tx: TxPipelineMetrics,
    rx: RxPipelineMetrics,
    dup: DuplicateMetrics,
    vam: VamMetrics | None = None,
) -> ExitCriteriaResult:

    criteria: list[Criterion] = []

    # SIGN is protocol-dependent. It is validated when present, but it
    # is not a mandatory link in the common transport chain. SPATEM's
    # current transport path does not emit cryptographic SIGN events.
    tx_counts = [
        tx.generate_ok,
        tx.encode_ok,
        tx.btp_tx_ok,
        tx.geonet_tx_ok,
        tx.access_tx_ok,
        tx.send_ok,
        tx.tx_complete,
    ]

    sign_consistent = (
        tx.sign_begin == 0
        or tx.sign_begin <= tx.sign_ok
    )

    tx_ok = (
        tx.tx_complete > 0
        and _monotonic_non_increasing(tx_counts)
        and tx.encode_begin <= tx.encode_ok
        and sign_consistent
        and tx.access_tx_begin >= tx.access_tx_ok
        and tx.send_begin >= tx.send_ok
    )

    criteria.append(
        Criterion(
            "Cadeia TX consistente",
            tx_ok,
            f"counts={tx_counts}",
        )
    )

    rx_stage_counts = [
        rx.raw_rx,
        rx.access_rx_ok,
        rx.geonet_rx_ok,
        rx.btp_rx_ok,
        rx.verify_ok,
        rx.decode_ok,
    ]

    replay_accounted = (
        rx.replay_ok + rx.replay_drop == rx.decode_ok
    )

    rx_ok = (
        rx.deliver_ok > 0
        and _monotonic_non_increasing(rx_stage_counts)
        and replay_accounted
        and rx.replay_ok == rx.reception_ok
        and rx.reception_ok == rx.deliver_ok
    )

    criteria.append(
        Criterion(
            "Cadeia RX consistente",
            rx_ok,
            (
                f"stages={rx_stage_counts} "
                f"replay_ok={rx.replay_ok} "
                f"replay_drop={rx.replay_drop} "
                f"replay_accounted={replay_accounted} "
                f"reception={rx.reception_ok} "
                f"deliver={rx.deliver_ok}"
            ),
        )
    )

    # Replay drops are an expected security/filtering outcome, not an
    # operational TX/RX failure. Actual failure events remain hard failures.
    criteria.append(
        Criterion(
            "Sem falhas TX/RX observadas",
            (
                tx.generate_fail == 0
                and tx.encode_fail == 0
                and tx.btp_tx_fail == 0
                and tx.sign_fail == 0
                and tx.send_fail == 0
                and rx.verify_fail == 0
                and rx.profile_check_fail == 0
                and rx.btp_rx_fail == 0
                and rx.decode_fail == 0
                and rx.semantic_validation_fail == 0
                and rx.sender_identity_fail == 0
                and rx.application_queue_full == 0
            ),
            (
                f"generate={tx.generate_fail} "
                f"encode={tx.encode_fail} "
                f"btp_tx={tx.btp_tx_fail} "
                f"sign={tx.sign_fail} "
                f"send={tx.send_fail} "
                f"btp_rx={rx.btp_rx_fail} "
                f"profile={rx.profile_check_fail} "
                f"verify={rx.verify_fail} "
                f"decode={rx.decode_fail} "
                f"semantic={rx.semantic_validation_fail} "
                f"identity={rx.sender_identity_fail} "
                f"queue={rx.application_queue_full} "
                f"replay_drop_filtered={rx.replay_drop}"
            ),
        )
    )

    vam_vrus = vam.vru_entities if vam is not None else 0
    identified_entities = max(conn.n_vehicles, vam_vrus)

    criteria.append(
        Criterion(
            "Veículos identificados",
            identified_entities >= 2,
            (
                f"n_vehicles={conn.n_vehicles} "
                f"vru_entities={vam_vrus}"
            ),
        )
    )

    criteria.append(
        Criterion(
            "Duplicados",
            dup.duplicated_keys == 0,
            (
                f"duplicated_keys={dup.duplicated_keys} "
                f"duplicate_count={dup.duplicate_count}"
            ),
        )
    )

    if vam is not None and vam.has_vam_traffic:
        vam_failures = (
            vam.generate_fail
            + vam.encode_fail
            + vam.btp_tx_fail
            + vam.crypto_verify_fail
            + vam.identity_binding_fail
            + vam.btp_rx_fail
            + vam.profile_check_fail
            + vam.decode_fail
            + vam.semantic_validation_fail
            + vam.sender_identity_fail
            + vam.application_queue_full
        )

        criteria.append(
            Criterion(
                "VAM sem falhas TX/RX",
                vam_failures == 0,
                (
                    f"generate={vam.generate_fail} "
                    f"encode={vam.encode_fail} "
                    f"btp_tx={vam.btp_tx_fail} "
                    f"verify={vam.crypto_verify_fail} "
                    f"identity={vam.identity_binding_fail} "
                    f"btp_rx={vam.btp_rx_fail} "
                    f"profile={vam.profile_check_fail} "
                    f"decode={vam.decode_fail} "
                    f"semantic={vam.semantic_validation_fail} "
                    f"sender_identity={vam.sender_identity_fail} "
                    f"queue={vam.application_queue_full} "
                    f"freshness_drop_filtered={vam.freshness_drop} "
                    f"replay_drop_filtered={vam.replay_drop}"
                ),
            )
        )

        tx_accounted = (
            vam.individual_tx_messages + vam.cluster_tx_messages
            == vam.btp_tx_ok
        )
        rx_accounted = (
            vam.individual_rx_messages + vam.cluster_rx_messages
            == vam.decode_ok
        )

        criteria.append(
            Criterion(
                "VAM mensagens, pacotes e membros distintos",
                tx_accounted and rx_accounted,
                (
                    f"messages={vam.vam_messages} "
                    f"physical_packets={vam.physical_packets} "
                    f"vrus={vam.vru_entities} "
                    f"clusters={vam.clusters} "
                    f"cluster_members={vam.cluster_members} "
                    f"tx_individual={vam.individual_tx_messages} "
                    f"tx_cluster={vam.cluster_tx_messages} "
                    f"rx_individual={vam.individual_rx_messages} "
                    f"rx_cluster={vam.cluster_rx_messages}"
                ),
            )
        )

    return ExitCriteriaResult(criteria=criteria)
