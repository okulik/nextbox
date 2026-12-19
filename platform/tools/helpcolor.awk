# SPDX-License-Identifier: MIT
# Colours the text of `make help` (rules.mk) when c=1, with the colours of Python's argparse help (its _colorize
# theme): group headings bold blue, `make` bold magenta, each target bold green, an argument's NAME= bold cyan and
# its value bold yellow, the closing note grey. Descriptions and their continuation lines stay plain. With c=0 the
# text passes through unchanged. The colour codes take no width, so the columns stay aligned.
BEGIN {
    if (c) {
        HEAD = "\033[1;34m"; PROG = "\033[1;35m"; TARGET = "\033[1;32m"
        NAME = "\033[1;36m"; VALUE = "\033[1;33m"; NOTE = "\033[90m"; R = "\033[0m"
    }
}
/^make runs / { print NOTE $0 R; next }
/^[^ ]/ { print HEAD $0 R; next }
match($0, /^  make [^ ]+/) {
    target = substr($0, 8, RLENGTH - 7)
    rest = substr($0, RLENGTH + 1)
    args = ""
    if (match(rest, /^( [^ ]+)+/)) {
        n = split(substr(rest, 2, RLENGTH - 1), word, " ")
        rest = substr(rest, RLENGTH + 1)
        for (i = 1; i <= n; i++) {
            eq = index(word[i], "=")
            if (eq) args = args " " NAME substr(word[i], 1, eq) R VALUE substr(word[i], eq + 1) R
            else args = args " " VALUE word[i] R
        }
    }
    print "  " PROG "make" R " " TARGET target R args rest
    next
}
{ print }
