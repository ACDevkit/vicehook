import unittest
from vice_overlay import choose


class WindowSelection(unittest.TestCase):
    # ID, PID, dimensions, fullscreen, explicit overlay class, depth 32
    game = (1, 42, (3840, 2160), True, False, False)
    overlay = (2, 42, (3840, 2160), True, False, True)

    def test_both_fullscreen(self):
        for rows in ([self.game, self.overlay], [self.overlay, self.game]):
            self.assertEqual(choose(rows), (1, 2))

    def test_unrelated_windows(self):
        for other in [(2, 99, *self.overlay[2:]),
                      (2, 42, (800, 600), True, False, True)]:
            self.assertIsNone(choose([self.game, other]))

    def test_missing_or_ambiguous(self):
        self.assertIsNone(choose([self.game]))
        self.assertIsNone(choose([self.game, self.overlay, (3, *self.overlay[1:])]))
