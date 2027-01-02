# Source files, modules and imports

> **Status:** current · **Authority:** language rules · **Owner:** language design

## Multiple source files

Pass all files for one compilation unit to `meo`. Declarations are visible across those files, and file order does not control name resolution. An executable build requires one `void main()`. The generated C and executable use the first input file's basename. With `--emit-c`, an optional final `.c` argument selects the output path.

```powershell
meo main.meo calculations.meo
meo --emit-c main.meo calculations.meo combined.c
```

Functions and methods can call themselves or one another, including across the listed files. Recursive invocations have separate local bindings and follow ordinary cleanup rules.

## Directory modules and imports

A named module begins with `module name;`. Its source directory must have the same name. The compiler uses the parent of the entry module directory as the project root. Given an entry file, it loads the `.meo` files in that directory and in the folders of modules they import. Each file in a named module declares the same module name. Files without a module declaration can still be listed together as one unnamed compilation unit.

Place imports after the module declaration. Unnamed files can begin with explicit `std.*` imports. Other imports require a named module. Imports are file-local. Files in the same module can use each other's top-level declarations without an import. Circular imports are compile-time errors.

| Syntax | Available in the importing file |
| --- | --- |
| `import geometry;` | Public declarations qualified by `geometry`, such as `geometry.Point`. |
| `import geometry as geo;` | Public declarations qualified by `geo`, such as `geo.Point`. The original qualifier requires its own import. |
| `import geometry { Point, rectangle_area };` | The selected public declarations under their original names, such as `Point` and `rectangle_area(...)`. |
| `import std.filesystem as fs;` | The built-in filesystem declarations qualified by `fs`. |
| `import std.console as console;` | The built-in console declarations qualified by `console`. |

In named modules, command-line builds accept `std.*` and the [legacy `builtin.*` spellings](../stdlib/packages.md) for the same installed standard modules.

A file can combine qualified and selective imports of the same module. Each import binding must have a unique name in the file. A selected name also cannot conflict with a top-level declaration in the importing module. A selective import requires at least one name and follows the [comma rule](lexical.md#keywords-and-separators). Each selected name must identify a public declaration, even if it is unused. For an overloaded function, only its public overloads are callable from another module. Wildcard imports are unsupported.

Top-level functions, classes and interfaces are module-internal unless declared `public`. A top-level name beginning with `_` stays private to its module and cannot be declared public. An underscore-prefixed class member stays private to its declaring class.

## Importing a sibling module

`app/main.meo`

```meo
// requires: geometry module below
module app;
import std.console { print };
import geometry as geo;
import geometry { rectangle_area };

void main() {
    print(geo.rectangle_area(2, 3));
    print(rectangle_area(6, 7));
}
```

`geometry/rectangle.meo`

```meo
module geometry;

int64 _multiply(int64 leftValue, int64 rightValue) {
    return leftValue * rightValue;
}

public int64 rectangle_area(int64 widthValue, int64 heightValue) {
    return _multiply(widthValue, heightValue);
}
```

Run `meo app/main.meo` from the project root, or pass the path to the entry file from another directory.

---

[Language reference](README.md) · [Documentation index](../README.md)
