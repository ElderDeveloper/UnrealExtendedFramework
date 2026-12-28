# Typed steps in Blueprint and C++

Every operation has a typed node. It is generated from the arguments that the native module declares, so the node, the runtime check and the [plan audit](Extensions.md#check-viewer-coverage-before-publication) always agree.

## Blueprint

1. **Make Item Give Inputs** shows the arguments. Optional ones are hidden until you turn their pin on, and only then they are part of the step.
2. **Item Give** turns the inputs into a step.
3. **Make Gameplay Plan** puts steps in order, with an optional condition and names to fill in for `@name`.
4. **Run Gameplay Plan** runs the text on the host. **Read Item Give** splits the output into typed pins.

For a condition put a question into **Check Gameplay Number**, **Text** or **Flag**, and combine conditions with **All**, **Any**, **Not**, **Chance** and **Count Gameplay Members**. **Gameplay Condition Text** feeds the watch nodes, **Gameplay Question Text** feeds **Open Gameplay View**.

## C++

```cpp
#include "ESGRulesSteps.h"

FESGRuleChangeArgs Pay;
Pay.Key = TEXT("gold");
Pay.Amount = -5;

FESGRuleReadArgs Gold;
Gold.Key = TEXT("gold");

const FString Plan = UESGSteps::MakeGameplayPlan({Pay.Step()},
    UESGSteps::CheckGameplayNumber(Gold.Step(), EESGCompare::AtLeast, 5), {});

FESGRuleChangeReply Reply;
if (UESGRulesSteps::ReadRuleChange(Result.Output, Reply)) ShowGold(Reply.Value);
```

An optional number, flag or choice counts only with its `Set` switch, for example `Set` + `Min`. Empty texts, lists and conditions are left out.

## Declare your own operation

```cpp
FESGContext::Register(TEXT("harbor"), TEXT("harbor_load"), &Load,
    TEXT("ship:id item:id count:count=1 fast:bool? > loaded:int left:int"));
```

A name, a colon and a type make one argument. A question mark or a default makes it optional. After `>` follow the fields of the answer. The types are `id`, `ids`, `text`, `int`, `count` (positive), `number`, `bool`, `object`, `array`, `steps`, `condition`, `any`, or a choice such as `add|set`. Begin with `ask` when a condition may ask the operation, `live` when the answer changes with the clock alone, and `view` when a client may open it.

A plan with an unknown operation or argument is refused before anything runs, also in a branch that would not be taken. `FESGResult::Where` names the place, such as `plan.do[1].then[0].count`. A name that starts with an underline is a note of the author and ignored.

After a change to a declaration run `python -B Tools/typednodes.py write` and `python -B Tools/gameplay.py manifests Features`.
