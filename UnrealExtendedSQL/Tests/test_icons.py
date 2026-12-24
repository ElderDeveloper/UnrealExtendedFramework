import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent / "EditorParity"))
import icons


class Icons(unittest.TestCase):
    def test_the_window_uses_the_shapes_of_the_html_editor(self):
        text = icons.page()
        if text is None:
            self.skipTest("The HTML editor is not beside this plugin.")
        self.assertEqual(icons.differences(text), [])


if __name__ == "__main__":
    unittest.main()
