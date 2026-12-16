#!/usr/bin/env python3
import hashlib, os, plistlib, shutil, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "scripts", "y35a"))
import diagnostic_launchd_beacon as B

SRC = os.environ.get("Y35A_ROOT_TREE",
                     "/Users/lingion_k/unixnu-offline-scratch/exp43-fixA/g3-672/unpacked/root-tree")


def digest_tree(root):
    out = {}
    for d, _, fs in os.walk(root):
        for f in fs:
            p = os.path.join(d, f)
            if os.path.islink(p):
                out[os.path.relpath(p, root)] = "L:" + os.readlink(p)
            else:
                out[os.path.relpath(p, root)] = hashlib.sha256(open(p, "rb").read()).hexdigest()
    return out


class Beacon(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.out = os.path.join(self.tmp, "out")
        if os.path.isdir(SRC):
            self.src = SRC
        else:
            self.src = os.path.join(self.tmp, "synthetic-root")
            for d in ("bin", "sbin", "System/Library/LaunchDaemons"):
                os.makedirs(os.path.join(self.src, d), exist_ok=True)
            open(os.path.join(self.src, "bin/cat"), "wb").write(b"\xfe\xed\xfa\xcf")
            open(os.path.join(self.src, "sbin/launchd"), "wb").write(b"\xfe\xed\xfa\xcf")
        self.before = digest_tree(self.src)

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def test_additive_only_and_source_untouched(self):
        r = B.build(self.src, self.out, "t1")
        self.assertEqual(digest_tree(self.src), self.before)
        after = digest_tree(self.out)
        for k, v in self.before.items():
            self.assertEqual(after[k], v, k)
        self.assertEqual(set(after) - set(self.before), set(r["added"]))

    def test_plist_uses_only_trustcached_cat(self):
        B.build(self.src, self.out, "t2")
        p = plistlib.load(open(os.path.join(self.out, B.PLIST_REL), "rb"))
        self.assertEqual(p["ProgramArguments"][0], "/bin/cat")
        self.assertEqual(p["StandardOutPath"], "/dev/console")
        self.assertTrue(p["RunAtLoad"])
        self.assertIn("Y35A-BEACON launchd-alive t2",
                      open(os.path.join(self.out, B.MARK_REL)).read())

    def test_refuses_existing_output(self):
        os.makedirs(self.out)
        with self.assertRaises(SystemExit):
            B.build(SRC, self.out, "t3")


if __name__ == "__main__":
    unittest.main()
