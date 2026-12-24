SELECT id, time_limit_sec, optional,
       json_array_length(objectives) AS objective_count,
       json_array_length(rewards) AS reward_count
FROM mission ORDER BY id;
