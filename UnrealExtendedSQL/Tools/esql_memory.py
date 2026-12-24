"""A small memory of recent results. What one process keeps between requests goes through it, so it cannot grow without end."""
from collections import OrderedDict
from functools import wraps
from threading import RLock

MISSING = object()


class Memory(OrderedDict):
    """The entries used last, up to a number of them and to a total weight. The slow part of a read shares it from its own thread."""

    def __init__(self, size, weight=0, weigh=lambda key, value: len(key)):
        super().__init__()
        self.size, self.limit, self.weigh, self.total, self.lock = size, weight, weigh, 0, RLock()

    def recall(self, key, default=None):
        with self.lock:
            if key not in self:
                return default
            self.move_to_end(key)
            return self[key]

    def keep(self, key, value):
        with self.lock:
            self.drop(key)
            self[key] = value
            self.total += self.weigh(key, value) if self.limit else 0
            while len(self) > self.size or self.limit and self.total > self.limit and len(self) > 1:
                self.drop(next(iter(self)))
            return value

    def drop(self, key):
        with self.lock:
            if key in self:
                self.total -= self.weigh(key, self[key]) if self.limit else 0
                del self[key]


def remembered(size, weight=32 * 1024**2):
    """Keep the results of a function of one text. The texts together stay below the weight."""
    def wrap(call):
        memory = Memory(size, weight)

        @wraps(call)
        def result(text):
            found = memory.recall(text, MISSING)
            return memory.keep(text, call(text)) if found is MISSING else found
        return result
    return wrap


class Same:
    """A key that compares by identity, for large values that nobody changes in place."""

    def __init__(self, value):
        self.value = value

    def __hash__(self):
        return id(self.value)

    def __eq__(self, other):
        return self.value is other.value


class Pieces:
    """What is made from the rows of a table, piece by piece. A changed row costs its own piece and not the whole table.

    Rows are never changed in place, so the same row objects give the same result. The end of a piece depends on the row itself.
    So an inserted row moves no other piece."""

    def __init__(self, make, weight):
        self.make, self.memory = make, Memory(1 << 20, weight, lambda key, value: value[2])

    def __call__(self, rows, *more):
        cuts = [at for at, row in enumerate(rows) if (id(row) >> 5) % 509 == 0] + [len(rows)]
        start = 0
        for cut in cuts:
            while start < cut:
                end = min(cut, start + 4096)
                piece = rows[start:end]
                key = more, tuple(map(id, piece))
                known = self.memory.recall(key)
                if known is None:  # The entry holds the rows, so no other object can get their identity.
                    made = self.make(piece, *more)
                    known = self.memory.keep(key, (piece, made, sum(map(len, made)) if isinstance(made, list) else len(made)))
                yield known[1]
                start = end
