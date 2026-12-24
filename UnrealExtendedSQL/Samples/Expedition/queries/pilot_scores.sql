SELECT pilot_id, COUNT(*) AS attempts, SUM(stars) AS stars
FROM progress
GROUP BY pilot_id
ORDER BY stars DESC, pilot_id;
