# Discord Social SDK folder

The place for Discord's C++ SDK. [The guide](../../../../Docs/SocialSDK.md#get-ready-now) says how to get it.
The plugin does not use it yet, see [the plan](../../../../Docs/DevelopmentPlan.md).

```text
SDK/
├── include/discordpp.h
├── lib/release/discord_partner_sdk.lib      Windows, to build
└── bin/release/discord_partner_sdk.dll      Windows, ships with the game
```

Git ignores everything here except this file. Discord's terms allow the SDK only as part of a game, so never
commit it.
