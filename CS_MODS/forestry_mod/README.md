# Forestry Regrowth — Cities: Skylines 1

Forestry now consumes **actual map trees**. Harvested trees disappear, leave a gap in the forest, and return after a configurable period of in-game time. Extractors cannot obtain new wood when their nearby mature trees and previously harvested stock are exhausted.

Version 0.1.0. Built and tested with **Cities: Skylines 1.21.2-f5 on Linux**. Requires the Industries DLC for plantations and the [Harmony 2 dependency](https://steamcommunity.com/sharedfiles/filedetails/?id=2040656402).

## Install

From this source checkout, first run `python3 build.py` to create `dist/ForestryRegrowth`. Building requires Python 3, a .NET SDK, the installed game, and the Harmony Workshop dependency; see **Build from source** below for custom paths.

1. Close Cities: Skylines.
2. Run `python3 install.py` from this package, or copy the `ForestryRegrowth` folder into your game's local `Addons/Mods` directory.
3. Start the game and enable **Forestry Regrowth** in **Content Manager → Mods**. Keep the Harmony dependency available.
4. Load your city and use **Save As** for its first modded save.

On this Linux machine, the mod directory is:

```text
/home/von/.local/share/Colossal Order/Cities_Skylines/Addons/Mods/ForestryRegrowth
```

The package includes the mod and the MIT-licensed `CitiesHarmony.API.dll` helper. The central Harmony implementation is supplied by the Workshop dependency. No game assemblies are included.

## What happens in the city

- DLC tree plantations and sapling fields harvest existing map trees within their native extraction radius.
- Yellow-zoned forestry extractors use the same finite trees. Two neighboring extractors cannot harvest the same tree twice.
- By default, harvesting stays within the extractor's industry area, or within its normal district when it is outside an industry area.
- The nearest eligible trees are removed first. Hidden, elevated, burning, fire-damaged trees and very small shrubs are excluded.
- Partial yields are retained: a small production tick consumes only the amount of wood it needs from a harvested tree.
- Extractors can continue using stock already harvested or produced. New extraction stops when the accessible mature trees and remaining harvested wood are exhausted.
- After the regrowth delay, the same tree asset returns at the original location. Roads or buildings placed on that spot cancel its regrowth. Missing tree assets, flooding, or a full tree buffer postpone restoration.
- Timers and remaining harvested wood are stored separately inside each city save. They use in-game dates, so pausing or closing the game does not advance regrowth.
- Zoned forestry extractors are kept from automatically changing to processors solely because the forest is temporarily depleted. Normal worker, service, pollution, and economic problems still apply.

## Options

Under **Options → Forestry Regrowth**:

| Setting | Default | Effect |
| --- | --- | --- |
| Regrowth time | 180 game days | Available presets: 7, 30, 90, 180 days; 1, 5, or 10 years |
| Raw wood per tree | 1,000 units | Lower yields cut more trees for the same output |
| Include zoned forestry | On | Applies depletion to normal yellow-zoned forestry extractors |
| Restrict harvesting to area | On | Protects trees outside the extractor's district/industry area |

Changing the regrowth setting affects **future harvests**; already harvested trees retain their existing deadlines. The standard clock and time-altering mods can make the real-world wait differ considerably.

Options are saved in `ForestryRegrowth.xml` in the game's local data directory. The XML also permits regrowth from 1 to 36,500 game days and yields from 100 to 100,000 extraction units. These are raw extraction stock, not a fixed final tonnage: the game's extractor conversion rates and production modifiers still apply. The stock DLC forestry buildings have a base output rate twice their extraction rate.

## Restoring the forest or removing the mod

Load the affected city, open the mod's options, and select **Restore harvested trees and suspend this mod in this city**. Let the simulation run, then use **Show forest status** to check that no trees are waiting to regrow. Save before disabling or removing the mod. The **Resume harvesting** option reactivates it in that city.

Disabling the mod before this procedure leaves harvested trees absent because the regrowth code is no longer running. Re-enabling it on a save that still contains its regrowth records resumes the timers. Keep your original unmodified save if you want an exact rollback.

## Scope and limits

- This version removes real tree instances and restores mature trees after the delay. It does not add animated lumberjacks, falling-tree animations, or gradual sapling growth.
- Decorative tree props embedded in plantation buildings or roads are not harvested. The surrounding map forest is the finite resource.
- Manually planted map trees are immediately eligible, matching the base game's tree-placement behavior. This version does not impose an initial growth delay on player-planted trees.
- Tree/resource-locking mods can make the resource overlay differ from actual tree availability. This mod counts real trees for extraction, rather than relying on that overlay.
- Other mods that rewrite the same extraction methods can conflict. Unsupported method layouts stop patch installation and produce an explicit log message instead of applying an incomplete patch.
- The built-in plantation placement preview still uses the normal resource overlay. Actual production is controlled by this mod's tree supply.
- The first version is not a long-term city-balance study. Adjust yield and regrowth time to suit your city.

## Build from source

Python 3, a .NET SDK, the installed game, and the installed Harmony dependency are needed. The compiler targets the game's own .NET/Mono references.

```sh
python3 build.py --game /path/to/Cities_Skylines --workshop /path/to/steamapps/workshop/content/255710
dotnet run --project tests/CoreTests.csproj
```

`build.py` writes the installable files under `dist/ForestryRegrowth`. Use `--dotnet /opt/dotnet/dotnet` if your SDK is not on `PATH`.

The implementation patches the DLC input-stock acquisition and the zoned extractor's resource fetch. Existing processing, inventory, truck dispatch, and oil/ore/farming paths remain handled by the game.

See `VALIDATION.md` for the checks performed on this build.
