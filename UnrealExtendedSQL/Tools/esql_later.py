"""The slow part of a read. It runs after the workspace was released, so other requests go on, and it can be cancelled."""
from contextlib import suppress
import sqlite3


class Later:
    """call gets this object and puts its private connection into db, which is what cancel interrupts."""

    def __init__(self, call):
        self.call, self.db, self.cancelled = call, None, False

    def __call__(self):
        try:
            result = self.call(self)
        except sqlite3.Error:
            if not self.cancelled:
                raise
        if self.cancelled:
            raise ValueError("Cancelled")
        return result

    def cancel(self):
        self.cancelled = True
        if self.db:
            with suppress(sqlite3.ProgrammingError):  # It finished and closed its connection in this moment.
                self.db.interrupt()
