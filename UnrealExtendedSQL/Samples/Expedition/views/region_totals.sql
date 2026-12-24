CREATE VIEW region_totals AS
SELECT r.id AS region_id, r.name AS region, COUNT(m.id) AS missions, SUM(m.reward) AS total_reward
FROM region AS r LEFT JOIN mission AS m ON m.region = r.id
GROUP BY r.id, r.name;
