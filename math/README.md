# math 2.0

    lites install ./math

Needs a Lites build that includes this change (for `var.list.x` parameters).

    use math
    var.scores = list.create ()
    list.push.number (var.scores, 10)
    list.push.number (var.scores, 20)
    show list_mean (var.scores)

Groups: constants, arithmetic, rounding, roots and logs, trigonometry, number theory,
counting, algebra, statistics, lists, matrices, number bases and Roman numerals,
random, probability, geometry, easing, finance, unit conversion.

Short names have long forms too, for example `sqrt` and `square_root`.
Functions that return a list create a new one; use `list.free` when done with a large one.
See `lib.li` for every function.
