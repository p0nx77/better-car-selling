Better car selling 1.4.3
Author: p0nx77

For GTA VI story mode, Xbox Series build 1.0.2.1 on Windows x64.
Requires VISE. Supports the VODKA and Tequila Native image layouts.

With the game closed, copy both files from the ZIP's plugins folder into
your launcher's VISE plugins folder. For VODKA, use
%LOCALAPPDATA%\vodka\plugins. Then start the game.

Better car selling.ini has six independent switches.
The bundled INI enables all six. Set a switch to 0 and restart
the game to disable it. An ASI installed without the INI keeps
the daily sales cap fix alone.

RemoveDailySalesCap removes the shared daily Pay 'n' Spray sales
quota. Other buyers still follow their own limits.

RemoveSaleCooldown removes the post-sale wait at every Pay 'n' Spray
and at Moses. Randy has no post-sale timer. Sale payouts, eligibility,
and closures for other reasons follow the normal game rules.

RemoveRepeatSaleDepreciation removes the price reduction for selling
a vehicle model again, including models already sold in an existing save.
Map tooltips and the garage use the same repeat-sale setting. Each buyer
still applies normal pricing adjustments for vehicle condition and cargo.
This option requires the VISE hooks capability.

AllowNearbyStolenVehicles accepts otherwise eligible vehicles stolen
near any Pay 'n' Spray. The option covers garage entry and sale
eligibility and requires the VISE hooks capability.

AutoRemoveTracker removes the tracker currently fitted to a vehicle
when you take the driver's seat. It uses the stock tracker slot and
part-removal native, including Standard, Advanced and Military.
It preserves the vehicle's preset, paint and other parts.

AutoNoKeyNeeded clears the immobilizer when you take the driver's seat
in a keyless vehicle that still requires a key. Use the game's ordinary
controls to start and drive. This option starts after you get inside,
so a parked and locked car still needs its usual entry method.
Conventional-key cars still have their usual hotwiring behavior.

vise.log records the loaded switches, quota and cooldown activation, and confirmed
tracker and immobilizer changes. To uninstall, close the game and
remove this mod's ASI and INI. Vehicles already modified during play
can retain those changes in the current session or in a game save.
