"""Offline SP siege log checks. Synthetic rows are not gameplay measurements."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from check_siege import verify_siege


class SiegeActions(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.run = Path(tmp.name)
        for name, turn in [('t000', 109), ('final', 110)]:
            (self.run / (name + '-summary.txt')).write_text(f'turn {turn}, map 80x52\n')
        (self.run / 'Logs').mkdir()
        self.defer = 'SP4 Defer x=39 y=19 unit=-1 adjacent=2 approaching=0 fire=0 cover=0 damage=34'
        self.shot = 'SP5 Bombard x=39 y=19 unit=70 tx=39 ty=19 hp=18 remaining=1'
        self.flank = 'SP5 Attrition x=39 y=19 unit=71 tx=40 ty=19 hp=18 remaining=18'
        self.rally = 'SP5 Rally x=39 y=19 unit=72 tx=39 ty=20 hp=1 remaining=1'
        self.resume = 'SP5 Resume x=39 y=19 unit=72 tx=39 ty=19 hp=1 remaining=1'

    def check(self, *rows):
        text = ''.join(f'109, Greece, no zone, {line}\n' for line in rows)
        (self.run / 'Logs' / 'playertacticalailog.csv').write_text(text)
        with patch('check_siege.ai_majors', return_value={'Greece'}):
            return verify_siege(self.run)

    def test_resume_is_not_a_launch(self):
        counts = self.check(self.defer, self.defer, self.flank, self.shot, self.rally, self.resume)
        for name in ('deferrals', 'Bombard', 'Attrition', 'Rally', 'Resume'):
            self.assertEqual(counts[name], 1)
        self.assertEqual(counts['launched'], 0)

    def test_pause_required_at_same_city(self):
        with self.assertRaisesRegex(ValueError, 'without a delay'):
            self.check(self.defer.replace('x=39', 'x=38'), self.shot)

    def test_suppression_spends_the_shooter(self):
        suppress = self.defer.replace('Defer', 'Suppress').replace('unit=-1', 'unit=70')
        self.assertEqual(self.check(suppress, self.flank)['Attrition'], 1)
        with self.assertRaisesRegex(ValueError, 'repeated supporting shot'):
            self.check(suppress, self.shot)

    def test_processed_shooter_cannot_double_fire(self):
        with self.assertRaisesRegex(ValueError, 'repeated supporting shot'):
            self.check(self.defer, self.flank, self.shot.replace('unit=70', 'unit=71'))

    def test_zero_hp_before_melee_capture(self):
        rally = self.rally.replace('hp=1 remaining=1', 'hp=0 remaining=0')
        self.assertEqual(self.check(self.defer, rally)['Rally'], 1)
        with self.assertRaisesRegex(ValueError, 'health'):
            self.check(self.defer, self.shot.replace('hp=18', 'hp=0'))

    def test_invalid_targets(self):
        for bad in (self.shot.replace('hp=18', 'hp=1'), self.flank.replace('tx=40', 'tx=39'),
                    self.rally.replace('ty=20', 'ty=19'), self.resume.replace('remaining=1', 'remaining=0')):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                self.check(self.defer, bad)


if __name__ == '__main__':
    unittest.main()
