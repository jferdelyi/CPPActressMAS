"""The scales of the grid of references/grid.md: the note of each measured metric, the rule of
populations, the note of each subject and the global note.

Pure functions, no file read: grid.py measures, this module scores. A note is 1 to 5, or None
when the metric is not measured (NC). Shares are in % (0 to 100).
"""

from decimal import ROUND_HALF_UP, Decimal

WORDS = {1: "Nul", 2: "Faible", 3: "Moyen", 4: "Bon", 5: "Parfait"}
NAMES = {
    "S1": "Lines over budget",
    "S2": "Complex functions",
    "S3": "Modules in a cycle",
    "S4": "Duplicated lines",
    "E1": "Hidden coupling",
    "E2": "Fix commits",
    "V1": "Mutations caught",
    "V2": "Code changed with a test",
    "G1": "Static analysis",
    "G2": "Formatter",
    "G3": "Gate replayed by the CI",
    "G4": "Ratchet",
    "K1": "Rules and trusted base",
}
# Read in the repository by hand, as references/grid.md says, never measured here.
BY_HAND = ("V1", "G1", "G2", "G3", "G4", "K1")
SUBJECTS = (
    ("Structure", ("S1", "S2", "S3", "S4")),
    ("Evolution", ("E1", "E2")),
    ("Verification", ("V1", "V2")),
    ("Guards", ("G1", "G2", "G3", "G4")),
    ("Knowledge", ("K1",)),
)
# The bounds of the notes 5, 4, 3 and 2.
SIZE = (0, 5, 15, 30)
CYCLES = (0, 5, 15, 30)
DUPLICATION = (3, 5, 10, 20)
HIDDEN = (0, 5, 15, 30)
FIXES = (0, 10, 20, 30)
FOLLOWING_TESTS = (90, 75, 60, 40)
# SIG's rating of complexity (Heitlager, Kuipers and Visser, 2007): the most a note allows of the
# function lines of moderate, high and very high risk.
COMPLEXITY = ((5, (25, 0, 0)), (4, (30, 5, 0)), (3, (40, 10, 0)), (2, (50, 15, 5)))
# Below SMALL modules or files the count decides, from LARGE the share alone (Barad-Dur).
SMALL, LARGE = 100, 300


def share(part, whole):
    return 100.0 * part / whole if whole else 0.0


def at_most(value, bounds):
    """The best note whose bound the value does not pass."""
    for note, bound in zip((5, 4, 3, 2), bounds, strict=True):
        if value <= bound:
            return note
    return 1


def at_least(value, bounds):
    """The best note whose bound the value reaches."""
    for note, bound in zip((5, 4, 3, 2), bounds, strict=True):
        if value >= bound:
            return note
    return 1


def fixes(value):
    """E2: under 5 % is 5; from 5 %, the bound 0 of the note 5 never holds."""
    return 5 if value < 5 else at_most(value, FIXES)


def count(flagged):
    """Barad-Dur's bands of a count: none 5, 1 or 2 is 4, 3 to 5 is 3, 6 or more is 2."""
    if flagged == 0:
        return 5
    if flagged <= 2:
        return 4
    return 3 if flagged <= 5 else 2


def population(flagged, total, bounds):
    """S3 and E1: the count below SMALL, the lower of the two notes up to LARGE, then the share."""
    by_share = at_most(share(flagged, total), bounds)
    if total < SMALL:
        return count(flagged)
    if total < LARGE:
        return min(by_share, count(flagged))
    return by_share


def complexity(moderate, high, very_high):
    """S2, from the shares of the function lines of each risk."""
    for note, (m, h, v) in COMPLEXITY:
        if moderate <= m and high <= h and very_high <= v:
            return note
    return 1


def shown(value):
    """A mean as it is shown, to one decimal, half up: 4.15 is 4.2."""
    return Decimal(str(value)).quantize(Decimal("0.1"), rounding=ROUND_HALF_UP)


def word(value):
    """The band a mean has reached as shown, never rounded up: 4.5 is Bon, 2.98 shown 3.0 is Moyen."""
    return WORDS[int(shown(value))]


def mean(values):
    values = [v for v in values if v is not None]
    return sum(values) / len(values) if values else None


def subjects(notes):
    """The note of each subject, the mean of its measured metrics, or None when none is."""
    return {name: mean(notes.get(i) for i in ids) for name, ids in SUBJECTS}


def overall(notes):
    """The mean of the five subjects, or None while one of them has no note."""
    values = list(subjects(notes).values())
    return None if None in values else mean(values)
