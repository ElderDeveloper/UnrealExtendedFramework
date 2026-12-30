CREATE TABLE gameplay_editor_desk (
    kind TEXT NOT NULL,
    id TEXT NOT NULL,
    desk TEXT NOT NULL CHECK(json_valid(desk)),
    PRIMARY KEY(kind, id)
) STRICT, WITHOUT ROWID;
