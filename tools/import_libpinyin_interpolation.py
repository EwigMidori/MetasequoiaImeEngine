#!/usr/bin/env python3
"""Convert libpinyin interpolation2.text into a phrase-keyed SQLite n-gram.

Source: model20.text.tar.gz (interpolation2.text), which import_interpolation
compiles into bigram.db. Tokens are discarded; we keep UTF-8 phrases.

  python import_libpinyin_interpolation.py interpolation2.text libpinyin_ngram.sqlite
"""

from __future__ import annotations

import argparse
import re
import sqlite3
import sys

UNI = re.compile(r"^\\item (\d+) (\S+) count (\d+)\s*$")
BI = re.compile(r"^\\item (\d+) (\S+) (\d+) (\S+) count (\d+)\s*$")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("interpolation_text")
    parser.add_argument("sqlite_out")
    args = parser.parse_args()

    con = sqlite3.connect(args.sqlite_out)
    con.execute("PRAGMA journal_mode=OFF")
    con.execute("PRAGMA synchronous=OFF")
    con.execute("DROP TABLE IF EXISTS uni")
    con.execute("DROP TABLE IF EXISTS bi")
    con.execute("CREATE TABLE uni (phrase TEXT PRIMARY KEY, c INTEGER NOT NULL)")
    con.execute("CREATE TABLE bi (prev TEXT NOT NULL, next TEXT NOT NULL, c INTEGER NOT NULL, PRIMARY KEY(prev, next))")

    in_bi = False
    uni_rows = []
    bi_rows = []
    with open(args.interpolation_text, encoding="utf-8") as fh:
        for line in fh:
            line = line.rstrip("\n")
            if line.startswith("\\2-gram"):
                in_bi = True
                continue
            if not in_bi:
                m = UNI.match(line)
                if m:
                    uni_rows.append((m.group(2), int(m.group(3))))
                continue
            m = BI.match(line)
            if m:
                bi_rows.append((m.group(2), m.group(4), int(m.group(5))))
            if len(uni_rows) >= 50000:
                con.executemany("INSERT OR REPLACE INTO uni(phrase, c) VALUES(?, ?)", uni_rows)
                uni_rows.clear()
            if len(bi_rows) >= 50000:
                con.executemany("INSERT OR REPLACE INTO bi(prev, next, c) VALUES(?, ?, ?)", bi_rows)
                bi_rows.clear()

    if uni_rows:
        con.executemany("INSERT OR REPLACE INTO uni(phrase, c) VALUES(?, ?)", uni_rows)
    if bi_rows:
        con.executemany("INSERT OR REPLACE INTO bi(prev, next, c) VALUES(?, ?, ?)", bi_rows)
    con.commit()
    uni_n = con.execute("SELECT COUNT(*), COALESCE(SUM(c),0) FROM uni").fetchone()
    bi_n = con.execute("SELECT COUNT(*), COALESCE(SUM(c),0) FROM bi").fetchone()
    con.close()
    print(f"uni rows={uni_n[0]} mass={uni_n[1]}  bi rows={bi_n[0]} mass={bi_n[1]}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
