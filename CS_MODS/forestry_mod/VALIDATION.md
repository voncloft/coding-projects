# Forestry Regrowth 0.1.0 validation

Tested against the installed Linux version of Cities: Skylines 1, reported by the game as `1.21.2-f5-steam-linux`, with the installed CitiesHarmony dependency. This is an initial mod release, not a guarantee of compatibility with every Workshop mod or city.

## Core behavior

All **14 behavioral tests passed**. These cover finite supply, partial-tree yield, two extractors sharing trees, extraction with no demand, exact regrowth deadlines, paused/backward time, saved deadlines and stock, building ID reuse and relocation, occupied regrowth locations, retryable failures, restoration while suspended, bounded simulation work, overflow-safe resource scaling, and corrupt save-data rejection.

The core tests run the same `ForestModel.cs` used by the mod. Run them with:

```sh
dotnet run --project tests/CoreTests.csproj
```

See `tests/results/core-test-results.txt` in the source or binary package.

## Running game

All **55 native-runtime assertions passed** in a separate Cities: Skylines process with isolated application data and a disposable blank map. No existing player city was loaded or saved. The test driver and its dummy map were not installed into the player's normal profile.

The checks confirmed:

- Both extraction patches install against the actual game methods.
- A native DLC plantation finds and consumes 12 real nearby tree instances through its Harmony-patched `ProduceGoods` method.
- Production stops after those trees and the harvested internal stock are exhausted. The test removes finished output between production ticks to simulate pickup and avoid a full output buffer masking depletion.
- The removed instances really disappear from `TreeManager`, with a regrowth record for each tree.
- The mod's saved-data serialization roundtrip preserves the 12 records inside the running game.
- Trees stay absent before their deadline, then native `CreateTree` restores them at the deadline and they become harvestable again.
- The zoned forestry supply wrapper consumes two trees for 1,500 extraction units, retains 500 unused units, and restoration returns those trees too.

See `tests/results/runtime-results.txt`. Tonnage labels in that original test log describe raw resource units; the final options menu uses units to avoid implying identical output conversion for every extractor.

## Verification limits

- Native testing preceded the final status-dialog wording, yield-label correction, and large-count overflow guard. The final source was compiled with warnings treated as errors; the overflow guard is covered by the core tests.
- The native zoned test exercised its resource-supply wrapper, not a populated city's complete zoned building simulation with workers and trucks.
- Serialization was tested directly; a complete `.crp` save, exit, and reload cycle was not exercised.
- Long-term city economy, every possible tree asset, interactions with all Workshop mods, and large-forest performance were not tested.
- The isolated display produced black screenshots, so visual appearance was not verified from screenshots. Tree removal and regrowth were verified through the native tree manager and production behavior.

Use **Save As** for the first city you run with this mod. To remove it from that city later, use its restoration option, let the simulation finish restoring trees, and save before disabling it.
