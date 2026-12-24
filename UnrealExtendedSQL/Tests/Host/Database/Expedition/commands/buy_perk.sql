UPDATE wallet SET credits = credits - (SELECT cost FROM catalog.perk WHERE id = :perk_id)
WHERE id = 'pilot' AND credits >= (SELECT cost FROM catalog.perk WHERE id = :perk_id)
  AND NOT EXISTS (SELECT 1 FROM owned_perk WHERE perk_id = :perk_id);
INSERT INTO owned_perk (perk_id) VALUES (:perk_id);
