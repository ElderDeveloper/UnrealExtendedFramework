SELECT id AS mission_id, title, reward AS credits
FROM catalog.mission
WHERE reward >= :minimum
ORDER BY id;
