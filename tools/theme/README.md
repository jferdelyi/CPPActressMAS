# The tokens of the art direction

`tokens.json` is the single source of the colours and measures of the interfaces of CPPActressMAS: the console now,
the graphical examples and the demonstrations later. The art direction is "D, bleu et orange", after the logo: blue for
what acts or is selected, orange for what signals (the current section, the current value, the focus of the keyboard), neutral blue greys for the
rest; the states of the agents have the same colour everywhere (alive green, in transit blue, suspended magenta), always
with an icon and a word.

| Key | Content |
|---|---|
| `measures` | spacing steps, text sizes, row height, radius, border width, in points |
| `light`, `dark` | the 32 colours of each theme, by token name (`surface`, `text-muted`, `st-transit`...) |

Every pair of colours the console draws is checked by its tests (`tools/cam-console/src/theme.rs`): 4.5:1 for a text
(WCAG 2.2, 1.4.3), 3:1 for a component, a mark or a focus (1.4.11), in both themes. A colour changed here that breaks a
pair fails the tests.
