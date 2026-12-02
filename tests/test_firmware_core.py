import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent


class FirmwareCoreTest(unittest.TestCase):
    @unittest.skipUnless(shutil.which("g++"), "g++ is not installed")
    def test_host_behaviour(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name in ("test_distance_filter", "test_secplus2_counter", "test_secplus2_journal"):
                with self.subTest(name=name):
                    binary = pathlib.Path(tmp) / name
                    subprocess.run([
                        "g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        "-I", ROOT / "components/opengarage", ROOT / "tests" / (name + ".cpp"),
                        "-o", binary,
                    ], check=True)
                    subprocess.run([binary], check=True)


if __name__ == "__main__":
    unittest.main()
