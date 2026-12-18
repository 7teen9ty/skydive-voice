"""Conservative text expansion for Russian and English speech. No locale changes."""
import re

_RU = ("ноль один два три четыре пять шесть семь восемь девять десять одиннадцать "
       "двенадцать тринадцать четырнадцать пятнадцать шестнадцать семнадцать "
       "восемнадцать девятнадцать").split()
_EN = ("zero one two three four five six seven eight nine ten eleven twelve thirteen "
       "fourteen fifteen sixteen seventeen eighteen nineteen").split()
_RU_TENS = "двадцать тридцать сорок пятьдесят шестьдесят семьдесят восемьдесят девяносто".split()
_EN_TENS = "twenty thirty forty fifty sixty seventy eighty ninety".split()
_HUNDREDS = "сто двести триста четыреста пятьсот шестьсот семьсот восемьсот девятьсот".split()
_SCALES = (
    ("тысяча", "тысячи", "тысяч"),
    ("миллион", "миллиона", "миллионов"),
    ("миллиард", "миллиарда", "миллиардов"),
    ("триллион", "триллиона", "триллионов"),
)
_EN_SCALES = ("thousand", "million", "billion", "trillion")
_FRACTION = ("десят", "сот", "тысячн", "десятитысячн", "стотысячн", "миллионн")
_HOUR = ("час", "часа", "часов")
_MINUTE = ("минута", "минуты", "минут")
_SECOND = ("секунда", "секунды", "секунд")
_PERCENT = ("процент", "процента", "процентов")


def _form(n):
    """Russian counting forms for 1, 2–4 and the rest."""
    if 11 <= n % 100 <= 14:
        return 2
    return 0 if n % 10 == 1 else 1 if 2 <= n % 10 <= 4 else 2


def _integer(n, ru, feminine=None):
    digits = _RU if ru else _EN
    if not n:
        return digits[0]
    groups = []
    for place in range(5):
        n, group = divmod(n, 1000)
        if not group:
            continue
        hundred, rest = divmod(group, 100)
        words = []
        if hundred:
            words.append(_HUNDREDS[hundred-1] if ru else digits[hundred] + " hundred")
        if rest >= 20:
            tens, rest = divmod(rest, 10)
            words.append((_RU_TENS if ru else _EN_TENS)[tens-2])
        if rest:
            one = "одна" if place == 1 else feminine if place == 0 else None
            if ru and one and rest in (1, 2):
                words.append(one if rest == 1 else "две")
            else:
                words.append(digits[rest])
        if place:
            words.append(_SCALES[place-1][_form(group)] if ru else _EN_SCALES[place-1])
        groups.append(" ".join(words))
    return " ".join(reversed(groups))


def _digits(s, ru):
    names = _RU if ru else _EN
    return " ".join(names[int(c)] for c in s)


def _time(token, ru, at):
    h, m, *seconds = map(int, token.split(":"))
    if h > 23 or m > 59 or (seconds and seconds[0] > 59):
        return token
    if not ru:
        if seconds:
            return " ".join(_integer(n, False) + " " + unit + ("" if n == 1 else "s")
                            for n, unit in zip((h, m, *seconds), ("hour", "minute", "second")))
        if m:
            minutes = ("oh " if m < 10 else "") + _integer(m, False)
        else:
            minutes = "o'clock" if 1 <= h <= 12 else "hundred"
        return _integer(h, False) + " " + minutes
    parts = [_integer(h, True) + " " + _HOUR[_form(h)]]
    if m or seconds or not h:
        for n, unit in zip((m, *seconds), (_MINUTE, _SECOND)):
            suffix = unit[_form(n)]
            if at and _form(n) == 0:
                suffix = suffix[:-1] + "у"
            parts.append(_integer(n, True, "одну" if at else "одна") + " " + suffix)
    return " ".join(parts)


# Match protected tokens first. The lookarounds also prevent partial rewrites
# inside dates, IPv4 addresses, model names, fractions and hyphenated IDs.
_SPACE = r"[ \t\u00a0\u2009\u202f]"
_FEMININE = re.compile(r"\s+(?:минут|секунд|тысяч|страниц|штук|недел|книг)([ауыеияю])?\b", re.I)


def _pattern(ru):
    group = _SPACE if ru else r"[ ,\u00a0\u2009\u202f]"
    decimal = r"[.,]" if ru else r"\."
    return re.compile(
        r"(?P<keep>\x60[^\x60\n]*\x60|(?:\w+://|www\.|\b[\w-]+\.[a-zа-я]{2,}[/?#])[^\s<>]+|[\w.+-]+@[\w.-]+"
        r"|\b(?:id|pin|isbn|version|версия|версии|python|mlx|ip)\b[ :=#]*[0-9][\w./:-]*"
        r"|\+[0-9]{10,15}\b|\+[0-9]{1,3} +\(?[0-9]{3}\)? [0-9]{3}[- ][0-9]{2}[- ][0-9]{2})"
        r"|(?<![\w#+/−-])(?<!\w\.)(?<![0-9][,:])"
        r"(?:(?P<clock>[0-9]{1,2}:[0-9]{2}(?::[0-9]{2})?)"
        r"|(?P<numero>№ *)?(?P<sign>[-+−]?)(?P<whole>[0-9]{1,3}(?:" + group + r"[0-9]{3})+|[0-9]+)"
        r"(?:" + decimal + r"(?P<frac>[0-9]+))?(?P<percent>" + _SPACE + r"*%)?)"
        r"(?![\w/]|[.,:][0-9]|[-+]\w|\.[a-z])", re.I)


_PATTERNS = {"Russian": _pattern(True), "English": _pattern(False)}


def normalize_numbers(text: str, language: str) -> str:
    """Expand numeric tokens only in the string passed to the speech model."""
    if language not in _PATTERNS:
        return text
    ru = language == "Russian"

    def speak(match):
        if match["keep"]:
            return match[0]
        if match["clock"]:
            at = re.search(r"\bв\s+$", text[:match.start()], re.I)
            return _time(match["clock"], ru, at)
        whole = re.sub(r"[^0-9]", "", match["whole"])
        frac = match["frac"]
        following = _FEMININE.match(text, match.end()) if ru and not match["percent"] else None
        one = None
        if following:
            one = "одну" if (following[1] or "").lower() in ("у", "ю") else "одна"
        if len(whole) > 15 or (len(whole) > 1 and whole.startswith("0")):
            words = _digits(whole, ru)
        else:
            words = _integer(int(whole), ru, "одна" if frac else one)
        form = _form(int(whole[-2:]))
        if frac:
            if ru and len(frac) <= len(_FRACTION):
                value = int(frac)
                words += " целая " if form == 0 else " целых "
                words += _integer(value, True, "одна") + " " + _FRACTION[len(frac)-1]
                words += "ая" if _form(value) == 0 else "ых"
            else:
                words += (" запятая " if ru else " point ") + _digits(frac, ru)
        if match["percent"]:
            words += " " + (_PERCENT[1 if frac else form] if ru else "percent")
        if match["sign"]:
            plus = match["sign"] == "+"
            words = (("плюс " if ru else "plus ") if plus else ("минус " if ru else "minus ")) + words
        if match["numero"]:
            words = ("номер " if ru else "number ") + words
        return words

    return _PATTERNS[language].sub(speak, text)
