import importlib.util
import contextlib
import io
import json
import os
import tempfile
import unittest
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[3]
SCRIPT_PATH = REPO_ROOT / "tools" / "ota" / "gen_ota_package.py"
SCANPEN_DIR = REPO_ROOT / "apps" / "scanpen"
PARTITIONS_YAML = SCANPEN_DIR / "res" / "partitions.yaml"
SMART_DOOR_LOCK_PARTITIONS_YAML = REPO_ROOT / "apps" / "smart-door-lock" / "res" / "partitions.yaml"


def load_packager_module():
    spec = importlib.util.spec_from_file_location("gen_ota_package", SCRIPT_PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _relpath(path, base_dir):
    return Path(os.path.relpath(str(path), str(base_dir))).as_posix()


class GenOtaPackageTests(unittest.TestCase):
    def setUp(self):
        self.mod = load_packager_module()
        self.tmp = tempfile.TemporaryDirectory()
        self.tmp_path = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def write_bin(self, name, size):
        path = self.tmp_path / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(bytes([0x5A]) * size)
        return path

    def write_package_list(self, payload):
        path = self.tmp_path / "ota_package.json"
        path.write_text(json.dumps(payload), encoding="utf-8")
        return path

    def write_package_list_at(self, relative_path, payload):
        path = self.tmp_path / relative_path
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(payload), encoding="utf-8")
        return path

    def build_config(self, image_specs):
        return self.mod.build_ota_input_config(
            partitions_yaml=PARTITIONS_YAML,
            image_specs=image_specs,
            project_dir=SCANPEN_DIR,
            flash_xip_base=0x30000000,
            repo_root=REPO_ROOT,
        )

    def assert_argparse_error(self, argv):
        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit):
                self.mod.parse_args(argv)

    def test_package_list_without_only_selects_default_images(self):
        package_list = self.write_package_list({
            "version": 1,
            "default": ["cp"],
            "images": [
                {"name": "ap", "partition": "ap", "path": "ap.bin"},
                {"name": "cp", "partition": "cp", "path": "cp.bin"},
                {"name": "flash_algo", "partition": "flash_algo", "path": "algo/algo.bin"},
            ],
        })

        specs = self.mod.image_specs_from_package_list(
            package_list_path=package_list,
            project_dir=SCANPEN_DIR,
            selected_names=None,
            path_overrides={},
            repo_root=REPO_ROOT,
        )

        self.assertEqual(["cp"], [spec.partition for spec in specs])
        self.assertEqual(package_list.parent / "cp.bin", specs[0].path)

    def test_package_list_without_default_selects_all_configured_images(self):
        package_list = self.write_package_list({
            "version": 1,
            "images": [
                {"name": "ap", "partition": "ap", "path": "ap.bin"},
                {"name": "cp", "partition": "cp", "path": "cp.bin"},
            ],
        })

        specs = self.mod.image_specs_from_package_list(
            package_list_path=package_list,
            project_dir=SCANPEN_DIR,
            selected_names=None,
            path_overrides={},
            repo_root=REPO_ROOT,
        )

        self.assertEqual(["ap", "cp"], [spec.partition for spec in specs])

    def test_package_list_paths_are_relative_to_package_list_directory(self):
        package_list = self.write_package_list_at("variant/ota_package.json", {
            "version": 1,
            "default": ["ap"],
            "images": [{"name": "ap", "partition": "ap", "path": "ap.bin"}],
        })

        specs = self.mod.image_specs_from_package_list(
            package_list_path=package_list,
            project_dir=SCANPEN_DIR,
            selected_names=None,
            path_overrides={},
            repo_root=REPO_ROOT,
        )

        self.assertEqual(package_list.parent / "ap.bin", specs[0].path)

    def test_init_package_list_excludes_boot_and_defaults_to_full_upgrade(self):
        package_list = self.mod.init_package_list_from_partitions(
            partitions_yaml=SMART_DOOR_LOCK_PARTITIONS_YAML,
            package_list_path=self.tmp_path / "ota_package.json",
            repo_root=REPO_ROOT,
        )

        self.assertEqual(1, package_list["version"])
        self.assertEqual(
            _relpath(SMART_DOOR_LOCK_PARTITIONS_YAML, self.tmp_path),
            package_list["partitions"],
        )
        image_names = [entry["name"] for entry in package_list["images"]]
        self.assertEqual(image_names, package_list["default"])
        self.assertNotIn("boot", image_names)
        self.assertNotIn("easyflash", image_names)
        self.assertNotIn("nvds", image_names)
        self.assertIn("face_verify_thinker", image_names)
        self.assertIn("tone", image_names)

    def test_partition_path_resolves_from_package_list_field(self):
        package_list_path = self.tmp_path / "variant" / "ota_package.json"
        package_list_path.parent.mkdir(parents=True, exist_ok=True)
        package_list_path.write_text(json.dumps({
            "version": 1,
            "partitions": "boards/single/partitions.yaml",
            "images": [],
        }), encoding="utf-8")

        resolved_package_list, resolved_partitions = self.mod.resolve_package_inputs(
            repo_root=REPO_ROOT,
            package_list_arg=str(package_list_path),
            partitions_arg=None,
        )

        self.assertEqual(package_list_path, resolved_package_list)
        self.assertEqual(
            package_list_path.parent / "boards" / "single" / "partitions.yaml",
            resolved_partitions,
        )

    def test_partition_path_defaults_to_package_list_directory(self):
        package_list_path = self.tmp_path / "variant" / "ota_package.json"
        package_list_path.parent.mkdir(parents=True, exist_ok=True)
        package_list_path.write_text(json.dumps({
            "version": 1,
            "images": [],
        }), encoding="utf-8")

        _, resolved_partitions = self.mod.resolve_package_inputs(
            repo_root=REPO_ROOT,
            package_list_arg=str(package_list_path),
            partitions_arg=None,
        )

        self.assertEqual(package_list_path.parent / "partitions.yaml", resolved_partitions)

    def test_partition_path_defaults_for_new_package_list(self):
        package_list_path = self.tmp_path / "variant" / "ota_package.json"

        _, resolved_partitions = self.mod.resolve_package_inputs(
            repo_root=REPO_ROOT,
            package_list_arg=str(package_list_path),
            partitions_arg=None,
        )

        self.assertEqual(package_list_path.parent / "partitions.yaml", resolved_partitions)

    def test_partition_argument_overrides_package_list_field(self):
        package_list_path = self.tmp_path / "variant" / "ota_package.json"
        override_path = self.tmp_path / "override" / "partitions.yaml"
        package_list_path.parent.mkdir(parents=True, exist_ok=True)
        package_list_path.write_text(json.dumps({
            "version": 1,
            "partitions": "boards/single/partitions.yaml",
            "images": [],
        }), encoding="utf-8")

        _, resolved_partitions = self.mod.resolve_package_inputs(
            repo_root=REPO_ROOT,
            package_list_arg=str(package_list_path),
            partitions_arg=str(override_path),
        )

        self.assertEqual(override_path, resolved_partitions)

    def test_package_ota_uses_local_packager_script(self):
        calls = []

        original_check_call = self.mod.subprocess.check_call
        try:
            self.mod.subprocess.check_call = lambda argv: calls.append(argv)
            self.mod.package_ota(REPO_ROOT, self.tmp_path / "ota-input.json", self.tmp_path / "update.txz")
        finally:
            self.mod.subprocess.check_call = original_check_call

        self.assertEqual(1, len(calls))
        self.assertEqual(str(REPO_ROOT / "tools" / "ota" / "package_ota.py"), calls[0][1])

    def test_package_list_argument_is_required(self):
        self.assert_argparse_error(["--dry-run"])

    def test_project_argument_is_removed(self):
        self.assert_argparse_error([
            "--project",
            "apps/scanpen",
            "--package-list",
            "apps/scanpen/res/ota_package.json",
        ])

    def test_package_list_only_overrides_default_selection(self):
        package_list = self.write_package_list({
            "version": 1,
            "default": ["ap", "cp", "flash_algo"],
            "images": [
                {"name": "ap", "partition": "ap", "path": "ap.bin"},
                {"name": "cp", "partition": "cp", "path": "cp.bin"},
                {"name": "flash_algo", "partition": "flash_algo", "path": "algo/algo.bin"},
            ],
        })

        specs = self.mod.image_specs_from_package_list(
            package_list_path=package_list,
            project_dir=SCANPEN_DIR,
            selected_names=["cp"],
            path_overrides={"cp": Path("build/scanpen.bin")},
            repo_root=REPO_ROOT,
        )

        self.assertEqual(["cp"], [spec.partition for spec in specs])
        self.assertEqual(REPO_ROOT / "build" / "scanpen.bin", specs[0].path)

    def test_image_path_override_without_only_keeps_full_selection(self):
        package_list = self.write_package_list({
            "version": 1,
            "images": [
                {"name": "ap", "partition": "ap", "path": "ap.bin"},
                {"name": "cp", "partition": "cp", "path": "cp.bin"},
            ],
        })
        args = self.mod.parse_args([
            "--package-list",
            str(package_list),
            "--image",
            "cp=build/cp-override.bin",
        ])

        specs = self.mod.selected_image_specs(
            args=args,
            package_list_path=package_list,
            project_dir=SCANPEN_DIR,
            repo_root=REPO_ROOT,
        )

        self.assertEqual(["ap", "cp"], [spec.partition for spec in specs])
        self.assertEqual(package_list.parent / "ap.bin", specs[0].path)
        self.assertEqual(REPO_ROOT / "build" / "cp-override.bin", specs[1].path)

    def test_package_list_rejects_unknown_selected_name(self):
        package_list = self.write_package_list({
            "version": 1,
            "default": ["cp"],
            "images": [{"name": "cp", "partition": "cp", "path": "cp.bin"}],
        })

        with self.assertRaisesRegex(ValueError, "unknown OTA image"):
            self.mod.image_specs_from_package_list(
                package_list_path=package_list,
                project_dir=SCANPEN_DIR,
                selected_names=["missing"],
                path_overrides={},
                repo_root=REPO_ROOT,
            )

    def test_resolves_partition_images_to_package_targets(self):
        ap = self.write_bin("ap.bin", 16)
        cp = self.write_bin("cp.bin", 32)
        algo = self.write_bin("algo.bin", 64)
        emmc_hash = self.write_bin("wordseg_hash.bin", 128)

        config = self.build_config([
            self.mod.ImageSpec("ap", ap),
            self.mod.ImageSpec("cp", cp),
            self.mod.ImageSpec("flash_algo", algo),
            self.mod.ImageSpec("emmc_wordseg_hash", emmc_hash),
        ])

        images = config["apps"][0]["images"]
        self.assertEqual("scanpen", config["apps"][0]["app_name"])
        self.assertEqual(
            [
                {
                    "bin_path": str(ap),
                    "target": {"type": "nor", "addr": "0x30040000"},
                },
                {
                    "bin_path": str(cp),
                    "target": {"type": "nor", "addr": "0x30A00000"},
                },
                {
                    "bin_path": str(algo),
                    "target": {"type": "nor", "addr": "0x30220000"},
                },
                {
                    "bin_path": str(emmc_hash),
                    "target": {"type": "sdraw", "addr": "0x10000000"},
                },
            ],
            images,
        )

    def test_rejects_unknown_partition(self):
        image = self.write_bin("unknown.bin", 16)

        with self.assertRaisesRegex(ValueError, "unknown partition"):
            self.build_config([self.mod.ImageSpec("missing", image)])

    def test_rejects_oversized_image(self):
        image = self.write_bin("cp-too-large.bin", 0x500000 + 1)

        with self.assertRaisesRegex(ValueError, "exceeds partition size"):
            self.build_config([self.mod.ImageSpec("cp", image)])

    def test_rejects_boot_partition(self):
        image = self.write_bin("boot.bin", 16)

        with self.assertRaisesRegex(ValueError, "boot partition is not supported"):
            self.build_config([self.mod.ImageSpec("boot", image)])

    def test_parse_image_spec_accepts_name_with_optional_path(self):
        spec = self.mod.parse_image_spec("cp=build/scanpen.bin")
        self.assertEqual("cp", spec.name)
        self.assertEqual(Path("build/scanpen.bin"), spec.path)

        spec = self.mod.parse_image_spec("ap")
        self.assertEqual("ap", spec.name)
        self.assertIsNone(spec.path)

        with self.assertRaisesRegex(ValueError, "invalid --image"):
            self.mod.parse_image_spec("=build/scanpen.bin")

    def test_write_config_json(self):
        image = self.write_bin("cp.bin", 16)
        config = self.build_config([self.mod.ImageSpec("cp", image)])
        output = self.tmp_path / "ota-input.json"

        self.mod.write_json_config(config, output)

        loaded = json.loads(output.read_text(encoding="utf-8"))
        self.assertEqual(config, loaded)

    def test_scanpen_package_list_includes_packable_emmc_resources(self):
        package_list = self.mod.load_package_list(SCANPEN_DIR / "res" / "ota_package.json")
        images = {entry["partition"]: entry for entry in package_list["images"]}

        self.assertEqual(
            {
                "ap": "ap.bin",
                "cp": "cp.bin",
                "flash_algo": "algo/algo.bin",
                "emmc_algo": "algo/algo_emmc.bin",
                "emmc_wordseg_hash": "algo/wordseg_hash.bin",
                "emmc_wordseg_data": "algo/wordseg_data.bin",
            },
            {
                name: images[name]["path"]
                for name in (
                    "ap",
                    "cp",
                    "flash_algo",
                    "emmc_algo",
                    "emmc_wordseg_hash",
                    "emmc_wordseg_data",
                )
            },
        )
        self.assertNotIn("emmc_fs", images)


if __name__ == "__main__":
    unittest.main()
