UPDATE wallet SET credits=credits-:amount
WHERE id='main' AND :amount>0 AND credits>=:amount;
