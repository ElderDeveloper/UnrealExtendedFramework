INSERT INTO sql_config VALUES ('prices.ticket',5,5), ('hints.enabled',1,1) ON CONFLICT(key) DO NOTHING;
INSERT INTO wallet VALUES ('main',20) ON CONFLICT(id) DO NOTHING;
