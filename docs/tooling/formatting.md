# Formatting Meo source

> **Status:** current · **Authority:** command reference · **Owner:** developer tools

Run `meo help fmt` to check available options. Review the diff
after formatting. Formatting should preserve the program’s meaning.

## Source formatting contract

`meo fmt file.meo` prints a preview. `meo fmt --check file.meo` returns
0 for formatted input and 1 for differences or errors. `meo fmt --write file.meo`
replaces one changed file through a sibling temporary file. Usage errors
return 2. The source must pass compiler analysis before and after formatting
in its project module or as a standalone file. A failed check or publication
leaves the original in place.

The first formatter normalizes leading indentation to four spaces per
brace level and removes horizontal padding at code line ends. It keeps
token spellings and order, comments, directive lines, quoted literals,
template contents including interpolation, UTF-8 bytes, individual LF
and CRLF endings and the presence or absence of a final newline. Lines
starting inside a block comment or multiline literal are preserved.
The editor requests the same transformation for the current document.

---

[Developer tools](README.md) · [Documentation index](../README.md)
