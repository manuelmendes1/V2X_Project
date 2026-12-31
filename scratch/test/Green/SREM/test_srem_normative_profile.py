import hashlib
import json
import os
import subprocess
import unittest
from pathlib import Path


EXPECTED_LOCAL_HASH = (
    "652bc65ced1c42c62d5c93d3959557b5457271c0c36419fcd78327d3b0081abf"
)
EXPECTED_V231_HASH = (
    "8381a329ed5259679bacc1919b8de16976d057828217d04a10a3b6946aa59596"
)
EXPECTED_V231_MODULE_HASHES = {
    "SREM-PDU-Descriptions.asn": EXPECTED_V231_HASH,
    "DSRC.asn": "c6c1de963ec43302da11aa491d8936d924e70a11f0d4732e23bcefde2e33339d",
    "DSRC-region.asn": "55b2592f630a0104a2d03db7faebd387c50a4345471969585faafa621b67c55a",
    "DSRC-addgrp-C.asn": "a5a97244c826797fc7dab4cf506a04fd1ec6a6369c31a9315b4d6ee5a4146da5",
    "ETSI-ITS-CDD.asn": "5b256fd75281a1403d8c6293409d59096f946faefa784ff99461c98f2c7d72b6",
}
EXPECTED_BASELINE_COMMIT = "a53fa4e9e4874a0e836165be0c489fb2aa0f7e4b"


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


class SremNormativeProfileTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = Path(__file__).resolve().parents[4]
        cls.profile = (
            cls.root
            / "scratch/vanetza_integration/srem/profile/srem_normative_profile.json"
        )
        cls.evidence_dir = cls.root / "scratch/test/Green/SREM/evidence"
        cls.normative_dir = cls.root / "scratch/docs/SREM/normative"

    def test_profile_constants_hashes_and_decision(self):
        self.assertTrue(self.profile.is_file())
        self.assertTrue((self.evidence_dir / "source.md").is_file())
        data = json.loads(self.profile.read_text())

        self.assertEqual(data["messageId"], 9)
        self.assertEqual(data["protocolVersion"], 2)
        self.assertEqual(data["itsAid"], 140)
        self.assertEqual(data["btpDestinationPort"], 2007)
        self.assertEqual(data["sspVersion"], 3)
        self.assertEqual(data["asn1LocalSchema"], "ETSI TS 103 301 V2.1.1")
        self.assertEqual(data["asn1LocalHash"], EXPECTED_LOCAL_HASH)
        self.assertEqual(data["asn1V231PublishedSchema"], "ETSI TS 103 301 V2.3.1")
        self.assertEqual(data["asn1V231PublishedHash"], EXPECTED_V231_HASH)
        self.assertEqual(data["asn1V231ModuleHashes"], EXPECTED_V231_MODULE_HASHES)
        self.assertEqual(data["normativeGate"], "CLOSED_WITH_DOCUMENTED_DEVIATION")
        self.assertEqual(data["vanetzaPrefixDecision"], "KEEP_26_02")
        self.assertEqual(data["conformanceClaim"], "NONE_FOR_V2_3_1_PRODUCTION_CODEC")
        self.assertEqual(data["executableBaseline"]["vanetzaVersion"], "26.02")
        self.assertEqual(
            data["executableBaseline"]["asn1Schema"], "ETSI TS 103 301 V2.1.1"
        )
        self.assertEqual(
            data["executableBaseline"]["asn1Hash"], EXPECTED_LOCAL_HASH
        )
        self.assertEqual(data["v231Bindings"], "ISOLATED_PROBE_ONLY_NOT_LINKED_TO_PRODUCTION")
        self.assertEqual(data["v231ProbeEvidence"]["positiveUperVectors"], 7)
        self.assertEqual(data["v231ProbeEvidence"]["positiveUperMatches"], 7)
        self.assertEqual(data["v231ProbeEvidence"]["negativeInvalidScalars"], 13)
        self.assertEqual(data["v231ProbeEvidence"]["negativeInvalidScalarFailures"], 0)
        self.assertEqual(data["v231ProbeEvidence"]["enumExtensionRuntimeGaps"], 2)
        self.assertEqual(data["v231ProbeEvidence"]["runtimeCardinalityGaps"], 0)
        self.assertEqual(data["v231ProbeEvidence"]["probeValidation"], "PASS")
        self.assertTrue(data["providerSemantics"]["neutralModelServiceProvider"])
        self.assertTrue(data["providerSemantics"]["sspValidatorChecksServiceProvider"])
        self.assertFalse(
            data["providerSemantics"]["productionCodecSerializesServiceProvider"]
        )
        self.assertFalse(data["providerSemantics"]["productionCodecSerializesOcit"])
        self.assertEqual(data["providerSemantics"]["v231ProbeServiceProviderOcit"], "PASS")

        for name, expected in EXPECTED_V231_MODULE_HASHES.items():
            module = self.normative_dir / "v231" / name
            self.assertTrue(module.is_file(), name)
            self.assertEqual(sha256(module), expected, name)
        local_module = self.normative_dir / "v211" / "TS103301v211-SREM.asn"
        self.assertTrue(local_module.is_file())
        self.assertEqual(sha256(local_module), EXPECTED_LOCAL_HASH)

        decision = self.root / data["normativeDecision"]
        report = self.root / data["normativeCompatibilityReport"]
        self.assertTrue(decision.is_file())
        self.assertTrue(report.is_file())
        decision_text = decision.read_text()
        for token in (
            "G-12.1-NORM",
            "G-12.1-VANETZA",
            "Vanetza 26.02",
            "TS 103 301 V2.1.1",
            "ETSI TS 103 301 V2.3.1",
            "serviceProviderId",
            "ocit",
            "DECIDED_WITH_SCOPE_LIMIT",
        ):
            self.assertIn(token, decision_text)

        source_text = (self.evidence_dir / "source.md").read_text()
        self.assertIn(EXPECTED_BASELINE_COMMIT, source_text)
        self.assertIn(
            "scratch/docs/SREM/ETAPA_12_1_NORMATIVE_BASELINE_DECISION.md",
            source_text,
        )
        self.assertIn("G-12.1-NORM", source_text)
        print("SREM_NORMATIVE_PROFILE=PASS")

    def test_normative_evidence_markers_and_audit_facts(self):
        audit = (self.normative_dir / "evidence/asn1_audit.txt").read_text()
        for marker in (
            "SREM_ASN1_V231_HASH=PASS",
            "ASN1_AUDIT_FAILURES=0",
            "ASN1_AUDIT=PASS",
            "DEFINITIONS_V211=1 DEFINITIONS_V231=1 COMMON=1 CHANGED=0 ADDED=0 REMOVED=0",
            "DEFINITIONS_V211=172 DEFINITIONS_V231=180 COMMON=171 CHANGED=2 ADDED=9 REMOVED=1",
            "DEFINITIONS_V211=135 DEFINITIONS_V231=339 COMMON=134 CHANGED=58 ADDED=205 REMOVED=1",
            "REQUESTORDESCRIPTION_V231_FIELDS=id,type,position,name,routeName,transitStatus,transitOccupancy,transitSchedule,regional,ocit,serviceProviderId",
            "PROVIDER_V231_FIELDS=countryCode:CountryCode,providerIdentifier:IssuerIdentifier",
            "COUNTRYCODE_V231=BIT STRING ( SIZE ( 10 ) )",
            "ISSUERIDENTIFIER_V231=INTEGER ( 0 .. 16383 )",
            "OFFICIAL_README_CDD_VERSION_DISCREPANCY=RESOLVED_TO_4.1_NOT_4.4",
        ):
            self.assertIn(marker, audit)

        validation = (
            self.normative_dir / "evidence/probe_validation.txt"
        ).read_text()
        for marker in (
            "POSITIVE_VECTOR_CASES=7",
            "POSITIVE_VECTOR_MATCHES=7",
            "SREM_REQUESTOR_DESCRIPTION_UPER=PASS",
            "NEGATIVE_INVALID_SCALARS=13",
            "ENUM_EXTENSION_RUNTIME_GAPS=2",
            "RUNTIME_CARDINALITY_GAPS=0",
            "SREM_NEGATIVE_CONFORMANCE=PASS",
            "SREM_PROBE_VALIDATION=PASS",
            "PROBE_VALIDATION_FAILURES=0",
        ):
            self.assertIn(marker, validation)

        environment = (
            self.normative_dir / "evidence/environment.txt"
        ).read_text()
        for marker in (
            "ASN1C_SHA256=5255c65ce40345b7524641ee66a8860ad308441a94d7713a84f83ee4623fcd96",
            "RAW_C_FILES=547",
            "RAW_H_FILES=548",
            "NORMALIZED_C_FILES=547",
            "NORMALIZED_H_FILES=550",
            "C_SOURCES_BYTE_IDENTICAL=PASS",
            "GENERATED_OBJECTS=547",
            "SKELETON_OBJECTS=213",
            "COMPILE_ERRORS=0",
            "LINKED_BINARIES=2",
            "HOME_PATH_SCAN=PASS",
            "SREM_NORMATIVE_PROBE_EVIDENCE=PASS",
        ):
            self.assertIn(marker, environment)

        negative = (
            self.normative_dir / "evidence/negative_probe_runtime.txt"
        ).read_text()
        self.assertIn(
            "ENUM_EXTENSION_RUNTIME_GAP=BatteryStatus_EXTENSION_4:CONSTRAINT=REJECT:UPER=REJECT",
            negative,
        )
        self.assertIn(
            "ENUM_EXTENSION_RUNTIME_GAP=PriorityRequestType_EXTENSION_4:CONSTRAINT=REJECT:UPER=REJECT",
            negative,
        )
        print("SREM_ASN1_V231_HASH=PASS")

    def test_worktree_preserved_and_repository_visible(self):
        repository_root = Path(
            os.environ.get("GITHUB_WORKSPACE", str(self.root))
        ).resolve()
        result = subprocess.run(
            ["git", "status", "--short", "--branch"],
            cwd=repository_root,
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0)
        status_lines = result.stdout.splitlines()
        branch_headers = [line for line in status_lines if line.startswith("## ")]
        self.assertEqual(len(branch_headers), 1, result.stdout)
        changed_paths = [
            line for line in status_lines if line and not line.startswith("## ")
        ]
        self.assertEqual(changed_paths, [], msg=f"Worktree is not clean:\n{result.stdout}")

        visible_paths = (
            "scratch/docs/SREM/ETAPA_12_1_NORMATIVE_BASELINE_DECISION.md",
            "scratch/docs/SREM/normative/V211_V231_COMPATIBILITY_REPORT.md",
            "scratch/docs/SREM/normative/evidence/asn1_audit.txt",
            "scratch/docs/SREM/normative/scripts/audit_asn1.py",
            "scratch/docs/SREM/normative/v231/SREM-PDU-Descriptions.asn",
        )
        for relative_path in visible_paths:
            check = subprocess.run(
                ["git", "check-ignore", "--no-index", relative_path],
                cwd=repository_root,
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(check.returncode, 1, relative_path)
            self.assertEqual(check.stdout.strip(), "", relative_path)


if __name__ == "__main__":
    unittest.main()
