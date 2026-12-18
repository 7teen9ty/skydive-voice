"""Run with python -I -B Checks/test_numbers.py. No MLX or external packages."""
from pathlib import Path
from runpy import run_path
import unittest

normalize = run_path(str(Path(__file__).resolve().parents[1] / "Resources" / "number_words.py"))["normalize_numbers"]


class NumberWords(unittest.TestCase):
    def pairs(self, examples, lang="Russian"):
        for source, expected in examples:
            with self.subTest(source=source):
                self.assertEqual(normalize(source, lang), expected)
                self.assertEqual(normalize(expected, lang), expected)

    def test_fixture(self):
        self.pairs([("Встреча в 15 часов 30 минут, кабинет 24.",
                     "Встреча в пятнадцать часов тридцать минут, кабинет двадцать четыре.")])

    def test_whole_numbers(self):
        self.pairs([
            ("0, 9, 10, 11 и 19.", "ноль, девять, десять, одиннадцать и девятнадцать."),
            ("– 740 и 981!", "– семьсот сорок и девятьсот восемьдесят один!"),
            ("1 002 003", "один миллион две тысячи три"),
            ("101\u202f000", "сто одна тысяча"),
            ("112\u00a0000", "сто двенадцать тысяч"),
            ("2 000 001 024", "два миллиарда одна тысяча двадцать четыре"),
            ("21 000 000 000 000", "двадцать один триллион"),
            ("Код 007", "Код ноль ноль семь"),
            ("+8, -7, −10", "плюс восемь, минус семь, минус десять"),
            ("1 минута, 22 секунды и 31 минуту", "одна минута, двадцать две секунды и тридцать одну минуту"),
            ("1 неделя, 1 неделю, 2 недели", "одна неделя, одну неделю, две недели"),
            ("Кабинет №24 и № 12", "Кабинет номер двадцать четыре и номер двенадцать"),
            ("Кабинет: 24. Этаж 3?", "Кабинет: двадцать четыре. Этаж три?"),
        ])

    def test_fraction_and_percent(self):
        self.pairs([
            ("−1,5%", "минус одна целая пять десятых процента"),
            ("0.02", "ноль целых две сотых"),
            ("1,001", "одна целая одна тысячная"),
            ("12,21", "двенадцать целых двадцать одна сотая"),
            ("1%, 2 %, 11%, 14%, 21%, 25%", "один процент, два процента, одиннадцать процентов, "
                                         "четырнадцать процентов, двадцать один процент, двадцать пять процентов"),
        ])

    def test_clock(self):
        self.pairs([
            ("Сейчас 15:30.", "Сейчас пятнадцать часов тридцать минут."),
            ("01:02:05", "один час две минуты пять секунд"),
            ("22:01", "двадцать два часа одна минута"),
            ("В 22:01", "В двадцать два часа одну минуту"),
            ("09:00", "девять часов"),
        ])

    def test_english(self):
        self.pairs([
            ("We have 24 items.", "We have twenty four items."),
            ("-1,234.05%", "minus one thousand two hundred thirty four point zero five percent"),
            ("At 09:05.", "At nine oh five."),
            ("At 15:00.", "At fifteen hundred."),
            ("Room 007", "Room zero zero seven"),
            ("+12 and 15", "plus twelve and fifteen"),
        ], "English")

    def test_protected(self):
        for lang in ("Russian", "English"):
            texts = (
                "", "   ", "Привет! Hello?", "Qwen3-TTS 0.6B, B52 и 4K",
                "https://example.org:8080/items/2?q=4#5", "www.example.net/a/123", "foo.ru/1?q=42",
                "a+123@b.com", "path/to/42/file", "file-234.mp3",
                "v2.0 0.33.0 192.168.0.1:80 127.0.0.1",
                "ID: 00241", "id=123", "version 5.1", "версия 3.2", "MLX 0.33.0",
                "18.12.2026", "2026-12-18", "01/02/03", "10:77", "25:00",
                "+7 (999) 000-22-11", "+79991234567",
                "4-й", "2026-го", "2nd", "ABC-45", "1/2", "5-6", "#123", "`x = 42`",
            )
            self.pairs([(s, s) for s in texts], lang)
        self.pairs([("См. https://example.org/items/2 и 24.", "См. https://example.org/items/2 и двадцать четыре.")])

    def test_large(self):
        self.assertEqual(normalize("1" * 5000, "Russian").split(), ["один"]*5000)


if __name__ == "__main__":
    unittest.main()
