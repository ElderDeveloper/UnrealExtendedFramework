-- The board shows a region by its name.
CREATE VIEW mission_board AS
SELECT m.id, m.title, r.name AS region, m.reward
FROM mission AS m JOIN region AS r ON r.id = m.region;
