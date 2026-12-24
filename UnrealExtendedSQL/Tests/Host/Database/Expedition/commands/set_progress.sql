INSERT INTO progress (pilot_id, mission_id, lane, score)
VALUES (:pilot, :mission, :lane, :score)
ON CONFLICT (pilot_id, mission_id) DO UPDATE SET lane=excluded.lane, score=excluded.score;
