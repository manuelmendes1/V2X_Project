from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[4]
INTEGRATION = ROOT / "scratch/vanetza_integration"


class TestTxBridgeScopeWiring(unittest.TestCase):
    SITES = {
        "DENM": INTEGRATION / "denm/sender/denm_sender.cc",
        "CPM": INTEGRATION / "cpm/service/cpm_service.cc",
        "SPATEM": INTEGRATION / "spatem/service/spatem_service.cc",
    }

    def test_tx_sites_use_raii_scope_and_release_on_success(self):
        for name, path in self.SITES.items():
            with self.subTest(site=name):
                source = path.read_text()

                self.assertEqual(
                    source.count(
                        "TxBridgeScope txBridgeScope(context);"
                    ),
                    1,
                    f"{name}_SCOPE_NOT_UNIQUE",
                )
                self.assertEqual(
                    source.count("txBridgeScope.Release();"),
                    1,
                    f"{name}_RELEASE_NOT_UNIQUE",
                )
                self.assertNotIn(
                    "TxBridgeContext::Push",
                    source,
                    f"{name}_MANUAL_PUSH",
                )
                self.assertNotIn(
                    "TxBridgeContext::Pop()",
                    source,
                    f"{name}_MANUAL_POP",
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
