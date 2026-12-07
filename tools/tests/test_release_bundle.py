import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "ci" / "release"))
import bundle_libs


def elf_header(machine):
    header = bytearray(20)
    header[0:4] = b"\x7fELF"
    header[4] = 2  # ELFCLASS64
    header[5] = 1  # ELFDATA2LSB
    struct.pack_into("<H", header, 18, machine)
    return bytes(header)


class ReleaseBundleTests(unittest.TestCase):
    def test_parse_ldconfig_keeps_every_architecture(self):
        # A multilib host lists both classes under one soname: resolve() picks by the ELF header, not by the order.
        text = """
	libX11.so.6 (libc6,x86-64) => /lib/x86_64-linux-gnu/libX11.so.6
	libX11.so.6 (libc6) => /lib/i386-linux-gnu/libX11.so.6
	libz.so.1 (libc6,x86-64) => /lib/x86_64-linux-gnu/libz.so.1
"""
        entries = bundle_libs.parse_ldconfig(text)
        self.assertEqual(entries["libX11.so.6"],
                         ["/lib/x86_64-linux-gnu/libX11.so.6", "/lib/i386-linux-gnu/libX11.so.6"])
        self.assertEqual(entries["libz.so.1"], ["/lib/x86_64-linux-gnu/libz.so.1"])

    def test_elf_machine_reads_the_header(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "libtest.so.1"
            path.write_bytes(elf_header(bundle_libs.MACHINES["arm64"]))
            self.assertEqual(bundle_libs.elf_machine(path), 183)
            path.write_bytes(b"not an ELF file at all")
            self.assertIsNone(bundle_libs.elf_machine(path))
            self.assertIsNone(bundle_libs.elf_machine(Path(tmp) / "missing.so.1"))

    def test_system_libraries_stay_out_of_the_bundle(self):
        self.assertTrue(bundle_libs.is_system("libc.so.6"))
        self.assertTrue(bundle_libs.is_system("libgcc_s.so.1"))
        self.assertTrue(bundle_libs.is_system("libGL.so.1"))
        self.assertTrue(bundle_libs.is_system("libEGL.so.1"))
        self.assertFalse(bundle_libs.is_system("libX11.so.6"))
        self.assertFalse(bundle_libs.is_system("libxcb.so.1"))

    def test_resolve_picks_the_target_architecture(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            wrong, right = tmp / "wrong.so.1", tmp / "right.so.1"
            wrong.write_bytes(elf_header(3))  # EM_386
            right.write_bytes(elf_header(bundle_libs.MACHINES["x86_64"]))
            entries = {"libfoo.so.1": [str(wrong), str(right)]}
            self.assertEqual(bundle_libs.resolve(entries, "libfoo.so.1", 62), right)


if __name__ == "__main__":
    unittest.main()
