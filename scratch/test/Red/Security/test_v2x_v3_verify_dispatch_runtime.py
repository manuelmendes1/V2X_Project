import json
import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


def repository_root(start):
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate

    raise RuntimeError("Não foi possível localizar a raiz do ns-3")


def cache_value(cache_path, key):
    prefix = key + ":"

    for line in cache_path.read_text().splitlines():
        if line.startswith(prefix) and "=" in line:
            return line.split("=", 1)[1].strip()

    raise RuntimeError(f"Chave ausente no CMakeCache: {key}")


def compile_flags(entry, production_source):
    raw = entry.get("arguments")

    if raw is None:
        raw = shlex.split(entry["command"])

    compiler = raw[0]
    flags = []
    skip_next = False

    paired_options = {"-o", "-MF", "-MT", "-MQ"}
    standalone_options = {"-c", "-MD", "-MMD", "-MP"}
    production_source = production_source.resolve()

    for argument in raw[1:]:
        if skip_next:
            skip_next = False
            continue

        if argument in paired_options:
            skip_next = True
            continue

        if argument in standalone_options:
            continue

        try:
            if Path(argument).resolve() == production_source:
                continue
        except (OSError, ValueError):
            pass

        flags.append(argument)

    if skip_next:
        raise RuntimeError("Opção de compilação sem argumento")

    return compiler, flags


