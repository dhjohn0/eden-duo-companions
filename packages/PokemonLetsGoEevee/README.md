# Pokémon: Let's Go, Eevee! Companion

The companion has six second-screen tabs.

- **Party** shows the six slots from your last in-game save, including names, levels, HP and the partner marker. Save in-game to refresh it.
- **Box** and **Bag** show how to reach the relevant game menus.
- **Pokédex** links to **Exclusives**, which lists encounter locations for Eevee-exclusive base species and Pikachu-exclusive families for trade planning.
- **Map** lists Kanto gym destinations in badge order.
- **Trainer Card** contains the manual badge tracker. Tap each badge to mark it earned or pending. The companion retains these marks across sessions and package updates.

Build the `dsmod-eevee` target for Android arm64 using the [native module instructions](../../native/README.md). From the repository root, package the compiled module with Python 3. Use the version and minimum runtime in `package.json`.

```sh
python tools/build_dualscreen_package.py --package packages/PokemonLetsGoEevee --version 0.2.0 --min-runtime 18 --module android-arm64-v8a=build-native-android/0100187003A36000.so --build-id 5831EC64D6B696FD --output dist
```

Open **Add-ons → Install → Dual screen mods** for Let's Go, Eevee! and select `dist/0100187003A36000.dsmod.zip`. The saved party reader supports the Eevee 1.0.2 build listed above. The package requires Eden Duo runtime 18 or newer. Live team, storage, Pokédex, inventory, location and trainer data are pending game integration.

The two editions have different title IDs, so Pikachu support would need its own install archive. Both editions can share gym layout and tracking logic, with edition-specific requirements and encounter reference data.

Game references

- [Gym requirements and leaders](https://www.serebii.net/letsgopikachueevee/gyms.shtml)
- [Version exclusives and locations](https://www.dittobase.com/lets-go-pikachu-eevee/version-exclusives)
- [In-game menu and trainer details](https://bulbapedia.bulbagarden.net/wiki/Menu)
- [Pokémon Box](https://bulbapedia.bulbagarden.net/wiki/Pok%C3%A9mon_Box_Link)
