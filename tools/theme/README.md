# The theme

`tokens.json` holds the colours and sizes of every window of CPPActressMAS: nothing is written elsewhere.

| Key | What it holds |
|---|---|
| `measures` | spacing, text sizes, heights, in points |
| `light`, `dark` | the 32 colours of each theme, by name |

- **Blue** is for what acts or is selected, **orange** for what calls for attention and for the page shown in the
  menu, grey for the rest.
- **The state of an agent has one colour everywhere**: green alive, blue on its way, magenta suspended. It always comes
  with an icon and a word.
- **The contrasts are tested** (`tools/cam-console/src/theme.rs`): 4.5 to 1 for a text, 3 to 1 for a mark, in both themes, as
  WCAG 2.2 asks. A colour that breaks one fails the tests.
