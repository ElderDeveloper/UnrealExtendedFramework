SELECT m.id AS mission_id, o.key AS objective_index,
       json_extract(o.value, '$.kind') AS kind,
       json_extract(o.value, '$.target') AS target,
       json_extract(o.value, '$.count') AS required_count
FROM mission AS m
CROSS JOIN json_each(m.objectives) AS o
WHERE m.id = :mission_id AND o.type = 'object'
ORDER BY o.key;
