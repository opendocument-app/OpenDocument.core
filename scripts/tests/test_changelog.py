import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import changelog


class ChangelogTest(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.fragments = self.root / "changelog.d"
        self.fragments.mkdir()
        (self.fragments / "README.md").write_text("not an entry\n")
        self.changelog = self.root / "CHANGELOG.md"
        self.changelog.write_text("# Changelog\n\nIntro.\n\n## v1.0.0 - 2026-01-01\n\n- Old.\n")
        patch = mock.patch.object(changelog, "FRAGMENTS", self.fragments)
        patch.start()
        self.addCleanup(patch.stop)

    def write(self, name, text):
        (self.fragments / name).write_text(text)

    def test_groups_of_all_fragments_merge_by_name(self):
        self.write("a.md", "### Editing\n\n- One.\n\n### Bindings\n\n- Two.\n")
        self.write("b.md", "- Loose.\n\n### Editing\n\n- Three,\n  wrapped.\n")
        self.assertEqual(
            changelog.unreleased(),
            "- Loose.\n\n### Editing\n\n- One.\n- Three,\n  wrapped.\n\n### Bindings\n\n- Two.",
        )

    def test_no_entries_is_refused(self):
        with self.assertRaises(ValueError):
            changelog.unreleased()

    def test_a_section_heading_in_a_fragment_is_refused(self):
        self.write("a.md", "## v2.0.0\n\n- One.\n")
        with self.assertRaises(ValueError):
            changelog.unreleased()

    def test_cut_writes_the_section_above_the_last_and_deletes_the_fragments(self):
        self.write("a.md", "- New.\n")
        changelog.cut("v1.1.0", "2026-02-02", changelog=self.changelog)
        self.assertEqual(
            self.changelog.read_text(),
            "# Changelog\n\nIntro.\n\n## v1.1.0 - 2026-02-02\n\n- New.\n\n## v1.0.0 - 2026-01-01\n\n- Old.\n",
        )
        self.assertEqual([path.name for path in self.fragments.iterdir()], ["README.md"])

    def test_cut_refuses_a_version_that_has_a_section(self):
        self.write("a.md", "- New.\n")
        with self.assertRaises(ValueError):
            changelog.cut("v1.0.0", changelog=self.changelog)


if __name__ == "__main__":
    unittest.main()
