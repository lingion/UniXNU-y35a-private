#!/usr/bin/env python3
"""Contract test for the full native-y35a-tf-emmc-root-fallback-v4.patch (v3 + v4 delta).

Applies the patch to a pristine 494ffe1c copy (git archive, read-only source) and checks:
  1. no IOUUIDMatching()/boot-uuid-media resource matching in the eMMC fallback block
  2. stale gIOResources boot-uuid-media removed before IOMedia matching is built
  3. direct IOMedia + IOPropertyMatch{UUID} match, mediaProperty cleared
  4. fail-closed panic in the fallback block
  5. TF path still uses boot-uuid-media
"""
import os, re, shutil, subprocess, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
PATCH = os.path.join(HERE, "..", "patches", "xnu", "native-y35a-tf-emmc-root-fallback-v4.patch")
XNU = os.environ.get("Y35A_XNU_GIT", "/Users/lingion_k/unixnu-offline-scratch/exp43-prep/xnu")
BASE = os.environ.get("Y35A_XNU_BASE", "494ffe1c")
FILES = ["bsd/kern/bsd_init.c", "iokit/bsddev/IOKitBSDInit.cpp"]


def patch_iokit_text():
    text = open(PATCH).read()
    section = text.split("diff --git a/iokit/bsddev/IOKitBSDInit.cpp", 1)[1]
    return "\n".join(
        line[1:] for line in section.splitlines()
        if line.startswith(("+", " ")) and not line.startswith("+++")
    )


def applied_text():
    d = tempfile.mkdtemp()
    try:
        arc = subprocess.run(["git", "-C", XNU, "archive", BASE, *FILES], check=True, capture_output=True).stdout
        subprocess.run(["tar", "-x", "-C", d], input=arc, check=True)
        subprocess.run(["git", "init", "-q"], cwd=d, check=True)
        subprocess.run(["git", "apply", "--check", PATCH], cwd=d, check=True)
        subprocess.run(["git", "apply", PATCH], cwd=d, check=True)
        return open(os.path.join(d, FILES[1])).read()
    finally:
        shutil.rmtree(d)


class V4Full(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.t = applied_text() if os.path.isdir(XNU) else patch_iokit_text()
        m = re.search(r"if \(native_y35a_emmc_fallback_active && !matching\) \{(.*?)\n\t\}\n#endif", cls.t, re.S)
        assert m, "fallback block not found"
        cls.block = m.group(1)

    @unittest.skipUnless(os.path.isdir(XNU), "local XNU checkout not available")
    def test_patch_applies_cleanly_to_494ffe1c(self):
        self.assertIn("props->setObject", applied_text())

    def test_no_resource_matching_in_fallback(self):
        self.assertNotIn("IOUUIDMatching()", self.block)
        self.assertNotIn('mediaProperty = "boot-uuid-media"', self.block)

    def test_stale_resource_removed_first(self):
        i = self.block.find('removeProperty("boot-uuid-media")')
        j = self.block.find('serviceMatching("IOMedia")')
        self.assertTrue(0 <= i < j)

    def test_direct_uuid_match(self):
        self.assertIn('props->setObject("UUID", fallbackUUID)', self.block)
        self.assertIn("gIOPropertyMatchKey", self.block)
        self.assertIn("mediaProperty = 0;", self.block)

    def test_fail_closed(self):
        self.assertIn("panic(", self.block)

    def test_tf_path_unchanged(self):
        self.assertGreaterEqual(self.t.count('mediaProperty = "boot-uuid-media"'), 2)


if __name__ == "__main__":
    sys.exit(unittest.main())
