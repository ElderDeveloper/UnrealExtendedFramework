# Draw order and streams

This page fixes what a seed means. A result recorded with the same versions can be computed again, by the plugin or by an independent program.

## Order

1. The `gate`. It costs no draw at 0 or 1, and no help applies to it.
2. Required rewards, then the chances in the order of `sort` and then the binary order of the IDs. A child table is finished before the next entry begins.
3. The number of picks between `picks` and `max_picks`, then the weighted picks.

A chance starts at `chance + misses × help_step`, is multiplied by `1 + party_step × (party − 1)`, clamped, and then raised to `1 − (1 − p)^(1 + fortune / 100)`. A chance below 1 in the table always costs its draw, also when help has made it certain. An entry wins when the draw is below the chance.

A weight is multiplied by `1 + misses × help_step`. A pick runs through the pool in the binary order of the IDs. It costs a draw with a single candidate too. The winner leaves the pool unless `again` is set, and the limits are looked at again before the next pick. After `help_after` misses an entry takes the next pick, and several of them take their turns in the order in which they became due. If such an entry cannot be paid, it leaves the pool for this roll and the pick is made again. Every pick that was completed counts one miss for each group that could have won it.

Quantities: `min` to `max` once per `count_rolls`, then the mean, rounded half up. A fixed quantity costs no draw. The multipliers of the roll and of all tables apply once at the end, and a remaining fraction costs one draw. Then the grade, then the values in the actions in reading order, with the fields of an object in binary order.

An entry whose limit is reached, whose price is too dear or whose child table has nothing to give at this level costs no draw and counts no miss. With `quality_values` the price is only known with the grade. Such an entry is drawn, and if it does not fit it gives nothing. An offer ends at `offer_size` options. A `fallback` makes exactly as many picks as are missing, whatever its own `picks` say. A child table with a `fallback` fills up its own picks.

The grade is drawn between `quality_min` and `quality_max` in ascending order. The weight of a grade is its entry in `qualities` times `quality_bias^(grade − quality_min)`. A fixed grade costs no draw.

Every enclosing budget pays the final price once: unit price of the grade times quantity, plus the affixes. Nothing is drawn again when a reward does not fit. A required reward draws each affix only from those that leave enough for the rest of it.

## Limits

Eight levels of tables, 256 entries in a table, 128 options, 128 actions, 2,048 visits, 4,096 draws and 8,192 values in one roll.

## Streams

`seed` is a signed 32-bit number.

| `stream_version` | Start of the stream |
| --- | --- |
| 1 (default with a seed) | The seed itself. |
| 2 | `World::Draw` of `loot_v2\|roll\|audience\|seed`. The audience is the owner, or `shared`. |
| 3 | A roll without a seed. The start is drawn privately and stored in the result. It belongs to the name of the roll and its audience, or to the chest, its generation and its audience. So a try that was refused finds the same again, whoever makes it. A name that was cleaned away, or that has left no row, draws something new. A preview gets another start. |

A reroll continues with `loot_reroll_v1|roll|seed|revision`, or `_v2` for version 2. A forecast starts every trial at `loot_forecast|seed|index`, or `loot_forecast_v2|roll|holder|seed|index`, so neighbouring trials do not share draws.

The host reads `seed`, `start_stream`, `stream`, `draws`, `resolver_version`, `stream_version` and the first 96 rows of the `trace` in the answer. `keep:"all"` stores them. `catalog_version` and `policy_version` are labels of your project.

## Compare with a catalog of your own

`Tools/convert_loot.py` reads trusted, authored SQL tables and a versioned design document and writes a private fixture with the expected results of an independent calculation:

```text
python -B Tools/convert_loot.py <catalog-dir> <design-document.html> <private-dir>/Loot.json
```

Keep the output outside the project. Start the editor with `-ESGLootFixture=<private-dir>/Loot.json` and run `UnrealExtendedSQLGameplay.Loot.PrivateReplay`. Without the parameter that test skips itself. It compares the draw order, the final stream, items, counts, grades, values, the receipt and the counters for every table and level.

## Statistical checks

`Loot.Seeded100k` compares 100,000 trials with an independent computation and with the exact probability 5/12. `ExhaustivePair` proves that two picks from two entries always give both. `Loot.ForecastOdds` compares the odds with `loot_roll` itself. The random cases `Tests/Scenarios/loot/model_*.json` come from a model in another language that was written from this page.
