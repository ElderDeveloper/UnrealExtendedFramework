SELECT a."id" AS "mission_id",
       a."title" AS "title",
       a."reward" AS "credits",
       b."stars" AS "stars"
FROM "catalog"."mission" AS a
LEFT JOIN "main"."progress" AS b
  ON a."id" = b."mission_id" AND b."pilot_id" = :pilot
WHERE a."reward" >= :minimum
ORDER BY "credits" DESC, "mission_id" ASC;
