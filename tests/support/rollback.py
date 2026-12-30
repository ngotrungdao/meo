"""Compare CLI diagnostics and preserve both published profiles."""
import re

from .project import invoke


class PublishedProject:
    @classmethod
    def publish(cls, app, compiler, src, program, output):
        """Exercise both profiles and retain the published bytes for rollback checks."""
        src.write_text(program, encoding="utf8")
        invoke(app, compiler, "check")
        invoke(app, compiler, "build")
        invoke(app, compiler, "build", "--debug")
        result = invoke(app, compiler, "run")
        if result.stdout.strip() != output:
            raise RuntimeError((program, output, result))
        published = cls(app, compiler, app / "build" / (app.name + compiler.suffix))
        published.verify(output)
        return published

    def __init__(self, app, compiler, exe):
        self.app = app
        self.compiler = compiler
        debug = exe.parent / "debug" / exe.name
        self.images = {path: path.read_bytes() for path in (exe, debug)}

    def reject(self, case, expected, line=None):
        first = None
        for command in (("check",), ("build",), ("build", "--debug")):
            result = invoke(self.app, self.compiler, *command, status=1)
            for path, saved in self.images.items():
                if path.read_bytes() != saved:
                    raise RuntimeError((case, command, "changed published executable", path))
            match = re.search(r"main\.meo:([1-9]\d*):[^\n]*", result.stderr)
            if (not match or expected not in match[0] or "input.c:" in result.stderr or
                    (line is not None and int(match[1]) != line) or
                    (first is not None and match[0] != first)):
                raise RuntimeError((case, command, expected, line, first, result))
            first = match[0]

    def verify(self, expected):
        for path in self.images:
            result = invoke(self.app, path)
            if result.stdout.strip() != expected:
                raise RuntimeError(("unexpected output after failed builds", path, result))
