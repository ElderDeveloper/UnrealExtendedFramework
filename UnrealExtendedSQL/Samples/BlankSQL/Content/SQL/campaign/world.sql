CREATE TABLE sql_config(
    key TEXT PRIMARY KEY CHECK(length(key)>0),
    value ANY NOT NULL,
    default_value ANY NOT NULL CHECK(
        typeof(default_value) IN ('integer','real','text') AND typeof(value)=typeof(default_value)
    )
) STRICT;
CREATE TABLE wallet(id TEXT PRIMARY KEY, credits INTEGER NOT NULL CHECK(credits>=0)) STRICT;
CREATE TABLE events(id INTEGER PRIMARY KEY AUTOINCREMENT, type TEXT NOT NULL, amount INTEGER NOT NULL CHECK(amount>0)) STRICT;
