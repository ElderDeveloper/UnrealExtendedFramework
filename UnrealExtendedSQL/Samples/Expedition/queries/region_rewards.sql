SELECT r.name AS region, COUNT(*) AS missions,
       SUM(m.reward) AS total_reward
FROM mission AS m JOIN region AS r ON r.id = m.region
GROUP BY r.id, r.name ORDER BY total_reward DESC;
