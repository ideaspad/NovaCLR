"""Exercise legal timer schedules and corrupt their diagnostics and refusal masks.

Run this on any pair with the full WorkerTimer32Cases group. The required
priority-sites.csv must be from the same assembly as the pair.
"""

import argparse
import csv
from pathlib import Path

from check_pair import require
from priority_timers import SITES, TIMER, WAIT, site_rows, timer_methods, web_stdout
from priority_wasm import INPUTS, platform_diagnostics


def mutations(errors):
    a, b, c, d = errors
    yield errors[2:]                            # missing refusal and location
    yield [a, b, a, b, c, d]                   # duplicate
    yield [c, d, a, b]                         # wrong input order
    yield [a, c, b, d]                         # wrong detail order
    yield [a, b, c]                            # truncated
    yield [a.replace("status=5", "status=6"), b, c, d]
    yield [a.replace("actual=", "actual=0"), b, c, d]
    yield [a.replace("expected=", "expected=1"), b, c, d]
    yield [a, b.replace("IL_", "IL_F"), c, d]
    yield [a, b.replace(WAIT, "unbound external method"), c, d]
    yield [a, b.replace("0x06", "0x07"), c, d]
    yield [TIMER + "CompleteFirst input=" + a.split(" input=")[1], b, c, d]


def run(pair):
    with (pair / "cases.tsv").open(encoding="utf-8") as stream:
        values = {"::".join(r[:2]): list(map(int, r[2:])) for r in csv.reader(stream, delimiter="\t")}
    methods = timer_methods(values)
    require(methods and TIMER + "CompleteFirst" in values, "timer fixtures")
    sites = site_rows(methods)
    rejected = schedules = 0
    for method in sorted(methods):
        lines = [f"PASS {name} 5" for name in values if name.startswith(TIMER)]
        lines.append(f"NovaCLR priority methods={len(lines)} rows={5 * len(lines)} exceptions=0")
        # A timer already elapsed at the time of the synchronous wait.
        require(platform_diagnostics(pair, lines, []) == [], "completed timers")
        require(web_stdout(lines, [], INPUTS) == lines, "completed output")
        for offset, opcode in SITES[method.split("::")[1]]:
            site, = [r for r in sites if r[:3] == [method, "IL_" + offset, opcode] and r[4] == method]
            location = f"  invoke: 0x{site[5]} IL_{offset}: {WAIT} [Priority.dll!{method.replace('::', '.')}]"
            # Inputs zero and two refuse. The other three complete.
            stream = []
            for i in (0, 2):
                value = values[method][i]
                sentinel = 2147483647 if value == -2147483648 else -2147483648
                stream.extend((f"{method} input={INPUTS[i]} expected={value} actual={sentinel} status=5", location))
            stdout = [f"UNSUPPORTED {method} 5" if line == f"PASS {method} 5" else line for line in lines]

            def check(output, observed):
                expected = platform_diagnostics(pair, lines, [], observed=observed)
                require(observed == expected and output == web_stdout(lines, expected, INPUTS), "timed output")

            check(stdout, stream)
            schedules += 1
            wrong_mask = [line.replace(" 5", " 4") if line.startswith("UNSUPPORTED ") else line for line in stdout]
            for out, err in [(wrong_mask, stream), (lines, stream), *[(stdout, m) for m in mutations(stream)]]:
                try:
                    check(out, err)
                except ValueError:
                    rejected += 1
                else:
                    raise ValueError("accepted changed output for " + method)
    require(schedules == 11 and rejected == 154, "timer coverage")
    print("Validated", schedules, "timed waits and rejected", rejected, "mutations")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pair", type=Path, required=True)
    run(parser.parse_args().pair)