class TestV2xV3VerifyDispatchRuntime(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))

        cache_path = cls.root / "cmake-cache/CMakeCache.txt"
        compile_db_path = cls.root / "cmake-cache/compile_commands.json"

        cls.vanetza_root = Path(
            cache_value(cache_path, "V2X_VANETZA_ROOT")
        ).resolve()

        geographiclib = Path(
            cache_value(cache_path, "V2X_GEOGRAPHICLIB_LIBRARY")
        ).resolve()

        cryptopp = Path(
            cache_value(cache_path, "V2X_CRYPTOPP_LIBRARY")
        ).resolve()

        source_root = cls.root / "scratch/vanetza_integration"

        production_sources = [
            source_root
            / "wrappers/vanetza/security/v2x_v3_verify_service.cc",
            source_root
            / "wrappers/vanetza/security/denm_v3_verify_service.cc",
            source_root
            / "wrappers/vanetza/security/v2x_v3_certificate_id.cc",
            source_root
            / "wrappers/vanetza/security/spatem_v3_verify_service.cc",
            source_root
            / "wrappers/vanetza/security/cpm_v3_verify_service.cc",
            source_root
            / "wrappers/vanetza/security/v2x_pki_path_validator.cc",
            source_root
            / "wrappers/vanetza/security/v2x_v3_crl_loader.cc",
            source_root
            / "wrappers/vanetza/security/v2x_v3_crl_manager.cc",
            source_root
            / "wrappers/vanetza/security/v2x_v3_crl_verifier.cc",
            source_root
            / "context/rx_bridge/rx_bridge_context.cc",
        ]

        test_source = (
            cls.root
            / "scratch/test/Red/Security/"
            "test_v2x_v3_verify_dispatch_runtime.cc"
        )

        for path in [
            *production_sources,
            test_source,
            geographiclib,
            cryptopp,
        ]:
            if not path.is_file():
                raise RuntimeError(f"Ficheiro/dependência inexistente: {path}")

        compile_db = json.loads(compile_db_path.read_text())

        dispatcher_source = production_sources[0]
        matching_entries = [
            entry for entry in compile_db
            if Path(entry["file"]).resolve() == dispatcher_source.resolve()
        ]

        if len(matching_entries) != 1:
            raise RuntimeError(
                "Esperava exatamente uma entrada compile_commands para "
                f"{dispatcher_source}; encontrei {len(matching_entries)}"
            )

        compiler, flags = compile_flags(
            matching_entries[0],
            dispatcher_source,
        )

        compiler_path = shutil.which(compiler) or compiler

        if not Path(compiler_path).is_file():
            raise RuntimeError(f"Compilador não encontrado: {compiler}")

        libraries = sorted(
            (cls.vanetza_root / "lib").glob("libvanetza_*.a")
        )

        if not libraries:
            raise RuntimeError(
                "Bibliotecas Vanetza não encontradas em "
                f"{cls.vanetza_root / 'lib'}"
            )

        core_candidates = sorted(
            (cls.root / "build/lib").glob("libns3*-core-default.so")
        )

        if len(core_candidates) != 1:
            raise RuntimeError(
                "Esperava exatamente uma biblioteca ns-3 core; encontrei "
                f"{len(core_candidates)}: {core_candidates}"
            )

        ns3_core = core_candidates[0]

        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="v2x-v3-dispatch-runtime-"
        )

        build_dir = Path(cls.tempdir.name)
        objects = []

        all_sources = [test_source, *production_sources]

        for index, source in enumerate(all_sources):
            obj = build_dir / f"dispatch_{index}.o"

            command = [
                compiler_path,
                *flags,
                "-c",
                str(source),
                "-o",
                str(obj),
            ]

            compiled = subprocess.run(
                command,
                cwd=cls.root,
                capture_output=True,
                text=True,
                check=False,
            )

            if compiled.returncode != 0:
                raise RuntimeError(
                    f"DISPATCH_RUNTIME_COMPILE=FAIL source={source}\n"
                    f"Command: {' '.join(command)}\n"
                    f"STDOUT:\n{compiled.stdout}\n"
                    f"STDERR:\n{compiled.stderr}"
                )

            objects.append(obj)

        cls.binary = build_dir / "test_v2x_v3_verify_dispatch_runtime"

        link_command = [
            compiler_path,
            *(str(obj) for obj in objects),
            f"-L{cls.vanetza_root / 'lib'}",
            f"-Wl,-rpath,{cls.vanetza_root / 'lib'}",
            "-Wl,--start-group",
            *(str(library) for library in libraries),
            "-Wl,--end-group",
            str(geographiclib),
            str(cryptopp),
            "-lssl",
            "-lcrypto",
            str(ns3_core),
            f"-Wl,-rpath,{ns3_core.parent}",
            "-pthread",
            "-o",
            str(cls.binary),
        ]

        linked = subprocess.run(
            link_command,
            cwd=cls.root,
            capture_output=True,
            text=True,
            check=False,
        )

        if linked.returncode != 0:
            raise RuntimeError(
                "DISPATCH_RUNTIME_LINK=FAIL\n"
                f"Command: {' '.join(link_command)}\n"
                f"STDOUT:\n{linked.stdout}\n"
                f"STDERR:\n{linked.stderr}"
            )

        cls.env = os.environ.copy()

        runtime_paths = [
            str(cls.vanetza_root / "lib"),
            str(geographiclib.parent),
            str(cryptopp.parent),
            str(ns3_core.parent),
            "/usr/local/lib",
        ]

        previous = cls.env.get("LD_LIBRARY_PATH", "")

        if previous:
            runtime_paths.append(previous)

        cls.env["LD_LIBRARY_PATH"] = ":".join(runtime_paths)

        print("DISPATCH_RUNTIME_COMPILE=PASS", flush=True)
        print("DISPATCH_RUNTIME_LINK=PASS", flush=True)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_production_dispatcher_rejects_v2_and_unconfigured_v3(self):
        result = subprocess.run(
            [str(self.binary)],
            cwd=self.root,
            env=self.env,
            capture_output=True,
            text=True,
            check=False,
        )

        output = result.stdout + result.stderr
        print(output, end="", flush=True)

        self.assertEqual(result.returncode, 0, msg=output)

        expected_markers = [
            "V2_CAM AID=36",
            "V2_VAM AID=638",
            "V3_CAM_NO_PKI AID=36",
            "V3_DENM_NO_PKI AID=37",
            "V3_SPATEM_NO_PKI AID=137",
            "V3_CPM_NO_PKI AID=639",
            "V3_VAM_UNSUPPORTED AID=638",
            "V3_UNKNOWN_UNSUPPORTED AID=999",
            "PROFILE_CAM AID=36 RESULT=PASS",
            "PROFILE_DENM AID=37 RESULT=PASS",
            "PROFILE_SPATEM AID=137 RESULT=PASS",
            "PROFILE_CPM AID=639 RESULT=PASS",
            "PROFILE_VAM AID=638 RESULT=PASS",
            "PROFILE_UNKNOWN AID=999 RESULT=PASS",
            "V2X_V3_VERIFY_DISPATCH_RUNTIME=PASS",
        ]

        for marker in expected_markers:
            self.assertIn(marker, output, msg=f"Marker ausente: {marker}\n{output}")

        self.assertEqual(
            output.count("RESULT=FAIL"),
            0,
            msg=output,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
