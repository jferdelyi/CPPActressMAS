# Fonts

| File | Role | Source |
|---|---|---|
| `Inter-Regular.ttf`, `Inter-SemiBold.ttf` | the text, the titles | Inter 4.1, `Inter-4.1.zip` of github.com/rsms/inter, `extras/ttf/`, as they are |
| `LICENSE-inter.txt` | its licence: SIL Open Font License 1.1 | `LICENSE.txt` of the same archive, as it is |
| `JetBrainsMono-Regular.ttf` | ids, keys, JSON | JetBrains Mono 2.304, `JetBrainsMono-2.304.zip` of github.com/JetBrains/JetBrainsMono, `fonts/ttf/`, as it is |
| `LICENSE-jetbrains-mono.txt` | its licence: SIL Open Font License 1.1 | `OFL.txt` of the same archive, as it is |
| `lucide.ttf` | the icons | npm package `lucide-static` 1.74.0, `font/lucide.ttf`, as it is |
| `LICENSE-lucide.txt` | its licence: ISC, and MIT for the icons taken from Feather | `LICENSE` of the same package, as it is |

The icons are named in `src/icons.rs` with the code point that `font/codepoints.json` of the same package gives. To
change a version: take the files of one archive or package together, then run the tests.

SHA-256: `Inter-Regular.ttf` 40d692fce188e447..., `Inter-SemiBold.ttf` 78a843fade9d4612..., `JetBrainsMono-Regular.ttf`
a0bf60ef0f83c5ed..., `lucide.ttf` 977e63af75da2f7e... (the full sums: `shasum -a 256 *.ttf`).
