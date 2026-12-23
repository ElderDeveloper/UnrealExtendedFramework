SELECT m.id AS mission_id, p.lane AS lane, p.score AS score
FROM catalog.mission AS m
LEFT JOIN progress AS p ON p.pilot_id = 'ada' AND p.mission_id = m.id
WHERE m.reward >= :minimum
ORDER BY m.id;
