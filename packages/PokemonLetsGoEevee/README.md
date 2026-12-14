# Pokémon: Let's Go, Eevee! Companion

The companion has six field tabs. Entering a battle replaces them with Main Menu, Fight, Pokémon, and Item. When the battle ends, the companion returns to the field tabs.

The tab bar uses a softened ground texture from the matching battle scene when the current surface can be identified. If the surface is unavailable or ambiguous, it uses a muted environmental gradient.

- **Party** shows your active field party in order, including names, levels, and current and maximum HP. Species icons load from the running game’s RomFS, and the HP bar tracks current HP. It refreshes during play without requiring a save. To reorder two members, tap a card, choose Swap Pokémon, and tap the destination. If the native field Party menu is open, its cards update in place. To reorder moves, open Details, tap a move, choose Swap Move, and tap the other move. An open field summary for that Pokémon updates in place. Battles may update a separate copy of the team until you return to the field.
- **Box** shows how to open Pokémon storage.
- **Bag** shows live item counts across the six named pockets and General. Tap a pocket and drag the item list to scroll. Tap an item to swap it with another in its pocket, use medicine or candy on a party member, restore or boost move PP, teach a compatible TM, or use a Repel, Lure, Escape Rope, or Exp. Share directly in the field. Use Rare Candy and Evolution Stones from the companion while standing in the field. The game plays its normal evolution animation. If a level-up move needs a slot, choose a move to replace or skip it on the lower screen. The move picker also shows Move Details for PP items and TM replacements.
- **Pokédex** links to **Exclusives**, which lists encounter locations for Eevee-exclusive base species and Pikachu-exclusive families for trade planning.
- **Map** shows your current area and reveals towns, routes, and landmarks as the game records your arrival. The original Kanto Town Map graphics load from RomFS.
- **Trainer Card** contains the manual badge tracker. Tap each badge to mark it earned or pending. The companion retains these marks across sessions and package updates.

In supported single-player trainer battles, open **Pokémon** on the lower screen, tap a party member, and choose **Switch**. The game runs the usual switch animation without opening its Pokémon menu, and the lower screen returns to **Main Menu**.

In supported single-player trainer battles, **Fight** reads the active combatant's move names and PP from the battle command screen. Tap a move to use it. The game accepts the move without opening its Fight menu, and the lower screen returns to **Main Menu**. You can still open the native Fight menu with the game controls. **Matchups** compares party moves against up to two manually selected opponent types.

When a message waits for input, tap anywhere on the bottom screen to advance it. Taps are ignored while text appears, during scripted field scenes and battle animations, and while the game's save screen is open. Use the game's controls to make choices.

Build the `dsmod-eevee` target for Android arm64 with the [native module instructions](../../native/README.md), or use the standalone build below. For `<sdk>`, pass the Eden Duo checkout's `src` directory or the bundled `sdk` directory. Use the version and minimum runtime from `package.json`.

```sh
python tools/build_eevee_native.py --llvm-bin <NDK LLVM bin> --sdk <sdk> --output build-native-android/0100187003A36000.so
python tools/build_dualscreen_package.py --package packages/PokemonLetsGoEevee --version <version> --min-runtime <runtime> --eevee-sdk <sdk> --module android-arm64-v8a=build-native-android/0100187003A36000.so --build-id 5831EC64D6B696FD --output dist
```

The package includes the GPLv3 license, [third-party notices](THIRD_PARTY_NOTICES.md), and a corresponding-source archive.

Open **Add-ons → Install → Dual screen mods** for Let's Go, Eevee! and select `dist/0100187003A36000.dsmod.zip`. The companion supports the Eevee 1.0.2 build listed above. The package requires Eden Duo runtime 19 or newer. Live storage, Pokédex, and trainer data are pending game integration.

Battle commands, party swaps in the open native Party menu, and move swaps in the open field summary share a typed guest mailbox. Only one request can be in flight. Each consumer checks its own menu tick and action type before handling a request. Party swapping verifies both Pokémon. Move swapping verifies the displayed Pokémon and the two move IDs. Both call the native reorder handler and check the resulting order after acknowledgment. The command handlers use build-specific guest load plans. To rebuild the plans from your Eevee 1.0.0 and 1.0.2 main NSOs, run `tools/build_eevee_battle_plans.py --llvm-bin <NDK LLVM bin> <1.0.0 main> <1.0.2 main>` with Python and the `lz4` module. The builder checks the original input-loop instructions and native handler signatures before generating each plan.

The package builder expands the UI components in `dualscreen/manifest.json` into standard runtime widgets. Add a top-level destination to `navigation_tabs`, define its palette in `native/modules/eevee_page_style.h`, and give its page a `navigation` widget. A subtab uses the same widget with a `parent` page and can supply a `leave` action when it needs to clear module state before navigating.

For a contextual menu, place a `context_menu` widget after its trigger in the page's widget list. Reference the trigger's widget ID as the anchor and supply the menu items and dismiss action. The module publishes `<menu id>_open` and `<menu id>_anchor_<index>` for the selected trigger. The builder lays out the surface, rows, and hit regions from the trigger bounds and item list.

The two editions have different title IDs, so Pikachu support would need its own install archive. Both editions can share gym layout and tracking logic, with edition-specific requirements and encounter reference data.

Game references

- [Gym requirements and leaders](https://www.serebii.net/letsgopikachueevee/gyms.shtml)
- [Version exclusives and locations](https://www.dittobase.com/lets-go-pikachu-eevee/version-exclusives)
- [In-game menu and trainer details](https://bulbapedia.bulbagarden.net/wiki/Menu)
- [Pokémon Box](https://bulbapedia.bulbagarden.net/wiki/Pok%C3%A9mon_Box_Link)
